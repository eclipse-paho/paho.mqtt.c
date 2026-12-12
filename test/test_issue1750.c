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
 * Test for issue 1750: MQTTAsync_destroy() fails the client's outstanding
 * commands, calling their onFailure on the application's thread while it holds
 * the library's mutex. A reconnect from that onFailure locked the mutex again,
 * deadlocking the static library, and with the shared library it queued a
 * CONNECT that destroy failed in turn, so destroy never returned.
 *
 * Tests 1 and 2 make this deterministic: a publish is queued while
 * disconnected, so destroy always fails it. Its onFailure calls
 * MQTTAsync_connect(), MQTTAsync_reconnect(), MQTTAsync_send() and
 * MQTTAsync_isConnected(). The requests must be refused, as the client is
 * being destroyed, without a deadlock, a mutex error, or another onFailure.
 * Test 3 is the reproducer from the report: a connect to a closed port,
 * destroyed at once, with a reconnect in its onFailure. No broker is needed.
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
	printf("  --test_no <n>          1: MQTT 3.1.1, 2: MQTT 5, 3: reconnect from a connect's onFailure (default all)\n");
	printf("  --connection <uri>     not used: no broker is needed\n");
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
static volatile int in_destroy = 0;
static volatile int failures_in_destroy = 0;
static volatile int connect_rc = 0;
static volatile int reconnect_rc = 0;
static volatile int send_rc = 0;
static volatile int is_connected = 0;
static volatile int mutex_errors = 0;

static void reset(void)
{
	in_destroy = failures_in_destroy = 0;
	connect_rc = reconnect_rc = send_rc = is_connected = 0;
	mutex_errors = 0;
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

static MQTTAsync_connectOptions conn_opts;

/* what an application's failure handler might do: reconnect, and resend */
static void handle_failure(int code)
{
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;

	MyLog(LOGA_DEBUG, "onFailure rc %d%s", code, in_destroy ? " inside MQTTAsync_destroy" : "");
	if (!in_destroy || code != MQTTASYNC_OPERATION_INCOMPLETE)
		return;
	if (++failures_in_destroy >= 5)
		return; /* before the fix, a loop: stop it */
	connect_rc = MQTTAsync_connect(client, &conn_opts);
	reconnect_rc = MQTTAsync_reconnect(client);
	send_rc = MQTTAsync_send(client, "test_issue1750", 5, "hello", 1, 0, &ropts);
	is_connected = MQTTAsync_isConnected(client);
	MyLog(LOGA_DEBUG, "connect rc %d, reconnect rc %d, send rc %d, isConnected %d",
			connect_rc, reconnect_rc, send_rc, is_connected);
}

void onFailure(void* context, MQTTAsync_failureData* response) { handle_failure(response->code); }
void onFailure5(void* context, MQTTAsync_failureData5* response) { handle_failure(response->code); }


static int destroy_with_queued_publish(int MQTTVersion)
{
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	int rc;

	reset();
	createOpts.MQTTVersion = MQTTVersion;
	createOpts.sendWhileDisconnected = 1;
	createOpts.allowDisconnectedSendAtAnyTime = 1;
	rc = MQTTAsync_createWithOptions(&client, "tcp://127.0.0.1:1", "test_issue1750",
			MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		return rc;

	/* the reconnect from onFailure would use these */
	if (MQTTVersion == MQTTVERSION_5)
	{
		opts5.onFailure5 = onFailure5;
		conn_opts = opts5;
		ropts.onFailure5 = onFailure5;
	}
	else
	{
		opts.onFailure = onFailure;
		conn_opts = opts;
		ropts.onFailure = onFailure;
	}
	conn_opts.connectTimeout = 1;

	/* never connected, so this stays queued until MQTTAsync_destroy fails it */
	rc = MQTTAsync_send(client, "test_issue1750", 5, "hello", 1, 0, &ropts);
	assert("good rc from send while disconnected", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

	in_destroy = 1;
	MQTTAsync_destroy(&client); /* before the fix: a deadlock with the static library */
	in_destroy = 0;

	assert("onFailure was called once inside destroy", failures_in_destroy == 1,
			"it was called %d times\n", failures_in_destroy);
	assert("connect from onFailure inside destroy was refused", connect_rc == MQTTASYNC_FAILURE,
			"rc was %d\n", connect_rc);
	assert("reconnect from onFailure inside destroy was refused", reconnect_rc == MQTTASYNC_FAILURE,
			"rc was %d\n", reconnect_rc);
	assert("send from onFailure inside destroy was refused", send_rc == MQTTASYNC_FAILURE,
			"rc was %d\n", send_rc);
	assert("isConnected from onFailure inside destroy returned 0", is_connected == 0,
			"it returned %d\n", is_connected);
	assert("no mutex errors were traced", mutex_errors == 0, "mutex_errors was %d\n", mutex_errors);
	return 0;
}


int test1(struct Options options)
{
	char* testname = "test1";

	MyLog(LOGA_INFO, "Starting test 1 - requests from onFailure inside destroy, MQTT 3.1.1");
	destroy_with_queued_publish(MQTTVERSION_3_1_1);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int test2(struct Options options)
{
	char* testname = "test2";

	MyLog(LOGA_INFO, "Starting test 2 - requests from onFailure5 inside destroy, MQTT 5");
	destroy_with_queued_publish(MQTTVERSION_5);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


/* The reproducer from the report: destroy the client right after MQTTAsync_connect(), until
 * destroy finds the CONNECT still queued. An idle client keeps the library's threads running. */
int test3(struct Options options)
{
	char* testname = "test3";
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync idle = NULL;
	int i, rc;

	MyLog(LOGA_INFO, "Starting test 3 - reconnect from a connect's onFailure inside destroy");
	reset();
	rc = MQTTAsync_create(&idle, "tcp://127.0.0.1:1", "test_issue1750_idle", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	opts.connectTimeout = 2;
	opts.onFailure = onFailure;
	conn_opts = opts;

	for (i = 1; i <= 20 && failures_in_destroy == 0; i++)
	{
		rc = MQTTAsync_create(&client, "tcp://127.0.0.1:1", "test_issue1750", MQTTCLIENT_PERSISTENCE_NONE, NULL);
		assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		rc = MQTTAsync_connect(client, &opts);
		assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		in_destroy = 1;
		MQTTAsync_destroy(&client);
		in_destroy = 0;
	}
	if (failures_in_destroy == 0)
		MyLog(LOGA_INFO, "The send thread took the CONNECT before destroy each time: not reproduced");
	else
	{
		assert("onFailure was called once inside destroy", failures_in_destroy == 1,
				"it was called %d times\n", failures_in_destroy);
		assert("connect from onFailure inside destroy was refused", connect_rc == MQTTASYNC_FAILURE,
				"rc was %d\n", connect_rc);
	}
	MySleep(1000); /* the send thread processes anything still queued, for the freed client too */
	MQTTAsync_destroy(&idle);
	assert("no mutex errors were traced", mutex_errors == 0, "mutex_errors was %d\n", mutex_errors);

	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3};
	int i;

	getopts(argc, argv);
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
