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
 * Test for issue 1746, with MQTTClient: a string or binary field longer than 65535 bytes was
 * written with only the low 16 bits of its length, so the server read the rest of it as the
 * following fields of the packet.
 *
 * Each API call that takes such a field now returns MQTTCLIENT_FIELD_TOO_LONG for one of 65536
 * bytes, and sends nothing: create (client ID), connect (user name, password, will topic and
 * payload, properties), publish and publishMessage (topic, properties), subscribe and
 * unsubscribe (topic filters, properties) and disconnect (properties). After the rejected requests, the
 * client must still be connected and able to publish and receive. Run against a broker.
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
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>          1: create, 2: connect, 3: MQTT 5 requests, 4: MQTT 3.1.1 requests (default all)\n");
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


#define LONG_LENGTH 65536 /* one more than a 2-byte length can describe */

/* a string of LONG_LENGTH characters, and the same with one less */
static char* too_long = NULL;
static char* longest = NULL;
static char topic[100];

/* A property list holding one user property whose value is too long. It's built without
 * MQTTProperties_add, which refuses it, as an application could. */
static MQTTProperty long_prop;

static MQTTProperties long_properties(void)
{
	MQTTProperties props = MQTTProperties_initializer;

	memset(&long_prop, 0, sizeof(long_prop));
	long_prop.identifier = MQTTPROPERTY_CODE_USER_PROPERTY;
	long_prop.value.data.data = "name";
	long_prop.value.data.len = 4;
	long_prop.value.value.data = too_long;
	long_prop.value.value.len = LONG_LENGTH;
	props.array = &long_prop;
	props.count = props.max_count = 1;
	props.length = 1 + 2 + 4 + 2 + LONG_LENGTH;
	return props;
}


#define assert_too_long(what, rc) \
	assert(what " is refused", rc == MQTTCLIENT_FIELD_TOO_LONG, "rc was %d\n", rc)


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


int test1(struct Options options)
{
	MQTTClient c = NULL;
	const char* text = NULL;
	int rc;

	MyLog(LOGA_INFO, "Starting test 1 - create with a client ID of 65536 bytes");
	tests = failures = 0;

	rc = MQTTClient_create(&c, options.connection, too_long, MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert_too_long("a client ID of 65536 bytes", rc);
	assert("no client is created", c == NULL, "c was %p\n", c);

	rc = MQTTClient_create(&c, options.connection, longest, MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("a client ID of 65535 bytes is accepted", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	MQTTClient_destroy(&c);

	text = MQTTClient_strerror(MQTTCLIENT_FIELD_TOO_LONG);
	assert("MQTTClient_strerror describes MQTTCLIENT_FIELD_TOO_LONG",
			text != NULL && strstr(text, "65535") != NULL, "text was %s\n", text ? text : "NULL");

	MyLog(LOGA_INFO, "TEST1: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


static int connect5_rc(MQTTClient c, MQTTClient_connectOptions* opts, MQTTProperties* connectProps,
		MQTTProperties* willProps)
{
	MQTTResponse response = MQTTClient_connect5(c, opts, connectProps, willProps);
	int rc = response.reasonCode;

	MQTTResponse_free(response);
	return rc;
}


int test2(struct Options options)
{
	MQTTClient c = NULL;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer5;
	MQTTClient_willOptions wopts = MQTTClient_willOptions_initializer;
	MQTTProperties props;
	int rc;

	MyLog(LOGA_INFO, "Starting test 2 - connect with fields of 65536 bytes");
	tests = failures = 0;

	if (create_client(&c, "test_issue1746_sync_2", MQTTVERSION_5) != MQTTCLIENT_SUCCESS)
		goto exit;
	props = long_properties();

	opts.username = too_long;
	rc = connect5_rc(c, &opts, NULL, NULL);
	assert_too_long("a user name of 65536 bytes", rc);
	opts.username = NULL;

	opts.password = too_long;
	rc = connect5_rc(c, &opts, NULL, NULL);
	assert_too_long("a password of 65536 bytes", rc);
	opts.password = NULL;

	opts.binarypwd.data = too_long;
	opts.binarypwd.len = LONG_LENGTH;
	rc = connect5_rc(c, &opts, NULL, NULL);
	assert_too_long("a binary password of 65536 bytes", rc);
	opts.binarypwd.data = NULL;
	opts.binarypwd.len = 0;

	opts.will = &wopts;
	wopts.topicName = too_long;
	wopts.message = "will";
	rc = connect5_rc(c, &opts, NULL, NULL);
	assert_too_long("a will topic of 65536 bytes", rc);

	wopts.topicName = "test_issue1746/will";
	wopts.message = too_long;
	rc = connect5_rc(c, &opts, NULL, NULL);
	assert_too_long("a will message of 65536 bytes", rc);

	wopts.message = NULL;
	wopts.payload.data = too_long;
	wopts.payload.len = LONG_LENGTH;
	rc = connect5_rc(c, &opts, NULL, NULL);
	assert_too_long("a will payload of 65536 bytes", rc);
	wopts.payload.data = "will";
	wopts.payload.len = 4;

	rc = connect5_rc(c, &opts, NULL, &props);
	assert_too_long("a will property of 65536 bytes", rc);

	opts.will = NULL;
	rc = connect5_rc(c, &opts, &props, NULL);
	assert_too_long("a connect property of 65536 bytes", rc);

	assert("not connected", MQTTClient_isConnected(c) == 0, "connected %d\n", MQTTClient_isConnected(c));

	if (connect_client(c, MQTTVERSION_5) == MQTTCLIENT_SUCCESS)
		MQTTClient_disconnect5(c, 1000, MQTTREASONCODE_SUCCESS, NULL);

exit:
	MQTTClient_destroy(&c);
	MyLog(LOGA_INFO, "TEST2: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


/* the requests of a connected client, with each field too long */
static void check_requests(MQTTClient c, int MQTTVersion)
{
	MQTTClient_message msg = MQTTClient_message_initializer;
	char* topics[2] = {topic, NULL};
	int qoss[2] = {1, 1};
	int rc;

	topics[1] = too_long;
	msg.payload = "hello";
	msg.payloadlen = 5;

	if (MQTTVersion == MQTTVERSION_5)
	{
		MQTTProperties props = long_properties();
		MQTTProperties no_props = MQTTProperties_initializer;
		MQTTResponse response;

		response = MQTTClient_publish5(c, too_long, 5, "hello", 1, 0, NULL, NULL);
		assert_too_long("a publish topic of 65536 bytes", response.reasonCode);
		response = MQTTClient_publishMessage5(c, too_long, &msg, NULL);
		assert_too_long("a publishMessage topic of 65536 bytes", response.reasonCode);
		response = MQTTClient_subscribe5(c, too_long, 1, NULL, NULL);
		assert_too_long("a topic filter of 65536 bytes", response.reasonCode);
		response = MQTTClient_subscribeMany5(c, 2, topics, qoss, NULL, NULL);
		assert_too_long("a second topic filter of 65536 bytes", response.reasonCode);
		response = MQTTClient_unsubscribe5(c, too_long, NULL);
		assert_too_long("an unsubscribe topic filter of 65536 bytes", response.reasonCode);
		response = MQTTClient_unsubscribeMany5(c, 2, topics, NULL);
		assert_too_long("a second unsubscribe topic filter of 65536 bytes", response.reasonCode);

		response = MQTTClient_publish5(c, topic, 5, "hello", 1, 0, &props, NULL);
		assert_too_long("a publish property of 65536 bytes", response.reasonCode);
		msg.properties = props;
		response = MQTTClient_publishMessage5(c, topic, &msg, NULL);
		assert_too_long("a message property of 65536 bytes", response.reasonCode);
		msg.properties = no_props;
		response = MQTTClient_subscribe5(c, topic, 1, NULL, &props);
		assert_too_long("a subscribe property of 65536 bytes", response.reasonCode);
		response = MQTTClient_unsubscribe5(c, topic, &props);
		assert_too_long("an unsubscribe property of 65536 bytes", response.reasonCode);
		rc = MQTTClient_disconnect5(c, 1000, MQTTREASONCODE_SUCCESS, &props);
		assert_too_long("a disconnect property of 65536 bytes", rc);
	}
	else
	{
		rc = MQTTClient_publish(c, too_long, 5, "hello", 1, 0, NULL);
		assert_too_long("a publish topic of 65536 bytes", rc);
		rc = MQTTClient_publishMessage(c, too_long, &msg, NULL);
		assert_too_long("a publishMessage topic of 65536 bytes", rc);
		rc = MQTTClient_subscribe(c, too_long, 1);
		assert_too_long("a topic filter of 65536 bytes", rc);
		rc = MQTTClient_subscribeMany(c, 2, topics, qoss);
		assert_too_long("a second topic filter of 65536 bytes", rc);
		rc = MQTTClient_unsubscribe(c, too_long);
		assert_too_long("an unsubscribe topic filter of 65536 bytes", rc);
		rc = MQTTClient_unsubscribeMany(c, 2, topics);
		assert_too_long("a second unsubscribe topic filter of 65536 bytes", rc);
	}
}


static int test_requests(int MQTTVersion, const char* clientid)
{
	MQTTClient c = NULL;

	if (create_client(&c, clientid, MQTTVersion) != MQTTCLIENT_SUCCESS)
		goto exit;
	snprintf(topic, sizeof(topic), "test_issue1746/%s", clientid);
	if (connect_client(c, MQTTVersion) != MQTTCLIENT_SUCCESS)
		goto exit;

	check_requests(c, MQTTVersion);
	/* nothing was sent, so the connection is as it was */
	check_round_trip(c, MQTTVersion);
	if (MQTTVersion == MQTTVERSION_5)
		MQTTClient_disconnect5(c, 1000, MQTTREASONCODE_SUCCESS, NULL);
	else
		MQTTClient_disconnect(c, 1000);

exit:
	MQTTClient_destroy(&c);
	return failures;
}


int test3(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 3 - MQTT 5 requests with fields of 65536 bytes");
	tests = failures = 0;

	test_requests(MQTTVERSION_5, "test_issue1746_sync_3");

	MyLog(LOGA_INFO, "TEST3: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test4(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 4 - MQTT 3.1.1 requests with fields of 65536 bytes");
	tests = failures = 0;

	test_requests(MQTTVERSION_3_1_1, "test_issue1746_sync_4");

	MyLog(LOGA_INFO, "TEST4: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3, test4};
	int i;

	getopts(argc, argv);

	too_long = malloc(LONG_LENGTH + 1);
	longest = malloc(LONG_LENGTH);
	if (too_long == NULL || longest == NULL)
	{
		MyLog(LOGA_INFO, "could not allocate the long strings");
		return 99;
	}
	memset(too_long, 'a', LONG_LENGTH);
	too_long[LONG_LENGTH] = '\0';
	memset(longest, 'a', LONG_LENGTH - 1);
	longest[LONG_LENGTH - 1] = '\0';

	if (options.test_no == 0)
	{
		for (i = 1; i < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])); ++i)
			rc += test_funcs[i](options);
	}
	else if (options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();

	free(too_long);
	free(longest);

	MyLog(LOGA_INFO, "Total tests run: %d", tests);
	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
