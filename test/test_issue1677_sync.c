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
 *    Ian Craggs - initial implementation of test_issue1746_sync.c, the harness this test is adapted from
 *    Elsa-is-My-Muse - adaptation for issue #1677, wildcard topic names
 *******************************************************************************/

/**
 * @file
 * Test for issue 1677, with MQTTClient: a PUBLISH whose topic name contains a wildcard
 * character '+' or '#' was accepted.  MQTT-3.3.2-2 / MQTT-4.7.1-1 forbid the wildcards
 * in a PUBLISH topic name; they can only be used in subscription topic filters.
 *
 * MQTTClient_publish, MQTTClient_publish5, MQTTClient_publishMessage and
 * MQTTClient_publishMessage5 return MQTTCLIENT_BAD_STRUCTURE for such a topic name
 * and send nothing.  After the rejected requests, the client must still be connected
 * and able to publish and receive.  Run against a broker.
 *
 * The options, logging, client setup and round-trip helpers are adapted from
 * test_issue1746_sync.c by Ian Craggs.
 */

#include "MQTTClient.h"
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
#include <process.h>
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>      1: MQTT 5 requests, 2: MQTT 3.1.1 requests (default all)\n");
	printf("  --connection <uri> broker to connect to (default tcp://localhost:1883)\n");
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


static char topic[160];

/* a client ID which is unique to this process, so that the static and shared
 * variants of this test can run at the same time against one broker */
static void unique_id(char* buf, size_t size, const char* stem)
{
#if defined(_WIN32)
	int pid = (int)_getpid();
#else
	int pid = (int)getpid();
#endif
	snprintf(buf, size, "%s_%d", stem, pid);
}


#define assert_wildcard_refused(what, rc) \
	assert(what " is refused", (int)(rc) == MQTTCLIENT_BAD_STRUCTURE, "rc was %d\n", (int)(rc))

/* topic names with a wildcard character; '+' and '#' can be used in subscription
 * topic filters only (MQTT-4.7.1-1) */
static const char* wildcard_topics[] = {
	"sensor/+/temp", "sensor/#", "+", "#", "a/+/b/#", "sensor/temp#",
};
#define WILDCARD_TOPICS (sizeof(wildcard_topics) / sizeof(wildcard_topics[0]))


static int create_client(MQTTClient* c, const char* clientid, int MQTTVersion)
{
	MQTTClient_createOptions createOpts = MQTTClient_createOptions_initializer;
	int rc;

	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTClient_createWithOptions(c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_NONE,
			NULL, &createOpts);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	return rc;
}


static int connect_client(MQTTClient c, int MQTTVersion)
{
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_connectOptions opts5 = MQTTClient_connectOptions_initializer5;
	int rc;

	if (MQTTVersion == MQTTVERSION_5)
	{
		MQTTResponse response = MQTTClient_connect5(c, &opts5, NULL, NULL);

		rc = response.reasonCode;
		MQTTResponse_free(response);
	}
	else
	{
		opts.MQTTVersion = MQTTVersion;
		rc = MQTTClient_connect(c, &opts);
	}
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	return rc;
}


/* subscribe to the test topic, publish to it and receive the message */
static void check_round_trip(MQTTClient c, int MQTTVersion)
{
	MQTTClient_deliveryToken dt = 0;
	MQTTClient_message* m = NULL;
	char* topicName = NULL;
	int topicLen = 0;
	int rc;

	if (MQTTVersion == MQTTVERSION_5)
	{
		MQTTResponse response = MQTTClient_subscribe5(c, topic, 1, NULL, NULL);

		assert("good rc from subscribe", response.reasonCode == MQTTREASONCODE_GRANTED_QOS_1,
				"rc was %d\n", response.reasonCode);
		MQTTResponse_free(response);
		response = MQTTClient_publish5(c, topic, 5, "hello", 1, 0, NULL, &dt);
		rc = response.reasonCode;
		MQTTResponse_free(response);
	}
	else
	{
		rc = MQTTClient_subscribe(c, topic, 1);
		assert("good rc from subscribe", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
		rc = MQTTClient_publish(c, topic, 5, "hello", 1, 0, &dt);
	}
	assert("good rc from publish", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	rc = MQTTClient_waitForCompletion(c, dt, 5000L);
	assert("the publish completed", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	rc = MQTTClient_receive(c, &topicName, &topicLen, &m, 5000L);
	assert("the message arrived", rc == MQTTCLIENT_SUCCESS && m != NULL && topicName != NULL &&
			strcmp(topicName, topic) == 0, "rc was %d, message %p\n", rc, m);
	if (m)
		MQTTClient_freeMessage(&m);
	if (topicName)
		MQTTClient_free(topicName);
	assert("still connected", MQTTClient_isConnected(c), "connected %d\n", MQTTClient_isConnected(c));
}


/* the publish requests of a connected client with each wildcard topic */
static void check_requests(MQTTClient c, int MQTTVersion)
{
	MQTTClient_message msg = MQTTClient_message_initializer;
	size_t i;
	int rc;

	msg.payload = "hello";
	msg.payloadlen = 5;
	msg.qos = 1;

	for (i = 0; i < WILDCARD_TOPICS; ++i)
	{
		if (MQTTVersion == MQTTVERSION_5)
		{
			MQTTResponse response;

			response = MQTTClient_publish5(c, wildcard_topics[i], 5, "hello", 1, 0, NULL, NULL);
			assert_wildcard_refused("a publish topic with a wildcard", response.reasonCode);
			response = MQTTClient_publishMessage5(c, wildcard_topics[i], &msg, NULL);
			assert_wildcard_refused("a publishMessage topic with a wildcard", response.reasonCode);
		}
		else
		{
			rc = MQTTClient_publish(c, wildcard_topics[i], 5, "hello", 1, 0, NULL);
			assert_wildcard_refused("a publish topic with a wildcard", rc);
			rc = MQTTClient_publishMessage(c, wildcard_topics[i], &msg, NULL);
			assert_wildcard_refused("a publishMessage topic with a wildcard", rc);
		}
	}

	/* a topic name with neither wildcard character is still accepted */
	if (MQTTVersion == MQTTVERSION_5)
	{
		MQTTResponse response = MQTTClient_publish5(c, "sensor/temp", 5, "hello", 0, 0, NULL, NULL);

		assert("a topic name without a wildcard is accepted", response.reasonCode == MQTTCLIENT_SUCCESS,
				"rc was %d\n", response.reasonCode);
		MQTTResponse_free(response);
	}
	else
	{
		rc = MQTTClient_publish(c, "sensor/temp", 5, "hello", 0, 0, NULL);
		assert("a topic name without a wildcard is accepted", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	}
}


static int test_requests(int MQTTVersion, const char* stem)
{
	MQTTClient c = NULL;
	char clientid[100];

	unique_id(clientid, sizeof(clientid), stem);
	if (create_client(&c, clientid, MQTTVersion) != MQTTCLIENT_SUCCESS)
		goto exit;
	snprintf(topic, sizeof(topic), "test_issue1677/%s", clientid);
	if (connect_client(c, MQTTVersion) != MQTTCLIENT_SUCCESS)
		goto exit;

	check_requests(c, MQTTVersion);
	/* the rejected publish requests sent nothing, so the connection is as it was */
	check_round_trip(c, MQTTVersion);
	if (MQTTVersion == MQTTVERSION_5)
		MQTTClient_disconnect5(c, 1000, MQTTREASONCODE_SUCCESS, NULL);
	else
		MQTTClient_disconnect(c, 1000);

exit:
	MQTTClient_destroy(&c);
	return failures;
}


int test1(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 1 - MQTT 5 publish requests with wildcard topic names");
	tests = failures = 0;

	test_requests(MQTTVERSION_5, "t1677s1");

	MyLog(LOGA_INFO, "TEST1: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test2(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 2 - MQTT 3.1.1 publish requests with wildcard topic names");
	tests = failures = 0;

	test_requests(MQTTVERSION_3_1_1, "t1677s2");

	MyLog(LOGA_INFO, "TEST2: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2};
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
