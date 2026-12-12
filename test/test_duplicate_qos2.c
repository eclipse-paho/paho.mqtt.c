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
 * Test for a duplicate inbound QoS 2 PUBLISH.
 *
 * The server sends a QoS 2 PUBLISH, then the same PUBLISH again with the DUP flag set, as it
 * does when the PUBREC hasn't reached it, and only then the PUBREL. In MQTT 5 the message is
 * delivered when it is first received. The duplicate was then kept with its topic and a copy
 * of its payload, which were never freed.
 *
 * The message must be delivered once, the PUBREL must be answered, and no memory must be left
 * at shutdown. A leak is reported by LeakSanitizer, or, when the library tracks its heap (it is
 * not built with HIGH_PERFORMANCE), by a "possible memory leak" error in the trace.
 *
 * The test runs its own minimal MQTT server in a thread, so no broker is needed. The same source
 * is built for the synchronous (the default) and asynchronous (TEST_ASYNC defined) clients.
 */

#if defined(TEST_ASYNC)
#include "MQTTAsync.h"
#else
#include "MQTTClient.h"
#endif
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf /* Visual Studio 2013 and earlier have no snprintf */
#endif
#include <stdarg.h>
#include <time.h>

#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  run test n (default all)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	int verbose;
	int test_no;
} options =
{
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
		else if (strcmp(argv[count], "--verbose") == 0)
			options.verbose = 1;
		else if (strcmp(argv[count], "--help") == 0 || strcmp(argv[count], "-h") == 0)
			usage();
		count++;
	}
}


#define LOGA_DEBUG 0
#define LOGA_INFO 1
void MyLog(int LOGA_level, char* format, ...)
{
	static char msg_buf[256];
	va_list args;
	struct timeval ts;
	struct tm *timeinfo;

	if (LOGA_level == LOGA_DEBUG && options.verbose == 0)
	  return;

	gettimeofday(&ts, NULL);
	timeinfo = localtime(&ts.tv_sec);
	strftime(msg_buf, 80, "%Y%m%d %H%M%S", timeinfo);
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", ts.tv_usec / 1000L);

	va_start(args, format);
	vsnprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), format, args);
	va_end(args);

	printf("%s\n", msg_buf);
	fflush(stdout);
}

void MySleep(long milliseconds)
{
	usleep(milliseconds*1000);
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


#define TOPIC "duplicate_qos2"
#define PAYLOAD "hello"
#define MSGID 1

/*
 * A minimal MQTT server, enough for this test: it accepts one connection at a time, answers
 * CONNECT, and answers SUBSCRIBE by sending a QoS 2 PUBLISH twice, the second time with the DUP
 * flag set. After both PUBRECs it sends the PUBREL, and notes the PUBCOMP. It answers PINGREQ too.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int pubrecs;
	volatile int pubcomps;
} server = {-1, 0};

/* read one packet, returning its first byte in type and its contents in buf */
int read_packet(int fd, unsigned char* type, unsigned char* buf, int buflen, int* len)
{
	unsigned char b;
	int multiplier = 1, got = 0;

	*len = 0;
	if (recv(fd, type, 1, 0) != 1)
		return -1;
	do
	{
		if (recv(fd, &b, 1, 0) != 1)
			return -1;
		*len += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	if (*len > buflen)
		return -1;
	while (got < *len)
	{
		int n = (int)recv(fd, buf + got, (size_t)(*len - got), 0);
		if (n <= 0)
			return -1;
		got += n;
	}
	return 0;
}

/* build a QoS 2 PUBLISH, with properties for MQTT 5, returning its length */
int build_publish(unsigned char* buf, int version, int dup)
{
	static const unsigned char properties[] =
	{
		0x03, 0x00, 0x0A, 't', 'e', 'x', 't', '/', 'p', 'l', 'a', 'i', 'n', /* content type */
		0x26, 0x00, 0x03, 'k', 'e', 'y', 0x00, 0x05, 'v', 'a', 'l', 'u', 'e' /* user property */
	};
	int topiclen = (int)strlen(TOPIC);
	int payloadlen = (int)strlen(PAYLOAD);
	int pos = 2;

	buf[0] = (unsigned char)(0x34 | (dup ? 0x08 : 0x00)); /* PUBLISH, QoS 2 */
	buf[pos++] = (unsigned char)(topiclen >> 8);
	buf[pos++] = (unsigned char)(topiclen & 0xFF);
	memcpy(&buf[pos], TOPIC, topiclen);
	pos += topiclen;
	buf[pos++] = (unsigned char)(MSGID >> 8);
	buf[pos++] = (unsigned char)(MSGID & 0xFF);
	if (version == 5)
	{
		buf[pos++] = (unsigned char)sizeof(properties);
		memcpy(&buf[pos], properties, sizeof(properties));
		pos += (int)sizeof(properties);
	}
	memcpy(&buf[pos], PAYLOAD, payloadlen);
	pos += payloadlen;
	buf[1] = (unsigned char)(pos - 2); /* remaining length, less than 128 */
	return pos;
}

void* server_thread(void* arg)
{
	int fd;

	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char type;
		unsigned char buf[1024];
		int len = 0;
		int version = 4;

		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT: the protocol level follows the protocol name "MQTT" */
			{
				unsigned char connack[] = {0x20, 0x02, 0x00, 0x00, 0x00};

				version = buf[6];
				if (version == 5)
					connack[1] = 0x03; /* with an empty property length */
				send(fd, connack, connack[1] + 2, 0);
			}
			else if ((type >> 4) == 8) /* SUBSCRIBE: grant QoS 2, then send the PUBLISH twice */
			{
				unsigned char suback[] = {0x90, 0x03, buf[0], buf[1], 0x02, 0x02};
				unsigned char publish[128];
				int publen;

				if (version == 5)
				{
					suback[1] = 0x04;
					suback[4] = 0x00; /* empty property length */
				}
				send(fd, suback, suback[1] + 2, 0);
				publen = build_publish(publish, version, 0);
				send(fd, publish, publen, 0);
				publen = build_publish(publish, version, 1);
				send(fd, publish, publen, 0);
			}
			else if ((type >> 4) == 5) /* PUBREC */
			{
				if (++server.pubrecs == 2)
				{
					unsigned char pubrel[] = {0x62, 0x02, MSGID >> 8, MSGID & 0xFF};
					send(fd, pubrel, sizeof(pubrel), 0);
				}
			}
			else if ((type >> 4) == 7) /* PUBCOMP */
				server.pubcomps++;
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, pingresp, sizeof(pingresp), 0);
			}
			else if ((type >> 4) == 14) /* DISCONNECT */
				break;
		}
		close(fd);
	}
	return NULL;
}

int start_server(void)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	server.pubrecs = server.pubcomps = 0;
	if ((server.listen_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
		return -1;
	setsockopt(server.listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;
	if (bind(server.listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
		listen(server.listen_fd, 5) != 0 ||
		getsockname(server.listen_fd, (struct sockaddr*)&addr, &len) != 0)
		return -1;
	server.port = ntohs(addr.sin_port);
	return pthread_create(&server.thread, NULL, server_thread, NULL);
}

void stop_server(void)
{
	if (server.listen_fd >= 0)
	{
		shutdown(server.listen_fd, SHUT_RDWR);
		close(server.listen_fd);
		pthread_join(server.thread, NULL);
		server.listen_fd = -1;
	}
}


struct
{
	volatile int arrived;        /* messageArrived calls */
	volatile int good_message;   /* did each message arrive with the right topic, payload and properties? */
	volatile int heap_leaks;     /* memory not freed at shutdown, reported in the trace by heap tracking */
	volatile int connection_lost;
} results;

void connectionLost(void* context, char* cause)
{
	MyLog(LOGA_DEBUG, "In connectionLost callback");
	results.connection_lost++;
}

int message_is_good(char* topicName, int topicLen, int qos, void* payload, int payloadlen,
		MQTTProperties* props, int mqtt_version)
{
	int rc = (topicLen == 0 || topicLen == (int)strlen(TOPIC)) && strcmp(topicName, TOPIC) == 0 &&
		qos == 2 && payloadlen == (int)strlen(PAYLOAD) && memcmp(payload, PAYLOAD, payloadlen) == 0;

	if (rc && mqtt_version == MQTTVERSION_5)
		rc = MQTTProperties_hasProperty(props, MQTTPROPERTY_CODE_CONTENT_TYPE) &&
			MQTTProperties_hasProperty(props, MQTTPROPERTY_CODE_USER_PROPERTY);
	return rc;
}

#if defined(TEST_ASYNC)

void trace_callback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "possible memory leak"))
	{
		++results.heap_leaks;
		MyLog(LOGA_INFO, "Trace: %s", message);
	}
}

int test_mqtt_version = MQTTVERSION_5;
volatile int connected = 0;

void onConnect(void* context, MQTTAsync_successData* response)
{
	connected = 1;
}

void onConnect5(void* context, MQTTAsync_successData5* response)
{
	connected = 1;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	connected = -1;
}

void onConnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	connected = -1;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	MyLog(LOGA_DEBUG, "In messageArrived callback, topic %s", topicName);
	if (results.arrived++ == 0)
		results.good_message = message_is_good(topicName, topicLen, message->qos, message->payload,
				message->payloadlen, &message->properties, test_mqtt_version);
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

/**
 * Connect to the test server, subscribe, wait until the server has received the PUBCOMP, then disconnect.
 * @return 0 if the exchange completed, otherwise an error code
 */
int receive(int mqtt_version)
{
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	MQTTAsync_connectOptions* connopts = (mqtt_version == MQTTVERSION_5) ? &opts5 : &opts;
	char uri[64];
	int count = 0;
	int rc;

	test_mqtt_version = mqtt_version;
	connected = 0;
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = mqtt_version;
	rc = MQTTAsync_createWithOptions(&c, uri, "duplicate_qos2", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		return rc;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);

	connopts->keepAliveInterval = 20;
	if (mqtt_version == MQTTVERSION_5)
	{
		connopts->onSuccess5 = onConnect5;
		connopts->onFailure5 = onConnectFailure5;
	}
	else
	{
		connopts->MQTTVersion = mqtt_version;
		connopts->onSuccess = onConnect;
		connopts->onFailure = onConnectFailure;
	}
	rc = MQTTAsync_connect(c, connopts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	while (connected == 0 && ++count < 100)
		MySleep(100);
	assert("connected", connected == 1, "connected %d\n", connected);
	if (connected != 1)
	{
		rc = MQTTASYNC_FAILURE;
		goto exit;
	}

	rc = MQTTAsync_subscribe(c, TOPIC, 2, NULL);
	assert("good rc from subscribe", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;

	count = 0;
	while (server.pubcomps == 0 && ++count < 50)
		MySleep(100);
	MySleep(100); /* let any second delivery happen */
	if (MQTTAsync_isConnected(c))
		MQTTAsync_disconnect(c, NULL);
	MySleep(100);
exit:
	MQTTAsync_destroy(&c);
	return rc;
}

#define CLIENT "async"
#define SET_TRACE_CALLBACK MQTTAsync_setTraceCallback
#define SET_TRACE_LEVEL() MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR)

#else

void trace_callback(enum MQTTCLIENT_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "possible memory leak"))
	{
		++results.heap_leaks;
		MyLog(LOGA_INFO, "Trace: %s", message);
	}
}

int test_mqtt_version = MQTTVERSION_5;

int messageArrived(void* context, char* topicName, int topicLen, MQTTClient_message* message)
{
	MyLog(LOGA_DEBUG, "In messageArrived callback, topic %s", topicName);
	if (results.arrived++ == 0)
		results.good_message = message_is_good(topicName, topicLen, message->qos, message->payload,
				message->payloadlen, &message->properties, test_mqtt_version);
	MQTTClient_freeMessage(&message);
	MQTTClient_free(topicName);
	return 1;
}

/**
 * Connect to the test server, subscribe, wait until the server has received the PUBCOMP, then disconnect.
 * @return 0 if the exchange completed, otherwise an error code
 */
int receive(int mqtt_version)
{
	MQTTClient c = NULL;
	MQTTClient_createOptions createOpts = MQTTClient_createOptions_initializer;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_connectOptions opts5 = MQTTClient_connectOptions_initializer5;
	char uri[64];
	int count = 0;
	int rc;

	test_mqtt_version = mqtt_version;
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = mqtt_version;
	rc = MQTTClient_createWithOptions(&c, uri, "duplicate_qos2", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		return rc;
	MQTTClient_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);
	if (mqtt_version == MQTTVERSION_5)
	{
		MQTTResponse response;

		opts5.keepAliveInterval = 20;
		response = MQTTClient_connect5(c, &opts5, NULL, NULL);
		rc = response.reasonCode;
		MQTTResponse_free(response);
	}
	else
	{
		opts.keepAliveInterval = 20;
		opts.cleansession = 1;
		opts.MQTTVersion = mqtt_version;
		rc = MQTTClient_connect(c, &opts);
	}
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto exit;

	if (mqtt_version == MQTTVERSION_5)
	{
		MQTTResponse response = MQTTClient_subscribe5(c, TOPIC, 2, NULL, NULL);

		rc = (response.reasonCode == MQTTREASONCODE_GRANTED_QOS_2) ? MQTTCLIENT_SUCCESS : response.reasonCode;
		MQTTResponse_free(response);
	}
	else
		rc = MQTTClient_subscribe(c, TOPIC, 2);
	assert("good rc from subscribe", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto exit;

	while (server.pubcomps == 0 && ++count < 50)
		MySleep(100);
	MySleep(100); /* let any second delivery happen */
	if (MQTTClient_isConnected(c))
		MQTTClient_disconnect(c, 1000);
exit:
	MQTTClient_destroy(&c);
	return rc;
}

#define CLIENT "sync"
#define SET_TRACE_CALLBACK MQTTClient_setTraceCallback
#define SET_TRACE_LEVEL() MQTTClient_setTraceLevel(MQTTCLIENT_TRACE_ERROR)

#endif

struct test_case
{
	char* description;
	int mqtt_version;
} test_cases[] =
{
	{NULL},
	{"MQTT 5 duplicate QoS 2 PUBLISH with properties", MQTTVERSION_5},
	{"MQTT 3.1.1 duplicate QoS 2 PUBLISH", MQTTVERSION_3_1_1},
};


int run_test(int test_no)
{
	struct test_case* t = &test_cases[test_no];
	char testname[160];
	int rc;

	snprintf(testname, sizeof(testname), "duplicate_qos2-%d - %s client, %s", test_no, CLIENT, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	memset(&results, '\0', sizeof(results));

	SET_TRACE_CALLBACK(trace_callback);
	SET_TRACE_LEVEL();
	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	rc = receive(t->mqtt_version);
	MyLog(LOGA_INFO, "PUBRECs %d, PUBCOMPs %d, messageArrived %d, connectionLost %d",
			server.pubrecs, server.pubcomps, results.arrived, results.connection_lost);
	assert("both PUBLISHes answered", server.pubrecs == 2, "server received %d PUBRECs\n", server.pubrecs);
	assert("PUBREL answered", server.pubcomps == 1, "server received %d PUBCOMPs\n", server.pubcomps);
	assert("message delivered once", results.arrived == 1, "messageArrived called %d times\n", results.arrived);
	assert("message delivered intact", results.good_message == 1, "good_message was %d\n", results.good_message);
	assert("connectionLost not called", results.connection_lost == 0, "connectionLost called %d times\n", results.connection_lost);
	assert("no memory left at shutdown", results.heap_leaks == 0, "%d leaks reported\n", results.heap_leaks);

	stop_server();
exit:
	SET_TRACE_CALLBACK(NULL);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 2; /* the number of test cases */
	int i;

	getopts(argc, argv);

	if (options.test_no == 0)
	{
		for (i = 1; i <= count; ++i)
			rc += run_test(i);
	}
	else if (options.test_no > 0 && options.test_no <= count)
		rc = run_test(options.test_no);
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");
	return rc;
}
