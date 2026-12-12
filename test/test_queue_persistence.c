/*******************************************************************************
 * Copyright (c) 2026 Roman Ondráček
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
 *    Roman Ondráček - initial implementation
 *    Ian Craggs - define snprintf for Visual Studio 2013
 *******************************************************************************/

/**
 * @file
 * Test that messages queued for delivery are restored correctly from persistence:
 * by the synchronous client, or by the asynchronous client when built with
 * TEST_ASYNC defined.
 *
 * A queued message is persisted as one buffer: the payload length, the payload,
 * qos, retained, dup, msgid, the topic name with its terminating null, the topic
 * length and, for MQTT 5, the properties. The payload and topic lengths used here
 * are not multiples of the size of an int, so the ints after them are not aligned.
 * They used to be read through int pointers, which is undefined behavior, and
 * fails on platforms which require aligned access. Run with
 * -fsanitize=alignment to detect that on platforms which don't.
 *
 * The client subscribes, publishes messages to itself and waits until they are
 * persisted in the message queue, without receiving them: MQTTClient because
 * MQTTClient_receive isn't called, MQTTAsync because messageArrived returns 0.
 * Then it disconnects and is destroyed, and recreated, which restores the queue.
 * The test checks that the restored messages are the ones which were sent.
 * MQTTAsync delivers one queued message each time there is network activity, so
 * the test publishes other messages to cause it.
 * An in-memory user persistence (mem_persistence.c) is used, so that the test
 * can see when the messages have been queued, and nothing is left on disk.
 *
 * Test 1: MQTT 3.1.1
 * Test 2: MQTT 5, with a user property in each message, which is restored after
 *         the unaligned fields. MQTT 5 queue entries were never persisted before.
 * Test 3: corrupt queue entries in persistence, which are too short or have a
 *         topic name which isn't null terminated, must not be read past their end,
 *         and must not stop a valid entry being restored
 */

#if defined(TEST_ASYNC)
#include "MQTTAsync.h"
#define TESTNAME "test_queue_persistence_async"
#define PREFIX "async_"
#define ASYNC 1
#define CLIENT_SUCCESS MQTTASYNC_SUCCESS
#define CLIENT_FAILURE MQTTASYNC_FAILURE
typedef MQTTAsync Client;
typedef MQTTAsync_message Message;
#else
#include "MQTTClient.h"
#define TESTNAME "test_queue_persistence"
#define PREFIX ""
#define ASYNC 0
#define CLIENT_SUCCESS MQTTCLIENT_SUCCESS
#define CLIENT_FAILURE MQTTCLIENT_FAILURE
typedef MQTTClient Client;
typedef MQTTClient_message Message;
#endif
#include "Thread.h"
#include "mem_persistence.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf /* Visual Studio 2013 and earlier have no snprintf */
#endif
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <unistd.h>
#else
#include <windows.h>
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: MQTT 3.1.1; 2: MQTT 5; 3: corrupt entries (default all)\n");
	printf("  --connection <uri>  broker to connect to (default tcp://localhost:1883)\n");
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


void MySleep(long milliseconds)
{
#if defined(_WIN32) || defined(_WINDOWS)
	Sleep(milliseconds);
#else
	usleep(milliseconds*1000);
#endif
}


/* the number of messages in the persisted message queue */
static int queued(void)
{
	return mem_persistence_count("q-") + mem_persistence_count("q5-");
}


/* The payload and topic lengths aren't multiples of the size of an int, so that
 * the ints persisted after them aren't aligned */
static const struct
{
	char* subtopic;
	char* payload;
	int qos;
} messages[] =
{
	{"a", "1", 1},
	{"bc", "22", 2},
	{"def", "333", 1},
	{"ghijk", "55555", 2},
	{"lmnopqr", "7777777", 1},
};

#define MESSAGE_COUNT (int)(sizeof(messages) / sizeof(messages[0]))


/* A copy of a received message, which the main thread checks */
struct received_message
{
	char topic[100];
	int topicLen;
	char payload[20];
	int payloadlen;
	int qos;
	int retained;
	int dup;
	int msgid;
	char user_property[20]; /* the value of the user property, for MQTT 5 */
	int has_user_property;
};

/* Locks the state, which MQTTAsync callbacks change on library threads */
static mutex_type lock = NULL;

static struct
{
	int accept; /* whether messageArrived accepts messages, or refuses them so that they're queued */
	int received_count;
	struct received_message received[MESSAGE_COUNT];
	int unexpected; /* messages received after all the expected ones */
	int success; /* the number of operations which succeeded */
	int failure; /* the number of operations which failed */
} state;

static int get_state(const int* value)
{
	int rc;

	Paho_thread_lock_mutex(lock);
	rc = *value;
	Paho_thread_unlock_mutex(lock);
	return rc;
}

static void reset_state(int accept)
{
	Paho_thread_lock_mutex(lock);
	memset(&state, '\0', sizeof(state));
	state.accept = accept;
	Paho_thread_unlock_mutex(lock);
}

static void copy_string(char* dest, size_t size, const char* src, int len)
{
	if (len < 0)
		len = 0;
	if ((size_t)len >= size)
		len = (int)size - 1;
	memcpy(dest, src, len);
	dest[len] = '\0';
}

/* add a received message to the state */
static void record_message(const char* topicName, int topicLen, const Message* message)
{
	Paho_thread_lock_mutex(lock);
	if (state.received_count < MESSAGE_COUNT)
	{
		struct received_message* r = &state.received[state.received_count++];
		const MQTTProperty* property = MQTTProperties_getProperty((MQTTProperties*)&message->properties,
				MQTTPROPERTY_CODE_USER_PROPERTY);

		copy_string(r->topic, sizeof(r->topic), topicName, (int)strlen(topicName));
		r->topicLen = topicLen;
		copy_string(r->payload, sizeof(r->payload), message->payload, message->payloadlen);
		r->payloadlen = message->payloadlen;
		r->qos = message->qos;
		r->retained = message->retained;
		r->dup = message->dup;
		r->msgid = message->msgid;
		if (property)
		{
			copy_string(r->user_property, sizeof(r->user_property), property->value.value.data,
					property->value.value.len);
			r->has_user_property = 1;
		}
	}
	else
		++state.unexpected;
	Paho_thread_unlock_mutex(lock);
}


static void add_user_property(MQTTProperties* properties, int index)
{
	MQTTProperty property;

	property.identifier = MQTTPROPERTY_CODE_USER_PROPERTY;
	property.value.data.data = "subtopic";
	property.value.data.len = (int)strlen(property.value.data.data);
	property.value.value.data = messages[index].subtopic;
	property.value.value.len = (int)strlen(messages[index].subtopic);
	MQTTProperties_add(properties, &property);
}


#if defined(TEST_ASYNC)

static void increment_state(int* value)
{
	Paho_thread_lock_mutex(lock);
	++(*value);
	Paho_thread_unlock_mutex(lock);
}

static int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	if (!get_state(&state.accept))
		return 0; /* the message stays queued, and persisted */
	record_message(topicName, topicLen, message);
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

static void onSuccess(void* context, MQTTAsync_successData* response)
{
	increment_state(&state.success);
}

static void onFailure(void* context, MQTTAsync_failureData* response)
{
	increment_state(&state.failure);
}

static void onSuccess5(void* context, MQTTAsync_successData5* response)
{
	increment_state(&state.success);
}

static void onFailure5(void* context, MQTTAsync_failureData5* response)
{
	increment_state(&state.failure);
}

/* wait for an operation to succeed or fail, with the success count it had before it was started */
static int wait_for(int successes)
{
	int i;

	for (i = 0; i < 500 && get_state(&state.success) <= successes && get_state(&state.failure) == 0; ++i)
		MySleep(10);
	return (get_state(&state.success) > successes && get_state(&state.failure) == 0) ?
		MQTTASYNC_SUCCESS : MQTTASYNC_FAILURE;
}

static void set_callbacks(MQTTAsync_responseOptions* ropts, int MQTTVersion)
{
	if (MQTTVersion >= MQTTVERSION_5)
	{
		ropts->onSuccess5 = onSuccess5;
		ropts->onFailure5 = onFailure5;
	}
	else
	{
		ropts->onSuccess = onSuccess;
		ropts->onFailure = onFailure;
	}
}

static int create_client(MQTTAsync* c, const char* clientid, int MQTTVersion, MQTTClient_persistence* persistence)
{
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	int rc;

	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTAsync_createWithOptions(c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_USER,
			persistence, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		rc = MQTTAsync_setCallbacks(*c, NULL, NULL, messageArrived, NULL);
		assert("good rc from setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	}
	return rc;
}

static void destroy_client(MQTTAsync* c)
{
	MQTTAsync_destroy(c);
}

static int connect_client(MQTTAsync c, int MQTTVersion, int clean)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	const MQTTAsync_connectOptions* popts = &opts;
	int successes = get_state(&state.success);
	int rc;

	if (MQTTVersion >= MQTTVERSION_5)
	{
		opts5.cleanstart = clean;
		opts5.onSuccess5 = onSuccess5;
		opts5.onFailure5 = onFailure5;
		popts = &opts5;
	}
	else
	{
		opts.cleansession = clean;
		opts.MQTTVersion = MQTTVersion;
		opts.onSuccess = onSuccess;
		opts.onFailure = onFailure;
	}
	rc = MQTTAsync_connect(c, popts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		rc = wait_for(successes);
		assert("connected", rc == MQTTASYNC_SUCCESS, "failures %d\n", get_state(&state.failure));
	}
	return rc;
}

static void disconnect_client(MQTTAsync c, int MQTTVersion)
{
	MQTTAsync_disconnectOptions opts = MQTTAsync_disconnectOptions_initializer;
	int successes = get_state(&state.success);

	if (MQTTVersion >= MQTTVERSION_5)
	{
		opts.onSuccess5 = onSuccess5;
		opts.onFailure5 = onFailure5;
	}
	else
	{
		opts.onSuccess = onSuccess;
		opts.onFailure = onFailure;
	}
	opts.timeout = 1000;
	if (MQTTAsync_disconnect(c, &opts) == MQTTASYNC_SUCCESS)
		wait_for(successes);
}

static int subscribe(MQTTAsync c, int MQTTVersion, const char* topic_filter)
{
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int successes = get_state(&state.success);
	int rc;

	set_callbacks(&ropts, MQTTVersion);
	rc = MQTTAsync_subscribe(c, topic_filter, 2, &ropts);
	assert("good rc from subscribe", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		rc = wait_for(successes);
		assert("subscribed", rc == MQTTASYNC_SUCCESS, "failures %d\n", get_state(&state.failure));
	}
	return rc;
}

static int publish_message(MQTTAsync c, int MQTTVersion, const char* topic, int index)
{
	MQTTAsync_message pubmsg = MQTTAsync_message_initializer;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int successes = get_state(&state.success);
	int rc;

	pubmsg.payload = messages[index].payload;
	pubmsg.payloadlen = (int)strlen(messages[index].payload);
	pubmsg.qos = messages[index].qos;
	if (MQTTVersion >= MQTTVERSION_5)
		add_user_property(&pubmsg.properties, index);
	set_callbacks(&ropts, MQTTVersion);
	rc = MQTTAsync_sendMessage(c, topic, &pubmsg, &ropts);
	MQTTProperties_free(&pubmsg.properties);
	assert("good rc from sendMessage", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		rc = wait_for(successes);
		assert("publish completed", rc == MQTTASYNC_SUCCESS, "failures %d\n", get_state(&state.failure));
	}
	return rc;
}

/* wait until the messages are persisted in the queue */
static void wait_queued(MQTTAsync c, int count)
{
	int i;

	for (i = 0; i < 500 && queued() < count; ++i)
		MySleep(10);
}

/* The client delivers one queued message each time there is network activity, so
 * while waiting for the restored messages, publish QoS 1 messages to a topic which
 * isn't subscribed to, whose PUBACKs cause that activity */
static void nudge(MQTTAsync c)
{
	MQTTAsync_message pubmsg = MQTTAsync_message_initializer;

	pubmsg.payload = "nudge";
	pubmsg.payloadlen = 5;
	pubmsg.qos = 1;
	MQTTAsync_sendMessage(c, PREFIX "queue_persistence_nudge", &pubmsg, NULL);
}

/* wait until count messages have been received by messageArrived, and removed from
 * persistence, so that only left queue entries remain, and a little longer for any others */
static void receive_messages(MQTTAsync c, int count, int left)
{
	int i;

	for (i = 0; i < 500 && (get_state(&state.received_count) < count || queued() > left); ++i)
	{
		if (i % 5 == 0)
			nudge(c);
		MySleep(10);
	}
	MySleep(100);
}

#else

static int create_client(MQTTClient* c, const char* clientid, int MQTTVersion, MQTTClient_persistence* persistence)
{
	MQTTClient_createOptions createOpts = MQTTClient_createOptions_initializer;
	int rc;

	createOpts.MQTTVersion = MQTTVersion;
	rc = MQTTClient_createWithOptions(c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_USER,
			persistence, &createOpts);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	return rc;
}

static void destroy_client(MQTTClient* c)
{
	MQTTClient_destroy(c);
}

static int connect_client(MQTTClient c, int MQTTVersion, int clean)
{
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_connectOptions opts5 = MQTTClient_connectOptions_initializer5;
	int rc;

	if (MQTTVersion >= MQTTVERSION_5)
	{
		MQTTResponse response;

		opts5.cleanstart = clean;
		response = MQTTClient_connect5(c, &opts5, NULL, NULL);
		rc = response.reasonCode;
		MQTTResponse_free(response);
	}
	else
	{
		opts.cleansession = clean;
		opts.MQTTVersion = MQTTVersion;
		rc = MQTTClient_connect(c, &opts);
	}
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	return rc;
}

static void disconnect_client(MQTTClient c, int MQTTVersion)
{
	MQTTClient_disconnect(c, 1000);
}

static int subscribe(MQTTClient c, int MQTTVersion, const char* topic_filter)
{
	int rc;

	if (MQTTVersion >= MQTTVERSION_5)
	{
		MQTTSubscribe_options subopts = MQTTSubscribe_options_initializer;
		MQTTResponse response = MQTTClient_subscribe5(c, topic_filter, 2, &subopts, NULL);

		rc = (response.reasonCode == MQTTREASONCODE_GRANTED_QOS_2) ? MQTTCLIENT_SUCCESS : response.reasonCode;
		MQTTResponse_free(response);
	}
	else
		rc = MQTTClient_subscribe(c, topic_filter, 2);
	assert("good rc from subscribe", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	return rc;
}

static int publish_message(MQTTClient c, int MQTTVersion, const char* topic, int index)
{
	MQTTClient_message pubmsg = MQTTClient_message_initializer;
	MQTTClient_deliveryToken token;
	int rc;

	pubmsg.payload = messages[index].payload;
	pubmsg.payloadlen = (int)strlen(messages[index].payload);
	pubmsg.qos = messages[index].qos;
	if (MQTTVersion >= MQTTVERSION_5)
	{
		MQTTResponse response;

		add_user_property(&pubmsg.properties, index);
		response = MQTTClient_publishMessage5(c, topic, &pubmsg, &token);
		rc = response.reasonCode;
		MQTTResponse_free(response);
		MQTTProperties_free(&pubmsg.properties);
	}
	else
		rc = MQTTClient_publishMessage(c, topic, &pubmsg, &token);
	assert("good rc from publish", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTCLIENT_SUCCESS)
	{
		rc = MQTTClient_waitForCompletion(c, token, 5000L);
		assert("publish completed", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	}
	return rc;
}

/* wait until the messages are persisted in the queue: without callbacks, the
 * client reads packets only when called */
static void wait_queued(MQTTClient c, int count)
{
	int i;

	for (i = 0; i < 100 && queued() < count; ++i)
		MQTTClient_yield();
}

/* receive count messages with MQTTClient_receive, and then any others. MQTTClient_receive
 * removes each from persistence, so left isn't needed. */
static void receive_messages(MQTTClient c, int count, int left)
{
	int i;

	for (i = 0; i <= count; ++i)
	{
		MQTTClient_message* msg = NULL;
		char* topicName = NULL;
		int topicLen = 0;
		int rc = MQTTClient_receive(c, &topicName, &topicLen, &msg, (i < count) ? 1000L : 100L);

		assert("good rc from receive", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
		if (msg == NULL)
			break;
		MyLog(LOGA_DEBUG, "Received message on topic %s", topicName);
		record_message(topicName, topicLen, msg);
		MQTTClient_freeMessage(&msg);
		MQTTClient_free(topicName);
	}
}

#endif


static void check_message(int MQTTVersion, const char* topic_base, int index, const struct received_message* r)
{
	char expected_topic[100];
	int payloadlen = (int)strlen(messages[index].payload);

	snprintf(expected_topic, sizeof(expected_topic), "%s%s", topic_base, messages[index].subtopic);
	assert("topic restored", strcmp(r->topic, expected_topic) == 0,
		"topic was %s, expected %s\n", r->topic, expected_topic);
	/* the asynchronous client passes 0 if the topic contains no nulls */
	assert("topic length restored", r->topicLen == (int)strlen(expected_topic) || (ASYNC && r->topicLen == 0),
		"topic length was %d, expected %d\n", r->topicLen, (int)strlen(expected_topic));
	assert("payload length restored", r->payloadlen == payloadlen,
		"payload length was %d, expected %d\n", r->payloadlen, payloadlen);
	assert("payload restored", strcmp(r->payload, messages[index].payload) == 0,
		"payload was %s, expected %s\n", r->payload, messages[index].payload);
	assert("qos restored", r->qos == messages[index].qos,
		"qos was %d, expected %d\n", r->qos, messages[index].qos);
	assert("retained restored", r->retained == 0, "retained was %d\n", r->retained);
	assert("dup restored", r->dup == 0, "dup was %d\n", r->dup);
	assert("msgid restored", r->msgid > 0 && r->msgid <= 65535, "msgid was %d\n", r->msgid);
	if (MQTTVersion >= MQTTVERSION_5)
	{
		assert("user property restored", r->has_user_property, "%s\n", "no user property");
		assert("user property value restored", strcmp(r->user_property, messages[index].subtopic) == 0,
			"value was %s, expected %s\n", r->user_property, messages[index].subtopic);
	}
}


/* subscribe, and publish the messages, which aren't received, so they're queued and persisted */
static int queue_messages(Client c, int MQTTVersion, const char* topic_base)
{
	char topic_filter[100];
	char topic[100];
	int i;

	snprintf(topic_filter, sizeof(topic_filter), "%s#", topic_base);
	if (subscribe(c, MQTTVersion, topic_filter) != CLIENT_SUCCESS)
		return CLIENT_FAILURE;
	for (i = 0; i < MESSAGE_COUNT; ++i)
	{
		snprintf(topic, sizeof(topic), "%s%s", topic_base, messages[i].subtopic);
		if (publish_message(c, MQTTVersion, topic, i) != CLIENT_SUCCESS)
			return CLIENT_FAILURE;
	}
	wait_queued(c, MESSAGE_COUNT);
	assert("all messages persisted in the queue", queued() == MESSAGE_COUNT,
		"%d messages were persisted, expected %d\n", queued(), MESSAGE_COUNT);
	return CLIENT_SUCCESS;
}


static int run_test(const char* testname, int MQTTVersion)
{
	MQTTClient_persistence persistence;
	Client c = NULL;
	const char* clientid = (MQTTVersion >= MQTTVERSION_5) ? PREFIX "queue persistence v5" : PREFIX "queue persistence v3";
	const char* topic_base = (MQTTVersion >= MQTTVERSION_5) ? PREFIX "queue_persistence/v5/" : PREFIX "queue_persistence/v3/";
	int i;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	mem_persistence_clear();
	mem_persistence_get(&persistence);
	reset_state(0);

	if (create_client(&c, clientid, MQTTVersion, &persistence) != CLIENT_SUCCESS)
		goto exit;

	/* remove any session left on the server by an earlier run */
	if (connect_client(c, MQTTVersion, 1) != CLIENT_SUCCESS)
		goto destroy;
	disconnect_client(c, MQTTVersion);

	/* a non-clean session, so that the client keeps the queued messages when it disconnects */
	if (connect_client(c, MQTTVersion, 0) != CLIENT_SUCCESS)
		goto destroy;
	if (queue_messages(c, MQTTVersion, topic_base) != CLIENT_SUCCESS)
		goto disconnect;
	disconnect_client(c, MQTTVersion);
	destroy_client(&c);

	/* recreating the client restores the queued messages from persistence */
	reset_state(1);
	if (create_client(&c, clientid, MQTTVersion, &persistence) != CLIENT_SUCCESS)
		goto exit;
	if (connect_client(c, MQTTVersion, 0) != CLIENT_SUCCESS)
		goto destroy;

	receive_messages(c, MESSAGE_COUNT, 0);
	Paho_thread_lock_mutex(lock);
	assert("all messages received", state.received_count == MESSAGE_COUNT,
		"%d messages were received, expected %d\n", state.received_count, MESSAGE_COUNT);
	for (i = 0; i < state.received_count; ++i)
		check_message(MQTTVersion, topic_base, i, &state.received[i]);
	assert("no other messages received", state.unexpected == 0, "%d other messages\n", state.unexpected);
	Paho_thread_unlock_mutex(lock);
	assert("queued messages removed from persistence", queued() == 0,
		"%d messages left\n", queued());

disconnect:
	disconnect_client(c, MQTTVersion);
	/* don't leave a session on the server */
	if (connect_client(c, MQTTVersion, 1) == CLIENT_SUCCESS)
		disconnect_client(c, MQTTVersion);
destroy:
	destroy_client(&c);
exit:
	mem_persistence_clear();
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}

int test1(struct Options options)
{
	return run_test(TESTNAME "-1 - MQTT 3.1.1, restore queued messages", MQTTVERSION_3_1_1);
}

int test2(struct Options options)
{
	return run_test(TESTNAME "-2 - MQTT 5, restore queued messages with properties", MQTTVERSION_5);
}


/* Builds a persisted MQTT 3.1.1 queue entry. If the topic is NULL, the buffer ends after the msgid.
 * If terminate is 0, the topic name isn't null terminated and the buffer ends after it. */
static int build_entry(char* buf, int payloadlen, const char* payload, const char* topic, int terminate)
{
	const int ints[4] = {1, 0, 0, 1}; /* qos, retained, dup, msgid */
	int len = 0;

	memcpy(&buf[len], &payloadlen, sizeof(int));
	len += sizeof(int);
	memcpy(&buf[len], payload, strlen(payload));
	len += (int)strlen(payload);
	memcpy(&buf[len], ints, sizeof(ints));
	len += sizeof(ints);
	if (topic)
	{
		int topiclen = (int)strlen(topic);

		memcpy(&buf[len], topic, topiclen + (terminate ? 1 : 0));
		len += topiclen + (terminate ? 1 : 0);
		if (terminate)
		{
			memcpy(&buf[len], &topiclen, sizeof(int));
			len += sizeof(int);
		}
	}
	return len;
}

static void put_entry(char* key, char* buf, int len)
{
	char* buffers[1];
	int buflens[1];
	int rc;

	buffers[0] = buf;
	buflens[0] = len;
	rc = mem_persistence_put(key, 1, buffers, buflens);
	assert("entry stored", rc == 0, "rc was %d for key %s\n", rc, key);
}

int test3(struct Options options)
{
	char* testname = TESTNAME "-3 - corrupt queue entries";
	MQTTClient_persistence persistence;
	Client c = NULL;
	const char* topic = PREFIX "queue_persistence/v3/valid";
	char buf[200];
	int len;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	mem_persistence_clear();
	mem_persistence_get(&persistence);
	reset_state(1);

	/* too short for the payload length */
	put_entry("q-1", "\x01\x00", 2);
	/* the payload length is longer than the buffer */
	len = build_entry(buf, 1000, "abc", topic, 1);
	put_entry("q-2", buf, len);
	/* a negative payload length */
	len = build_entry(buf, -1, "abc", topic, 1);
	put_entry("q-3", buf, len);
	/* the buffer ends before the topic name */
	len = build_entry(buf, 3, "abc", NULL, 1);
	put_entry("q-4", buf, len);
	/* the topic name isn't null terminated */
	len = build_entry(buf, 3, "abc", topic, 0);
	put_entry("q-5", buf, len);
	/* the buffer ends before the topic length */
	len = build_entry(buf, 3, "abc", topic, 1) - (int)sizeof(int);
	put_entry("q-6", buf, len);
	/* a valid entry */
	len = build_entry(buf, 5, "valid", topic, 1);
	put_entry("q-7", buf, len);

	if (create_client(&c, PREFIX "queue persistence corrupt", MQTTVERSION_3_1_1, &persistence) != CLIENT_SUCCESS)
		goto exit;

	/* the queued messages are delivered on a connection. A clean session would remove the queue. */
	if (connect_client(c, MQTTVERSION_3_1_1, 0) != CLIENT_SUCCESS)
		goto destroy;

	receive_messages(c, 1, 6); /* the corrupt entries are skipped, and left in persistence */
	Paho_thread_lock_mutex(lock);
	assert("valid message received", state.received_count == 1, "%d messages were received\n",
		state.received_count);
	if (state.received_count == 1)
	{
		assert("topic restored", strcmp(state.received[0].topic, topic) == 0, "topic was %s\n",
			state.received[0].topic);
		assert("payload restored", strcmp(state.received[0].payload, "valid") == 0, "payload was %s\n",
			state.received[0].payload);
	}
	assert("no other messages restored", state.unexpected == 0, "%d other messages\n", state.unexpected);
	Paho_thread_unlock_mutex(lock);

	disconnect_client(c, MQTTVERSION_3_1_1);
	/* don't leave a session on the server */
	if (connect_client(c, MQTTVERSION_3_1_1, 1) == CLIENT_SUCCESS)
		disconnect_client(c, MQTTVERSION_3_1_1);
destroy:
	destroy_client(&c);
exit:
	mem_persistence_clear();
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
	if ((lock = Paho_thread_create_mutex(&rc)) == NULL)
	{
		MyLog(LOGA_INFO, "Failed to create mutex, rc %d", rc);
		return 1;
	}
#if defined(TEST_ASYNC)
	rc = mem_persistence_init(MQTTAsync_malloc);
#else
	rc = mem_persistence_init(MQTTClient_malloc);
#endif
	if (rc != 0)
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

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
