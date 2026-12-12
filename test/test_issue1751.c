/*******************************************************************************
 * Copyright (c) 2026 Ian Craggs
 *
 * All rights reserved. This program and the accompanying materials
 * are made available under the terms of the Eclipse Public License v2.0
 * and Eclipse Distribution License v1.0 which accompany this distribution.
 *
 * The Eclipse Public License is available at
 *    https://www.eclipse.org/legal/epl-2.0/
 * and the Eclipse Distribution License is available at
 *   http://www.eclipse.org/org/documents/edl-v10.php.
 *
 * AI Disclosure: This file was partly AI-generated. The AI-generated
 * portions are made available under CC0-1.0 and not subject to the
 * project's licence. The human contributor has reviewed and verified
 * that the code is correct.
 *
 * SPDX-License-Identifier: EPL-2.0 and CC0-1.0
 *
 * Contributors:
 *    Ian Craggs - initial implementation
 *******************************************************************************/

/**
 * @file
 * Test for issue 1751: callbacks run holding the library's mutex, and
 * MQTTAsync_isConnected(), MQTTAsync_isComplete(), MQTTAsync_getPendingTokens(),
 * the callback setters and MQTTAsync_waitForCompletion() locked it again when
 * called from one. That deadlocked a default mutex (the static library), or
 * with an error-checking mutex (the shared library), the lock failed and the
 * unlock released the mutex while the callback still ran.
 *
 * Tests 1 and 2 call those functions from a callback on the receive thread and
 * on the send thread. While the callback still runs, the main thread calls
 * MQTTAsync_isConnected(), which must wait until the callback has returned,
 * and no mutex error may be traced. Test 3 checks that
 * MQTTAsync_waitForCompletion() in a callback returns at once instead of
 * waiting for a request that can't complete until the callback returns.
 * Test 4 calls the API from the failure callback of a publish dropped because
 * the buffer of messages sent while disconnected is full. That callback was
 * called holding the command queue's mutex, which those calls take too.
 * MQTTAsync_reconnect() is tested from a callback in test_issue1750. Tests 1-3
 * run against a broker; test 4 needs none. Run with the static and shared
 * libraries.
 */

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <unistd.h>
#else
#include <windows.h>
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>          1: receive thread callback, 2: send thread callback, 3: waitForCompletion in a callback, 4: dropped publish callback (default all)\n");
	printf("  --connection <uri>     broker to connect to (default tcp://localhost:1883)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	char* connection;
	int verbose;
	int test_no;
} options =
{
	"tcp://localhost:1883",
	0,
	0,
};

void getopts(int argc, char** argv)
{
	int count = 1;

	while (count < argc)
	{
		if (strcmp(argv[count], "--test_no") == 0)
		{
			if (++count < argc)
				options.test_no = atoi(argv[count]);
			else
				usage();
		}
		else if (strcmp(argv[count], "--connection") == 0)
		{
			if (++count < argc)
				options.connection = argv[count];
			else
				usage();
		}
		else if (strcmp(argv[count], "--verbose") == 0)
			options.verbose = 1;
		else if (strcmp(argv[count], "--help") == 0 || strcmp(argv[count], "-h") == 0)
			usage();
		count++;
	}
}


#define LOGA_DEBUG 0
#define LOGA_INFO 1
#include <sys/timeb.h>
void MyLog(int LOGA_level, char* format, ...)
{
	static char msg_buf[256];
	va_list args;
#if defined(_WIN32) || defined(_WINDOWS)
	struct timeb ts;
#else
	struct timeval ts;
#endif
	struct tm *timeinfo;

	if (LOGA_level == LOGA_DEBUG && options.verbose == 0)
	  return;

#if defined(_WIN32) || defined(_WINDOWS)
	ftime(&ts);
	timeinfo = localtime(&ts.time);
#else
	gettimeofday(&ts, NULL);
	timeinfo = localtime(&ts.tv_sec);
#endif
	strftime(msg_buf, 80, "%Y%m%d %H%M%S", timeinfo);

#if defined(_WIN32) || defined(_WINDOWS)
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3hu ", ts.millitm);
#else
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", ts.tv_usec / 1000L);
#endif

	va_start(args, format);
	vsnprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), format, args);
	va_end(args);

	printf("%s\n", msg_buf);
	fflush(stdout);
}

void MySleep(long milliseconds)
{
#if defined(_WIN32)
	Sleep(milliseconds);
#else
	usleep(milliseconds*1000);
#endif
}

#define assert(a, b, c, ...) myassert(__FILE__, __LINE__, a, b, c, __VA_ARGS__)

int tests = 0;
int failures = 0;

void myassert(char* filename, int lineno, char* description, int value,
		char* format, ...)
{
	++tests;
	if (!value)
	{
		va_list args;

		++failures;
		MyLog(LOGA_INFO, "Assertion failed, file %s, line %d, description: %s", filename,
				lineno, description);

		va_start(args, format);
		vprintf(format, args);
		va_end(args);
	}
	else
		MyLog(LOGA_DEBUG, "Assertion succeeded, file %s, line %d, description: %s",
				filename, lineno, description);
}


/* the state shared with the callbacks */
static MQTTAsync client = NULL;
static volatile int connected = 0;
static volatile int connect_failed = 0;
static volatile int sent = 0;
static volatile int entered = 0;    /* the test callback has started */
static volatile int calls_done = 0; /* it has made its API calls, and now holds on */
static volatile int finished = 0;   /* it has returned */
static volatile int mutex_errors = 0;
static volatile int wait_rc = 0;
static volatile long wait_ms = 0;
static char topic[100];

static void reset(void)
{
	connected = connect_failed = sent = entered = calls_done = finished = 0;
	mutex_errors = 0;
	wait_rc = 0;
	wait_ms = 0;
}

static int wait_for(volatile int* flag, int count, int seconds)
{
	int i;

	for (i = 0; i < seconds * 100 && *flag < count; ++i)
		MySleep(10);
	return *flag >= count;
}

static long now_ms(void)
{
#if defined(_WIN32)
	return (long)GetTickCount();
#else
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return tv.tv_sec * 1000L + tv.tv_usec / 1000L;
#endif
}

/* the library traces a failed lock or unlock of a mutex as an error */
static void traceCallback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (level >= MQTTASYNC_TRACE_ERROR && strstr(message, "mutex") != NULL)
	{
		++mutex_errors;
		MyLog(LOGA_INFO, "library trace: %s", message);
	}
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* m)
{
	MQTTAsync_freeMessage(&m);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData* response) { connected = 1; }
void onConnectFailure(void* context, MQTTAsync_failureData* response) { connect_failed = 1; }
void onSend(void* context, MQTTAsync_successData* response) { ++sent; }

/* The API calls of issue 1751, made from a callback. Each must work without locking the
 * mutex the callback holds, or releasing it. */
static void api_calls(void)
{
	MQTTAsync_token* tokens = NULL;
	int rc;

	rc = MQTTAsync_isConnected(client);
	assert("isConnected in a callback returns 1", rc == 1, "rc was %d\n", rc);
	rc = MQTTAsync_isComplete(client, 1);
	assert("isComplete in a callback returns", rc == 0 || rc == 1, "rc was %d\n", rc);
	rc = MQTTAsync_getPendingTokens(client, &tokens);
	assert("getPendingTokens in a callback succeeds", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (tokens)
		MQTTAsync_free(tokens);
	rc = MQTTAsync_setDisconnected(client, NULL, NULL);
	assert("setDisconnected in a callback succeeds", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	rc = MQTTAsync_setUpdateConnectOptions(client, NULL, NULL);
	assert("setUpdateConnectOptions in a callback succeeds", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
}

/* make the API calls, then hold on for a while, so that the main thread can check that the
 * library's mutex is still held */
static void in_callback(void)
{
	entered = 1;
	api_calls();
	calls_done = 1;
	MySleep(500);
	finished = 1;
}

void onConnected(void* context, char* cause)
{
	if (context == (void*)1) /* only in test 1 */
		in_callback();
}

void onSendQoS0(void* context, MQTTAsync_successData* response)
{
	in_callback(); /* runs on the send thread */
}

/* waitForCompletion of a request that can't complete until this callback has returned */
void onConnectedWait(void* context, char* cause)
{
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	long start;
	int rc;

	entered = 1;
	ropts.onSuccess = onSend;
	rc = MQTTAsync_send(client, topic, 5, "hello", 1, 0, &ropts);
	assert("good rc from send in a callback", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	start = now_ms();
	wait_rc = MQTTAsync_waitForCompletion(client, ropts.token, 5000L);
	wait_ms = now_ms() - start;
	calls_done = 1;
	finished = 1;
}


static int connect_client(MQTTAsync_connected* connected_cb, void* context)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	int rc;

	rc = MQTTAsync_setCallbacks(client, NULL, NULL, messageArrived, NULL);
	assert("good rc from setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	rc = MQTTAsync_setConnected(client, context, connected_cb);
	assert("good rc from setConnected", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	opts.cleansession = 1;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	rc = MQTTAsync_connect(client, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	return rc;
}

/* While the callback holds on, MQTTAsync_isConnected() on this thread must wait for it */
static void check_mutex_held(void)
{
	int ok = wait_for(&calls_done, 1, 10);

	assert("the callback's API calls returned (no deadlock)", ok, "entered %d\n", entered);
	if (!ok)
		return;
	MQTTAsync_isConnected(client);
	assert("isConnected on another thread waited for the callback to return", finished == 1,
			"finished was %d\n", finished);
	assert("no mutex errors were traced", mutex_errors == 0, "mutex_errors was %d\n", mutex_errors);
}

static void finish(void)
{
	if (finished)
		MQTTAsync_disconnect(client, NULL);
	MySleep(100);
	if (finished)
		MQTTAsync_destroy(&client);
	/* after a deadlock, the client can't be destroyed: the failure is reported, and the
	 * process exits with the library's threads stuck */
}


int test1(struct Options options)
{
	char* testname = "test1";
	int rc;

	MyLog(LOGA_INFO, "Starting test 1 - API calls from a callback on the receive thread");
	reset();
	rc = MQTTAsync_create(&client, options.connection, "test_issue1751_1", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS && connect_client(onConnected, (void*)1) == MQTTASYNC_SUCCESS)
	{
		assert("the connected callback was called", wait_for(&entered, 1, 10), "connect_failed %d\n", connect_failed);
		if (entered)
			check_mutex_held();
		finish();
	}
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int test2(struct Options options)
{
	char* testname = "test2";
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int rc;

	MyLog(LOGA_INFO, "Starting test 2 - API calls from a callback on the send thread");
	reset();
	rc = MQTTAsync_create(&client, options.connection, "test_issue1751_2", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS && connect_client(onConnected, NULL) == MQTTASYNC_SUCCESS)
	{
		assert("connected", wait_for(&connected, 1, 10), "connect_failed %d\n", connect_failed);
		/* the onSuccess of a QoS 0 publish is called on the send thread, once it's written */
		ropts.onSuccess = onSendQoS0;
		rc = MQTTAsync_send(client, topic, 5, "hello", 0, 0, &ropts);
		assert("good rc from send", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		assert("the send callback was called", wait_for(&entered, 1, 10), "entered %d\n", entered);
		if (entered)
			check_mutex_held();
		finish();
	}
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int test3(struct Options options)
{
	char* testname = "test3";
	int rc;

	MyLog(LOGA_INFO, "Starting test 3 - waitForCompletion in a callback");
	reset();
	rc = MQTTAsync_create(&client, options.connection, "test_issue1751_3", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS && connect_client(onConnectedWait, NULL) == MQTTASYNC_SUCCESS)
	{
		int ok;

		assert("the connected callback was called", wait_for(&entered, 1, 10), "connect_failed %d\n", connect_failed);
		ok = wait_for(&finished, 1, 10);
		assert("waitForCompletion in a callback returned (no deadlock)", ok, "entered %d\n", entered);
		if (ok)
		{
			assert("waitForCompletion in a callback fails", wait_rc == MQTTASYNC_FAILURE, "rc was %d\n", wait_rc);
			assert("waitForCompletion in a callback returns at once", wait_ms < 1000, "it took %ld ms\n", wait_ms);
			assert("the publish completed after the callback", wait_for(&sent, 1, 10), "sent %d\n", sent);
			assert("no mutex errors were traced", mutex_errors == 0, "mutex_errors was %d\n", mutex_errors);
		}
		finish();
	}
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


/* the failure callback of a publish dropped from a full buffer */
static volatile int dropped = 0;
static volatile int dropped_code = 0;
static volatile int pending_rc = -99;
static volatile int pending_count = -1;
static volatile int complete_rc = -99;
static volatile int resend_rc = -99;

void onDropped(void* context, MQTTAsync_failureData* response)
{
	MQTTAsync_token* tokens = NULL;

	++dropped;
	dropped_code = response->code;
	/* each of these takes the command queue's mutex */
	pending_rc = MQTTAsync_getPendingTokens(client, &tokens);
	if (tokens)
	{
		for (pending_count = 0; tokens[pending_count] != -1; ++pending_count)
			;
		MQTTAsync_free(tokens);
	}
	complete_rc = MQTTAsync_isComplete(client, response->token);
	resend_rc = MQTTAsync_send(client, topic, 5, "again", 1, 0, NULL);
}

int test4(struct Options options)
{
	char* testname = "test4";
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int rc;

	MyLog(LOGA_INFO, "Starting test 4 - API calls from the failure callback of a dropped publish");
	reset();
	createOpts.sendWhileDisconnected = 1;
	createOpts.allowDisconnectedSendAtAnyTime = 1;
	createOpts.maxBufferedMessages = 1;
	createOpts.deleteOldestMessages = 1;
	rc = MQTTAsync_createWithOptions(&client, "tcp://127.0.0.1:1", "test_issue1751_4",
			MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		ropts.onFailure = onDropped;
		rc = MQTTAsync_send(client, topic, 5, "first", 1, 0, &ropts);
		assert("good rc from the first send", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		/* the buffer is full: the first publish is dropped, and its onFailure called, in here */
		rc = MQTTAsync_send(client, topic, 6, "second", 1, 0, NULL);
		assert("good rc from the second send", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

		assert("the dropped publish's onFailure was called once", dropped == 1, "it was called %d times\n", dropped);
		assert("with MQTTASYNC_MAX_BUFFERED_MESSAGES", dropped_code == MQTTASYNC_MAX_BUFFERED_MESSAGES,
				"code was %d\n", dropped_code);
		assert("getPendingTokens in the callback succeeded", pending_rc == MQTTASYNC_SUCCESS, "rc was %d\n", pending_rc);
		assert("it found the second publish", pending_count == 1, "count was %d\n", pending_count);
		assert("isComplete in the callback returned", complete_rc == 0 || complete_rc == 1, "rc was %d\n", complete_rc);
		assert("send in the callback succeeded", resend_rc == MQTTASYNC_SUCCESS, "rc was %d\n", resend_rc);
		assert("no mutex errors were traced", mutex_errors == 0, "mutex_errors was %d\n", mutex_errors);
		MQTTAsync_destroy(&client);
	}
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3, test4};
	int i;

	getopts(argc, argv);
	snprintf(topic, sizeof(topic), "test_issue1751/%ld", (long)time(NULL));
	MQTTAsync_setTraceCallback(traceCallback);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);

	if (options.test_no == 0)
	{
		for (i = 1; i < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])); ++i)
			rc += test_funcs[i](options);
	}
	else if (options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();

	MyLog(LOGA_INFO, "Total tests run: %d", tests);
	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
