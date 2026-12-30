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
 *    Ian Craggs - initial implementation of test_issue1746.c, the harness this test is adapted from
 *    Elsa-is-My-Muse - adaptation for issue #1677, wildcard topic names
 *******************************************************************************/

/**
 * @file
 * Test for issue 1677, with MQTTAsync: a PUBLISH whose topic name contains a wildcard
 * character '+' or '#' was accepted.  MQTT-3.3.2-2 / MQTT-4.7.1-1 forbid the wildcards
 * in a PUBLISH topic name; they can only be used in subscription topic filters.
 *
 * MQTTAsync_send and MQTTAsync_sendMessage return MQTTASYNC_BAD_STRUCTURE for such a
 * topic name and send nothing.  A publish command persisted by an earlier version with
 * such a topic name is discarded when it is restored, and its persisted record removed,
 * without disconnecting the client.  Run against a broker.
 *
 * Test 1: MQTT 5 publish requests with wildcard topic names
 * Test 2: MQTT 3.1.1 publish requests with wildcard topic names
 * Test 3: MQTT 5, a legacy persisted wildcard publish command followed by a valid
 *         publish command, across a persistent session and its resumption
 * Test 4: MQTT 3.1.1, the same
 * Test 5: MQTT 5 client restoring a 3.1.1-format (c-) wildcard command followed by a
 *         valid MQTT 5-format (c5-) publish command
 *
 * The options, logging, client setup and round-trip helpers are adapted from
 * test_issue1746.c by Ian Craggs.  The persistence of tests 3 and 4 uses the in-memory
 * user persistence in mem_persistence.c.
 */

#include "MQTTAsync.h"
#include "Thread.h"
#include "mem_persistence.h"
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
	printf("  --test_no <n>      1: MQTT 5, 2: MQTT 3.1.1, 3: MQTT 5 restored command, 4: MQTT 3.1.1 restored command,\n");
	printf("                     5: MQTT 5 restoring a 3.1.1-format command (default all)\n");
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


/* the state shared with the callbacks */
static volatile int connected = 0;
static volatile int connect_failed = 0;
static volatile int subscribed = 0;
static volatile int received = 0;
static volatile int disconnected = 0;
static volatile int connection_lost = 0;
static volatile int session_present = -1; /* CONNACK sessionPresent of the last connect */
static char topic[160];

static void reset(void)
{
	connected = connect_failed = subscribed = received = disconnected = connection_lost = 0;
	session_present = -1;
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
void onConnect(void* context, MQTTAsync_successData* response)
{
	session_present = response->alt.connect.sessionPresent;
	connected = 1;
}
void onConnectFailure(void* context, MQTTAsync_failureData* response) { connect_failed = 1; }
void onConnect5(void* context, MQTTAsync_successData5* response)
{
	session_present = response->alt.connect.sessionPresent;
	connected = 1;
}
void onConnectFailure5(void* context, MQTTAsync_failureData5* response) { connect_failed = 1; }
void onSubscribe(void* context, MQTTAsync_successData* response) { subscribed = 1; }
void onSubscribe5(void* context, MQTTAsync_successData5* response) { subscribed = 1; }
void onDisconnect(void* context, MQTTAsync_successData* response) { disconnected = 1; }
void onDisconnect5(void* context, MQTTAsync_successData5* response) { disconnected = 1; }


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


/* connect with a clean session (clean != 0), or with a persistent one, which resumes
 * the server session when it exists */
static int connect_client_session(MQTTAsync c, int MQTTVersion, int clean)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	MQTTProperty session_expiry;
	MQTTProperties session_props = MQTTProperties_initializer;
	int rc;

	reset();
	if (MQTTVersion == MQTTVERSION_5)
	{
		opts5.cleanstart = clean;
		opts5.onSuccess5 = onConnect5;
		opts5.onFailure5 = onConnectFailure5;
		if (!clean)
		{
			/* keep the session on the server after the network connection is closed */
			memset(&session_expiry, 0, sizeof(session_expiry));
			session_expiry.identifier = MQTTPROPERTY_CODE_SESSION_EXPIRY_INTERVAL;
			session_expiry.value.integer4 = 60;
			session_props.array = &session_expiry;
			session_props.count = session_props.max_count = 1;
			session_props.length = 1 + 4; /* property identifier and four byte integer */
			opts5.connectProperties = &session_props;
		}
		rc = MQTTAsync_connect(c, &opts5);
	}
	else
	{
		opts.MQTTVersion = MQTTVersion;
		opts.cleansession = clean;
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


static int connect_client(MQTTAsync c, int MQTTVersion)
{
	return connect_client_session(c, MQTTVersion, 1);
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


#define assert_wildcard_refused(what, rc) \
	assert(what " is refused", rc == MQTTASYNC_BAD_STRUCTURE, "rc was %d\n", rc)

/* topic names with a wildcard character; '+' and '#' can be used in subscription
 * topic filters only (MQTT-4.7.1-1) */
static const char* wildcard_topics[] = {
	"sensor/+/temp", "sensor/#", "+", "#", "a/+/b/#", "sensor/temp#",
};
#define WILDCARD_TOPICS (sizeof(wildcard_topics) / sizeof(wildcard_topics[0]))

/* the publish requests of a connected client with each wildcard topic */
static void check_requests(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_message msg = MQTTAsync_message_initializer;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	size_t i;
	int rc;

	msg.payload = "hello";
	msg.payloadlen = 5;
	msg.qos = 1;

	for (i = 0; i < WILDCARD_TOPICS; ++i)
	{
		rc = MQTTAsync_send(c, wildcard_topics[i], 5, "hello", 1, 0, NULL);
		assert_wildcard_refused("a send topic with a wildcard", rc);

		rc = MQTTAsync_sendMessage(c, wildcard_topics[i], &msg, NULL);
		assert_wildcard_refused("a sendMessage topic with a wildcard", rc);

		if (MQTTVersion == MQTTVERSION_5)
		{
			rc = MQTTAsync_send(c, wildcard_topics[i], 5, "hello", 1, 0, &ropts);
			assert_wildcard_refused("a send topic with a wildcard and response options", rc);
		}
	}

	/* a topic name with neither wildcard character is still accepted */
	rc = MQTTAsync_send(c, "sensor/temp", 5, "hello", 0, 0, NULL);
	assert("a topic name without a wildcard is accepted", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
}


static int test_requests(int MQTTVersion, const char* stem)
{
	MQTTAsync c = NULL;
	char clientid[100];

	unique_id(clientid, sizeof(clientid), stem);
	if (create_client(&c, clientid, MQTTVersion) != MQTTASYNC_SUCCESS)
		goto exit;
	snprintf(topic, sizeof(topic), "test_issue1677/%s", clientid);
	if (connect_client(c, MQTTVersion) != MQTTASYNC_SUCCESS)
		goto exit;

	check_requests(c, MQTTVersion);
	/* the rejected publish requests sent nothing, so the connection is as it was */
	check_round_trip(c, MQTTVersion);
	disconnect_client(c, MQTTVersion);

exit:
	MQTTAsync_destroy(&c);
	return failures;
}


/* A publish command persisted by an older client, in the format written by
 * MQTTAsync_persistCommand: type, token, topic name with its terminating null,
 * payload length, payload, qos, retained and, for MQTT 5, the properties. */
#define COMMAND_TYPE_PUBLISH 3 /* PUBLISH, in enum msgTypes in MQTTPacket.h */

static int put_publish_command(const char* key, int MQTTVersion, int token,
		const char* destination, const char* payload, int qos)
{
	int payloadlen = (int)strlen(payload);
	int destlen = (int)strlen(destination);
	int type = COMMAND_TYPE_PUBLISH;
	int retained = 0;
	int total = (int)(sizeof(int) + sizeof(MQTTAsync_token) + destlen + 1 + sizeof(int) +
			payloadlen + sizeof(int) + sizeof(int)) + ((MQTTVersion >= MQTTVERSION_5) ? 1 : 0);
	char* buf = malloc((size_t)total);
	char* ptr = buf;
	int rc;

	if (buf == NULL)
		return MQTTASYNC_FAILURE;
	memcpy(ptr, &type, sizeof(int)); ptr += sizeof(int);
	memcpy(ptr, &token, sizeof(MQTTAsync_token)); ptr += sizeof(MQTTAsync_token);
	memcpy(ptr, destination, (size_t)destlen + 1); ptr += destlen + 1;
	memcpy(ptr, &payloadlen, sizeof(int)); ptr += sizeof(int);
	memcpy(ptr, payload, (size_t)payloadlen); ptr += payloadlen;
	memcpy(ptr, &qos, sizeof(int)); ptr += sizeof(int);
	memcpy(ptr, &retained, sizeof(int)); ptr += sizeof(int);
	if (MQTTVersion >= MQTTVERSION_5)
		*ptr++ = 0; /* properties length: no properties */
	rc = mem_persistence_put(key, 1, &buf, &total);
	free(buf);
	return rc;
}


/* the observer client only receives the valid publish which follows the legacy command */
static volatile int observer_received = 0;
static char observer_topic[100];

int observerMessageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* m)
{
	if (strcmp(topicName, observer_topic) == 0)
		++observer_received;
	MQTTAsync_freeMessage(&m);
	MQTTAsync_free(topicName);
	return 1;
}

static int create_observer(MQTTAsync* c, const char* clientid, int MQTTVersion)
{
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	int rc;

	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTAsync_createWithOptions(c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_NONE,
			NULL, &createOpts);
	assert("good rc from observer create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		rc = MQTTAsync_setCallbacks(*c, NULL, NULL, observerMessageArrived, NULL);
		assert("good rc from observer setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	}
	return rc;
}


/* A legacy persisted wildcard PUBLISH command followed by a valid one: on a persistent
 * session the wildcard command must be discarded, its record removed and the connection
 * left up, the valid command must be sent, and resuming the session must not retry the
 * invalid message. */
static void run_restore_test(const char* testname, int MQTTVersion, int legacy_version, const char* stem)
{
	MQTTAsync c = NULL;
	MQTTAsync observer = NULL;
	MQTTClient_persistence persistence;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	char clientid[100], observerid[108], restored_topic[150];
	char key[16], key2[16];
	const char* legacy_prefix = (legacy_version >= MQTTVERSION_5) ? "c5-" : "c-";
	const char* valid_prefix = (MQTTVersion >= MQTTVERSION_5) ? "c5-" : "c-";
	int rc, i;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	mem_persistence_clear();
	mem_persistence_get(&persistence);
	unique_id(clientid, sizeof(clientid), stem);
	snprintf(observerid, sizeof(observerid), "o%s", clientid);
	snprintf(restored_topic, sizeof(restored_topic), "test_issue1677/%s/restored", clientid);
	observer_received = 0;
	memset(observer_topic, 0, sizeof(observer_topic));
	strncpy(observer_topic, restored_topic, sizeof(observer_topic) - 1);

	/* remove any session left on the server by an earlier run, while the store is empty */
	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTAsync_createWithOptions(&c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_USER,
			&persistence, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	rc = MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);
	assert("good rc from setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (connect_client_session(c, MQTTVersion, 1) != MQTTASYNC_SUCCESS)
		goto exit;
	disconnect_client(c, MQTTVersion);
	MQTTAsync_destroy(&c);
	c = NULL;
	assert("the store is empty before the legacy commands are added",
			mem_persistence_count("c-") == 0 && mem_persistence_count("c5-") == 0,
			"%d and %d command records left\n",
			mem_persistence_count("c-"), mem_persistence_count("c5-"));

	/* a wildcard PUBLISH command in the legacy record format, then a valid one in
	   the format of the client version under test */
	snprintf(key, sizeof(key), "%s1", legacy_prefix);
	snprintf(key2, sizeof(key2), "%s2", valid_prefix);
	rc = put_publish_command(key, legacy_version, 1, "sensor/+/legacy", "legacy", 1);
	assert("the legacy wildcard command was stored", rc == 0, "rc was %d\n", rc);
	rc = put_publish_command(key2, MQTTVersion, 2, restored_topic, "restored-valid", 1);
	assert("the valid command was stored", rc == 0, "rc was %d\n", rc);

	/* an observer client receives the valid publish which follows the discarded command */
	if (create_observer(&observer, observerid, MQTTVersion) != MQTTASYNC_SUCCESS)
		goto exit;
	if (connect_client_session(observer, MQTTVersion, 1) != MQTTASYNC_SUCCESS)
		goto exit;
	{
		MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;

		if (MQTTVersion == MQTTVERSION_5)
			ropts.onSuccess5 = onSubscribe5;
		else
			ropts.onSuccess = onSubscribe;
		subscribed = 0;
		rc = MQTTAsync_subscribe(observer, restored_topic, 1, &ropts);
		assert("good rc from observer subscribe", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		wait_for(&subscribed, 10);
		assert("observer subscribed", subscribed == 1, "subscribed %d\n", subscribed);
	}

	/* connect with a persistent session: the restored wildcard command is discarded
	   without disconnecting, and the valid command after it is sent */
	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTAsync_createWithOptions(&c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_USER,
			&persistence, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	rc = MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);
	assert("good rc from setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (connect_client_session(c, MQTTVersion, 0) != MQTTASYNC_SUCCESS)
		goto exit;

	wait_for(&observer_received, 10);
	assert("the valid publish after the wildcard command arrived", observer_received == 1,
			"observer received %d\n", observer_received);
	assert("the client stayed connected", MQTTAsync_isConnected(c) && connection_lost == 0,
			"connected %d, connection lost %d\n", MQTTAsync_isConnected(c), connection_lost);

	for (i = 0; i < 100 && (mem_persistence_count("c-") > 0 || mem_persistence_count("c5-") > 0); ++i)
		MySleep(100);
	assert("the command records were removed",
			mem_persistence_count("c-") == 0 && mem_persistence_count("c5-") == 0,
			"%d and %d command records left\n",
			mem_persistence_count("c-"), mem_persistence_count("c5-"));

	/* let the QoS 1 exchange of the valid publish finish before disconnecting */
	for (i = 0; i < 100 && (mem_persistence_count("s-") > 0 || mem_persistence_count("s5-") > 0); ++i)
		MySleep(100);
	assert("the QoS 1 wire record was removed",
			mem_persistence_count("s-") == 0 && mem_persistence_count("s5-") == 0,
			"%d and %d wire records left\n",
			mem_persistence_count("s-"), mem_persistence_count("s5-"));
	disconnect_client(c, MQTTVersion);

	/* resume the persistent session: no invalid message is retried and the connection stays up */
	if (connect_client_session(c, MQTTVersion, 0) != MQTTASYNC_SUCCESS)
		goto exit;
	assert("the session was resumed on reconnect", session_present == 1,
			"sessionPresent was %d\n", session_present);
	MySleep(1000);
	assert("still connected after resuming the session",
			MQTTAsync_isConnected(c) && connection_lost == 0,
			"connected %d, connection lost %d\n", MQTTAsync_isConnected(c), connection_lost);

	snprintf(topic, sizeof(topic), "test_issue1677/%s/roundtrip", clientid);
	check_round_trip(c, MQTTVersion);
	disconnect_client(c, MQTTVersion);

	/* don't leave a session on the server */
	if (connect_client_session(c, MQTTVersion, 1) == MQTTASYNC_SUCCESS)
		disconnect_client(c, MQTTVersion);

exit:
	if (observer)
	{
		if (MQTTAsync_isConnected(observer))
			disconnect_client(observer, MQTTVersion);
		MQTTAsync_destroy(&observer);
	}
	if (c)
	{
		if (MQTTAsync_isConnected(c))
			disconnect_client(c, MQTTVersion);
		MQTTAsync_destroy(&c);
	}
	mem_persistence_clear();
	return;
}


int test1(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 1 - MQTT 5 publish requests with wildcard topic names");
	tests = failures = 0;

	test_requests(MQTTVERSION_5, "t1677a1");

	MyLog(LOGA_INFO, "TEST1: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test2(struct Options options)
{
	MyLog(LOGA_INFO, "Starting test 2 - MQTT 3.1.1 publish requests with wildcard topic names");
	tests = failures = 0;

	test_requests(MQTTVERSION_3_1_1, "t1677a2");

	MyLog(LOGA_INFO, "TEST2: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test3(struct Options options)
{
	tests = failures = 0;
	run_restore_test("test_issue1677-3 - MQTT 5 restored wildcard command",
			MQTTVERSION_5, MQTTVERSION_5, "t1677r5");
	MyLog(LOGA_INFO, "TEST3: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test4(struct Options options)
{
	tests = failures = 0;
	run_restore_test("test_issue1677-4 - MQTT 3.1.1 restored wildcard command",
			MQTTVERSION_3_1_1, MQTTVERSION_3_1_1, "t1677r3");
	MyLog(LOGA_INFO, "TEST4: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int test5(struct Options options)
{
	tests = failures = 0;
	run_restore_test("test_issue1677-5 - MQTT 5 client restoring a 3.1.1-format wildcard command",
			MQTTVERSION_5, MQTTVERSION_3_1_1, "t1677rx");
	MyLog(LOGA_INFO, "TEST5: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3, test4, test5};
	int i;

	getopts(argc, argv);

	if (mem_persistence_init(MQTTAsync_malloc) != 0)
	{
		MyLog(LOGA_INFO, "Failed to initialize the persistence");
		return 1;
	}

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
