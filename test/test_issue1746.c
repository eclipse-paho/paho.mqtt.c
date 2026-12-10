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
 * Test for issue 1746, with MQTTAsync: a string or binary field longer than 65535 bytes was
 * written with only the low 16 bits of its length, so the server read the rest of it as the
 * following fields of the packet.
 *
 * Each API call that takes such a field now returns MQTTASYNC_FIELD_TOO_LONG for one of 65536
 * bytes, and sends nothing: create (client ID), connect (user name, password, will topic and
 * payload, properties), send and sendMessage (topic, properties), subscribe and unsubscribe
 * (topic filters, properties) and disconnect (properties). After the rejected requests, the
 * client must still be connected and able to publish and receive. Run against a broker.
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

/* the state shared with the callbacks */
static volatile int connected = 0;
static volatile int connect_failed = 0;
static volatile int subscribed = 0;
static volatile int received = 0;
static volatile int disconnected = 0;
static volatile int connection_lost = 0;
static char topic[100];

static void reset(void)
{
	connected = connect_failed = subscribed = received = disconnected = connection_lost = 0;
}

static int wait_for(volatile int* flag, int seconds)
{
	int i;

	for (i = 0; i < seconds * 100 && *flag == 0; ++i)
		MySleep(10);
	return *flag != 0;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* m)
{
	if (strcmp(topicName, topic) == 0)
		++received;
	MQTTAsync_freeMessage(&m);
	MQTTAsync_free(topicName);
	return 1;
}

void connectionLost(void* context, char* cause) { connection_lost = 1; }
void onConnect(void* context, MQTTAsync_successData* response) { connected = 1; }
void onConnectFailure(void* context, MQTTAsync_failureData* response) { connect_failed = 1; }
void onConnect5(void* context, MQTTAsync_successData5* response) { connected = 1; }
void onConnectFailure5(void* context, MQTTAsync_failureData5* response) { connect_failed = 1; }
void onSubscribe(void* context, MQTTAsync_successData* response) { subscribed = 1; }
void onSubscribe5(void* context, MQTTAsync_successData5* response) { subscribed = 1; }
void onDisconnect(void* context, MQTTAsync_successData* response) { disconnected = 1; }
void onDisconnect5(void* context, MQTTAsync_successData5* response) { disconnected = 1; }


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


static int create_client(MQTTAsync* c, const char* clientid, int MQTTVersion)
{
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	int rc;

	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTAsync_createWithOptions(c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_NONE,
			NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		rc = MQTTAsync_setCallbacks(*c, NULL, connectionLost, messageArrived, NULL);
		assert("good rc from setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	}
	return rc;
}


static int connect_client(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	int rc;

	reset();
	if (MQTTVersion == MQTTVERSION_5)
	{
		opts5.onSuccess5 = onConnect5;
		opts5.onFailure5 = onConnectFailure5;
		rc = MQTTAsync_connect(c, &opts5);
	}
	else
	{
		opts.MQTTVersion = MQTTVersion;
		opts.onSuccess = onConnect;
		opts.onFailure = onConnectFailure;
		rc = MQTTAsync_connect(c, &opts);
	}
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		wait_for(&connected, 10);
		assert("connected", connected == 1 && connect_failed == 0, "connected %d, failed %d\n",
				connected, connect_failed);
	}
	return connected ? MQTTASYNC_SUCCESS : MQTTASYNC_FAILURE;
}


/* subscribe to the test topic, publish to it and wait for the message to arrive */
static void check_round_trip(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int rc;

	if (MQTTVersion == MQTTVERSION_5)
		ropts.onSuccess5 = onSubscribe5;
	else
		ropts.onSuccess = onSubscribe;
	subscribed = received = 0;
	rc = MQTTAsync_subscribe(c, topic, 1, &ropts);
	assert("good rc from subscribe", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	wait_for(&subscribed, 10);
	assert("subscribed", subscribed == 1, "subscribed %d\n", subscribed);

	rc = MQTTAsync_send(c, topic, 5, "hello", 1, 0, NULL);
	assert("good rc from send", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	wait_for(&received, 10);
	assert("the message arrived", received == 1, "received %d\n", received);
	assert("still connected", MQTTAsync_isConnected(c) && connection_lost == 0,
			"connected %d, connection lost %d\n", MQTTAsync_isConnected(c), connection_lost);
}


static void disconnect_client(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_disconnectOptions dopts5 = MQTTAsync_disconnectOptions_initializer5;
	int rc;

	disconnected = 0;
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
	wait_for(&disconnected, 10);
	assert("disconnected", disconnected == 1, "disconnected %d\n", disconnected);
}


#define assert_too_long(what, rc) \
	assert(what " is refused", rc == MQTTASYNC_FIELD_TOO_LONG, "rc was %d\n", rc)


int test1(struct Options options)
{
	MQTTAsync c = NULL;
	const char* text = NULL;
	int rc;

	MyLog(LOGA_INFO, "Starting test 1 - create with a client ID of 65536 bytes");
	tests = failures = 0;

	rc = MQTTAsync_create(&c, options.connection, too_long, MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert_too_long("a client ID of 65536 bytes", rc);
	assert("no client is created", c == NULL, "c was %p\n", c);

	rc = MQTTAsync_create(&c, options.connection, longest, MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("a client ID of 65535 bytes is accepted", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	MQTTAsync_destroy(&c);

	text = MQTTAsync_strerror(MQTTASYNC_FIELD_TOO_LONG);
	assert("MQTTAsync_strerror describes MQTTASYNC_FIELD_TOO_LONG",
			text != NULL && strstr(text, "65535") != NULL, "text was %s\n", text ? text : "NULL");

	MyLog(LOGA_INFO, "TEST1: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test2(struct Options options)
{
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer5;
	MQTTAsync_willOptions wopts = MQTTAsync_willOptions_initializer;
	MQTTProperties props;
	int rc;

	MyLog(LOGA_INFO, "Starting test 2 - connect with fields of 65536 bytes");
	tests = failures = 0;

	if (create_client(&c, "test_issue1746_2", MQTTVERSION_5) != MQTTASYNC_SUCCESS)
		goto exit;
	props = long_properties();
	opts.onSuccess5 = onConnect5;
	opts.onFailure5 = onConnectFailure5;

	opts.username = too_long;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a user name of 65536 bytes", rc);
	opts.username = NULL;

	opts.password = too_long;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a password of 65536 bytes", rc);
	opts.password = NULL;

	opts.binarypwd.data = too_long;
	opts.binarypwd.len = LONG_LENGTH;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a binary password of 65536 bytes", rc);
	opts.binarypwd.data = NULL;
	opts.binarypwd.len = 0;

	opts.will = &wopts;
	wopts.topicName = too_long;
	wopts.message = "will";
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a will topic of 65536 bytes", rc);

	wopts.topicName = "test_issue1746/will";
	wopts.message = too_long;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a will message of 65536 bytes", rc);

	wopts.message = NULL;
	wopts.payload.data = too_long;
	wopts.payload.len = LONG_LENGTH;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a will payload of 65536 bytes", rc);
	wopts.payload.data = "will";
	wopts.payload.len = 4;

	opts.willProperties = &props;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a will property of 65536 bytes", rc);
	opts.willProperties = NULL;

	opts.connectProperties = &props;
	rc = MQTTAsync_connect(c, &opts);
	assert_too_long("a connect property of 65536 bytes", rc);
	opts.connectProperties = NULL;
	opts.will = NULL;

	assert("no connection was attempted", connected == 0 && connect_failed == 0,
			"connected %d, failed %d\n", connected, connect_failed);

	if (connect_client(c, MQTTVERSION_5) == MQTTASYNC_SUCCESS)
		disconnect_client(c, MQTTVERSION_5);

exit:
	MQTTAsync_destroy(&c);
	MyLog(LOGA_INFO, "TEST2: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


/* the requests of a connected client, with each field too long */
static void check_requests(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	MQTTAsync_message msg = MQTTAsync_message_initializer;
	char* topics[2] = {topic, NULL};
	int qoss[2] = {1, 1};
	int rc;

	topics[1] = too_long;

	rc = MQTTAsync_send(c, too_long, 5, "hello", 1, 0, NULL);
	assert_too_long("a publish topic of 65536 bytes", rc);

	msg.payload = "hello";
	msg.payloadlen = 5;
	rc = MQTTAsync_sendMessage(c, too_long, &msg, NULL);
	assert_too_long("a sendMessage topic of 65536 bytes", rc);

	rc = MQTTAsync_subscribe(c, too_long, 1, NULL);
	assert_too_long("a topic filter of 65536 bytes", rc);

	rc = MQTTAsync_subscribeMany(c, 2, topics, qoss, NULL);
	assert_too_long("a second topic filter of 65536 bytes", rc);

	rc = MQTTAsync_unsubscribe(c, too_long, NULL);
	assert_too_long("an unsubscribe topic filter of 65536 bytes", rc);

	rc = MQTTAsync_unsubscribeMany(c, 2, topics, NULL);
	assert_too_long("a second unsubscribe topic filter of 65536 bytes", rc);

	if (MQTTVersion == MQTTVERSION_5)
	{
		MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer5;

		ropts.properties = long_properties();
		rc = MQTTAsync_send(c, topic, 5, "hello", 1, 0, &ropts);
		assert_too_long("a publish property of 65536 bytes", rc);

		msg.struct_version = 1;
		msg.properties = long_properties();
		rc = MQTTAsync_sendMessage(c, topic, &msg, NULL);
		assert_too_long("a message property of 65536 bytes", rc);

		rc = MQTTAsync_subscribe(c, topic, 1, &ropts);
		assert_too_long("a subscribe property of 65536 bytes", rc);

		rc = MQTTAsync_unsubscribe(c, topic, &ropts);
		assert_too_long("an unsubscribe property of 65536 bytes", rc);

		dopts.properties = long_properties();
		rc = MQTTAsync_disconnect(c, &dopts);
		assert_too_long("a disconnect property of 65536 bytes", rc);
	}
}


static int test_requests(int MQTTVersion, const char* clientid)
{
	MQTTAsync c = NULL;

	if (create_client(&c, clientid, MQTTVersion) != MQTTASYNC_SUCCESS)
		goto exit;
	snprintf(topic, sizeof(topic), "test_issue1746/%s", clientid);
	if (connect_client(c, MQTTVersion) != MQTTASYNC_SUCCESS)
		goto exit;

	check_requests(c, MQTTVersion);
	/* nothing was sent, so the connection is as it was */
	check_round_trip(c, MQTTVersion);
	disconnect_client(c, MQTTVersion);

exit:
	MQTTAsync_destroy(&c);
	return failures;
}


int test3(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 3 - MQTT 5 requests with fields of 65536 bytes");
	tests = failures = 0;

	test_requests(MQTTVERSION_5, "test_issue1746_3");

	MyLog(LOGA_INFO, "TEST3: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test4(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 4 - MQTT 3.1.1 requests with fields of 65536 bytes");
	tests = failures = 0;

	test_requests(MQTTVERSION_3_1_1, "test_issue1746_4");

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
