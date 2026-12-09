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
 * Test for issue 1766: MQTTAsync_send() called memcpy() with a NULL source for
 * an empty payload, which is undefined even for a length of 0.
 *
 * An empty payload is now queued as NULL without being copied, and a NULL
 * payload with a nonzero length, or a negative length, is rejected. The tests
 * publish empty messages with a NULL payload at each QoS, with MQTT 3.1.1 and
 * MQTT 5, through MQTTAsync_send() and MQTTAsync_sendMessage(), and check that
 * each one arrives empty. Another sends one while disconnected, so that it is
 * persisted, and checks that it's restored and sent after the client is
 * created again. The undefined behaviour itself shows only under UBSan, but
 * these check that the NULL payload is handled correctly everywhere a queued
 * publish goes. Run against a broker.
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
	printf("  --test_no <n>          1: MQTT 3.1.1, 2: MQTT 5, 3: bad payloads, 4: persisted while disconnected (default all)\n");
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
static volatile int connected = 0;
static volatile int connect_failed = 0;
static volatile int subscribed = 0;
static volatile int sent = 0;
static volatile int send_failed = 0;
static volatile int received = 0;
static volatile int received_not_empty = 0;
static volatile int disconnected = 0;
static char topic[100];

static void reset(void)
{
	connected = connect_failed = subscribed = sent = send_failed = 0;
	received = received_not_empty = disconnected = 0;
}

static int wait_for(volatile int* flag, int count, int seconds)
{
	int i;

	for (i = 0; i < seconds * 100 && *flag < count; ++i)
		MySleep(10);
	return *flag >= count;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* m)
{
	if (strcmp(topicName, topic) == 0)
	{
		++received;
		if (m->payloadlen != 0)
			++received_not_empty;
		MyLog(LOGA_DEBUG, "Received a message of length %d, QoS %d", m->payloadlen, m->qos);
	}
	MQTTAsync_freeMessage(&m);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData* response) { connected = 1; }
void onConnectFailure(void* context, MQTTAsync_failureData* response) { connect_failed = 1; }
void onConnect5(void* context, MQTTAsync_successData5* response) { connected = 1; }
void onConnectFailure5(void* context, MQTTAsync_failureData5* response) { connect_failed = 1; }
void onSubscribe(void* context, MQTTAsync_successData* response) { subscribed = 1; }
void onSubscribe5(void* context, MQTTAsync_successData5* response) { subscribed = 1; }
void onSend(void* context, MQTTAsync_successData* response) { ++sent; }
void onSendFailure(void* context, MQTTAsync_failureData* response) { ++send_failed; }
void onSend5(void* context, MQTTAsync_successData5* response) { ++sent; }
void onSendFailure5(void* context, MQTTAsync_failureData5* response) { ++send_failed; }
void onDisconnect(void* context, MQTTAsync_successData* response) { disconnected = 1; }
void onDisconnect5(void* context, MQTTAsync_successData5* response) { disconnected = 1; }


static int connect_client(MQTTAsync c, int MQTTVersion, int cleansession)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	int rc;

	if (MQTTVersion == MQTTVERSION_5)
	{
		opts5.cleanstart = cleansession;
		opts5.onSuccess5 = onConnect5;
		opts5.onFailure5 = onConnectFailure5;
		rc = MQTTAsync_connect(c, &opts5);
	}
	else
	{
		opts.cleansession = cleansession;
		opts.MQTTVersion = MQTTVersion;
		opts.onSuccess = onConnect;
		opts.onFailure = onConnectFailure;
		rc = MQTTAsync_connect(c, &opts);
	}
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		wait_for(&connected, 1, 10);
		assert("connected", connected == 1, "connected %d, connect failed %d\n", connected, connect_failed);
	}
	return connected == 1;
}

static int subscribe(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int rc;

	if (MQTTVersion == MQTTVERSION_5)
		ropts.onSuccess5 = onSubscribe5;
	else
		ropts.onSuccess = onSubscribe;
	rc = MQTTAsync_subscribe(c, topic, 2, &ropts);
	assert("good rc from subscribe", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	wait_for(&subscribed, 1, 10);
	assert("subscribed", subscribed == 1, "subscribed %d\n", subscribed);
	return subscribed == 1;
}

static void disconnect(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_disconnectOptions dopts5 = MQTTAsync_disconnectOptions_initializer5;
	int rc;

	if (MQTTVersion == MQTTVERSION_5)
	{
		dopts5.onSuccess5 = onDisconnect5;
		rc = MQTTAsync_disconnect(c, &dopts5);
	}
	else
	{
		dopts.onSuccess = onDisconnect;
		rc = MQTTAsync_disconnect(c, &dopts);
	}
	assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	wait_for(&disconnected, 1, 10);
}

static void response_options(MQTTAsync_responseOptions* ropts, int MQTTVersion)
{
	if (MQTTVersion == MQTTVERSION_5)
	{
		ropts->onSuccess5 = onSend5;
		ropts->onFailure5 = onSendFailure5;
	}
	else
	{
		ropts->onSuccess = onSend;
		ropts->onFailure = onSendFailure;
	}
}


/* publish an empty message with a NULL payload at each QoS, through MQTTAsync_send
 * and MQTTAsync_sendMessage, and check that each one arrives empty */
static int empty_publishes(int MQTTVersion, char* testname)
{
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	int rc, qos, expected = 0;

	MyLog(LOGA_INFO, "Starting %s", testname);
	reset();
	snprintf(topic, sizeof(topic), "test_issue1766/%d/%ld", MQTTVersion, (long)time(NULL));
	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTAsync_createWithOptions(&c, options.connection, "test_issue1766",
			MQTTCLIENT_PERSISTENCE_DEFAULT, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	MQTTAsync_setCallbacks(c, NULL, NULL, messageArrived, NULL);

	if (!connect_client(c, MQTTVersion, 1) || !subscribe(c, MQTTVersion))
		goto destroy;

	for (qos = 0; qos <= 2; ++qos)
	{
		MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
		MQTTAsync_message msg = MQTTAsync_message_initializer;

		response_options(&ropts, MQTTVersion);
		rc = MQTTAsync_send(c, topic, 0, NULL, qos, 0, &ropts);
		assert("good rc from send of an empty payload", rc == MQTTASYNC_SUCCESS, "rc was %d for QoS %d\n", rc, qos);

		msg.payload = NULL;
		msg.payloadlen = 0;
		msg.qos = qos;
		response_options(&ropts, MQTTVersion);
		rc = MQTTAsync_sendMessage(c, topic, &msg, &ropts);
		assert("good rc from sendMessage of an empty payload", rc == MQTTASYNC_SUCCESS, "rc was %d for QoS %d\n", rc, qos);
		expected += 2;
	}

	wait_for(&received, expected, 10);
	wait_for(&sent, expected, 10); /* a QoS 2 send can complete after its message arrives */
	assert("all sends completed", sent == expected && send_failed == 0,
			"%d sends completed and %d failed, of %d\n", sent, send_failed, expected);
	assert("all messages received", received == expected, "%d messages received, of %d\n", received, expected);
	assert("all messages received empty", received_not_empty == 0, "%d messages weren't empty\n", received_not_empty);

	disconnect(c, MQTTVersion);
destroy:
	MQTTAsync_destroy(&c);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}

int test1(struct Options options)
{
	return empty_publishes(MQTTVERSION_3_1_1, "test1766 - empty publishes with a NULL payload, MQTT 3.1.1");
}

int test2(struct Options options)
{
	return empty_publishes(MQTTVERSION_5, "test1766 - empty publishes with a NULL payload, MQTT 5");
}


/* a NULL payload with a nonzero length, and a negative length, are rejected */
int test3(struct Options options)
{
	char* testname = "test1766 - bad payloads are rejected";
	MQTTAsync c = NULL;
	MQTTAsync_message msg = MQTTAsync_message_initializer;
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	reset();
	snprintf(topic, sizeof(topic), "test_issue1766/bad/%ld", (long)time(NULL));
	rc = MQTTAsync_create(&c, options.connection, "test_issue1766_bad", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;

	if (!connect_client(c, MQTTVERSION_3_1_1, 1))
		goto destroy;

	rc = MQTTAsync_send(c, topic, 5, NULL, 1, 0, NULL);
	assert("NULL payload with a length is rejected", rc == MQTTASYNC_NULL_PARAMETER, "rc was %d\n", rc);

	rc = MQTTAsync_send(c, topic, -1, "x", 1, 0, NULL);
	assert("negative length is rejected", rc == MQTTASYNC_FAILURE, "rc was %d\n", rc);

	msg.payload = NULL;
	msg.payloadlen = 5;
	rc = MQTTAsync_sendMessage(c, topic, &msg, NULL);
	assert("sendMessage of a NULL payload with a length is rejected", rc == MQTTASYNC_NULL_PARAMETER, "rc was %d\n", rc);

	disconnect(c, MQTTVERSION_3_1_1);
destroy:
	MQTTAsync_destroy(&c);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


/* an empty publish sent while disconnected is persisted, restored when the client
 * is created again, and sent once it connects */
int test4(struct Options options)
{
	char* testname = "test1766 - empty publish persisted while disconnected";
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	char* clientid = "test_issue1766_persist";
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	reset();
	snprintf(topic, sizeof(topic), "test_issue1766/persist/%ld", (long)time(NULL));
	createOpts.sendWhileDisconnected = 1;
	createOpts.allowDisconnectedSendAtAnyTime = 1; /* also after MQTTAsync_disconnect */

	rc = MQTTAsync_createWithOptions(&c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_DEFAULT, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	MQTTAsync_setCallbacks(c, NULL, NULL, messageArrived, NULL);
	/* clear any earlier session, then make a subscription that stays for the next connect */
	if (!connect_client(c, MQTTVERSION_3_1_1, 1))
		goto destroy;
	disconnect(c, MQTTVERSION_3_1_1);
	reset();
	if (!connect_client(c, MQTTVERSION_3_1_1, 0))
		goto destroy;
	if (!subscribe(c, MQTTVERSION_3_1_1))
		goto destroy;
	disconnect(c, MQTTVERSION_3_1_1);

	/* queued, and so persisted, while disconnected */
	rc = MQTTAsync_send(c, topic, 0, NULL, 1, 0, NULL);
	assert("good rc from send while disconnected", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	MQTTAsync_destroy(&c);

	/* restored from persistence, and sent on connect */
	reset();
	rc = MQTTAsync_createWithOptions(&c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_DEFAULT, NULL, &createOpts);
	assert("good rc from second create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	MQTTAsync_setCallbacks(c, NULL, NULL, messageArrived, NULL);
	if (!connect_client(c, MQTTVERSION_3_1_1, 0))
		goto destroy;
	wait_for(&received, 1, 10);
	assert("restored message received", received == 1, "%d messages received\n", received);
	assert("restored message received empty", received_not_empty == 0, "%d messages weren't empty\n", received_not_empty);

	/* end the session, so the subscription doesn't stay on the broker */
	disconnect(c, MQTTVERSION_3_1_1);
	MQTTAsync_destroy(&c);
	reset();
	rc = MQTTAsync_create(&c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_NONE, NULL);
	if (rc == MQTTASYNC_SUCCESS && connect_client(c, MQTTVERSION_3_1_1, 1))
		disconnect(c, MQTTVERSION_3_1_1);
destroy:
	MQTTAsync_destroy(&c);
exit:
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
