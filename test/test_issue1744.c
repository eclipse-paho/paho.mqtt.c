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
 * Test for issue 1744: a SUBACK with the wrong number of return codes.
 *
 * A SUBACK must have one return code for each topic in the SUBSCRIBE. The asynchronous client
 * didn't check that, and chose between the single granted QoS and the list of granted QoSs in
 * its success data by the number of codes returned, not the number of topics requested, so a
 * caller could read a garbage pointer or past the end of the list. The success data wasn't
 * initialized either, so with one return code, the upper bytes of qosList, and in MQTT 5 the
 * reasonCodes pointer and the eyecatcher, were left as stack garbage. The synchronous client
 * only rejected a SUBACK with more codes than topics.
 *
 * Now both clients fail the subscribe if the number of codes doesn't match: the asynchronous
 * client calls onFailure with MQTTASYNC_FAILURE (and in MQTT 5, the reason code
 * MQTTREASONCODE_PROTOCOL_ERROR), and the synchronous client returns MQTTCLIENT_FAILURE.
 * The connection stays up.
 *
 * The test runs its own minimal MQTT server in a thread, which answers each SUBSCRIBE with a
 * SUBACK holding the number of return codes given by the test. No broker is needed. The same
 * source is built for the asynchronous (the default) and synchronous (TEST_SYNC defined) clients.
 */

#if defined(TEST_SYNC)
#include "MQTTClient.h"
#else
#include "MQTTAsync.h"
#endif
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>
#else
#include <windows.h>
#define snprintf _snprintf
#endif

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




#if !defined(_WINDOWS)

#define MAX_TOPICS 3

/* the return code the server sends for the nth topic: 1, 2, 0, ... so the first is never 0 */
#define GRANTED(n) (((n) + 1) % 3)

char* topics[MAX_TOPICS] = {"issue1744/a", "issue1744/b", "issue1744/c"};

/*
 * A minimal MQTT server, enough for this test: it accepts connections one after the other,
 * answers CONNECT and PINGREQ, and answers a SUBSCRIBE with a SUBACK holding server.codes
 * return codes, whatever the number of topics.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int codes;         /* the number of return codes to put in each SUBACK */
	volatile int subscribes;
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
			else if ((type >> 4) == 8) /* SUBSCRIBE */
			{
				unsigned char suback[16];
				int pos = 2, i;

				server.subscribes++;
				suback[0] = 0x90;
				suback[pos++] = buf[0]; /* the packet identifier */
				suback[pos++] = buf[1];
				if (version == 5)
					suback[pos++] = 0x00; /* an empty property length */
				for (i = 0; i < server.codes; ++i)
					suback[pos++] = (unsigned char)GRANTED(i);
				suback[1] = (unsigned char)(pos - 2);
				send(fd, suback, pos, 0);
			}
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
	volatile int connection_lost;
	volatile int heap_errors;    /* bad frees reported in the trace by heap tracking */
	volatile int success;        /* async: subscribe onSuccess; sync: a good return code */
	volatile int failure;        /* async: subscribe onFailure; sync: MQTTCLIENT_FAILURE returned */
	volatile int failure_code;
	volatile int reason_code;    /* MQTT 5: the reason code from the success or failure data */
	volatile int granted_count;  /* the number of granted QoSs or reason codes in the success data */
	int granted[MAX_TOPICS];     /* the granted QoSs or reason codes from the success data */
	volatile int eyecatcher_ok;  /* async MQTT 5: the success data has the right eyecatcher */
	volatile int list_ok;        /* MQTT 5: reasonCodes is NULL for one code, and set for more */
} results;

void connectionLost(void* context, char* cause)
{
	MyLog(LOGA_DEBUG, "In connectionLost callback");
	results.connection_lost++;
}

#if defined(TEST_SYNC)

void trace_callback(enum MQTTCLIENT_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Failed to remove heap item"))
	{
		++results.heap_errors;
		MyLog(LOGA_INFO, "Trace: %s", message);
	}
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTClient_message* message)
{
	MQTTClient_freeMessage(&message);
	MQTTClient_free(topicName);
	return 1;
}

/**
 * Connect to the test server, subscribe to some topics, and record the result.
 * @return 0 if the client connected, otherwise an error code
 */
int subscribe(int mqtt_version, int count)
{
	MQTTClient c = NULL;
	MQTTClient_createOptions createOpts = MQTTClient_createOptions_initializer;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_connectOptions opts5 = MQTTClient_connectOptions_initializer5;
	int qos[MAX_TOPICS] = {2, 2, 2};
	char uri[64];
	int rc, i;

	memset(&results, '\0', sizeof(results));
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = mqtt_version;
	rc = MQTTClient_createWithOptions(&c, uri, "issue1744", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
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
		MQTTResponse response = MQTTClient_subscribeMany5(c, count, topics, qos, NULL, NULL);

		MyLog(LOGA_INFO, "subscribeMany5 reason code %d, reason code count %d", response.reasonCode, response.reasonCodeCount);
		if (response.reasonCode == MQTTCLIENT_FAILURE)
			results.failure++;
		else if (response.reasonCode >= 0)
		{
			results.success++;
			results.reason_code = response.reasonCode;
			results.granted_count = response.reasonCodeCount;
			results.list_ok = (response.reasonCodeCount == 1) ? (response.reasonCodes == NULL) : (response.reasonCodes != NULL);
			for (i = 0; i < response.reasonCodeCount && i < MAX_TOPICS; ++i)
				results.granted[i] = (response.reasonCodeCount == 1) ? response.reasonCode : response.reasonCodes[i];
		}
		MQTTResponse_free(response);
	}
	else
	{
		rc = MQTTClient_subscribeMany(c, count, topics, qos);
		MyLog(LOGA_INFO, "subscribeMany rc %d", rc);
		if (rc == MQTTCLIENT_FAILURE)
			results.failure++;
		else if (rc == MQTTCLIENT_SUCCESS)
			results.success++;
		/* on success, qos holds the granted QoSs; on failure, it should be unchanged */
		results.granted_count = count;
		for (i = 0; i < count; ++i)
			results.granted[i] = qos[i];
		rc = MQTTCLIENT_SUCCESS;
	}
	MySleep(200); /* let connectionLost be called, if the connection was closed */
	if (MQTTClient_isConnected(c))
		MQTTClient_disconnect(c, 1000);
exit:
	MQTTClient_destroy(&c);
	return rc;
}

/* check the outcome of a subscribe whose SUBACK has the wrong number of return codes */
void check_bad_suback(int mqtt_version, int count)
{
	int i;

	assert("subscribe failed", results.failure == 1 && results.success == 0,
			"failures %d successes %d\n", results.failure, results.success);
	if (mqtt_version != MQTTVERSION_5)
		for (i = 0; i < count; ++i)
			assert("requested QoS unchanged", results.granted[i] == 2, "qos[%d] was %d\n", i, results.granted[i]);
}

/* check the outcome of a subscribe whose SUBACK is correct */
void check_good_suback(int mqtt_version, int count)
{
	int i;

	assert("subscribe succeeded", results.success == 1 && results.failure == 0,
			"successes %d failures %d\n", results.success, results.failure);
	assert("granted count", results.granted_count == count, "count was %d\n", results.granted_count);
	for (i = 0; i < count; ++i)
		assert("granted QoS", results.granted[i] == GRANTED(i), "granted[%d] was %d\n", i, results.granted[i]);
	if (mqtt_version == MQTTVERSION_5)
	{
		assert("reason code is the first code", results.reason_code == GRANTED(0), "reason code was %d\n", results.reason_code);
		assert("reasonCodes only set for more than one code", results.list_ok, "count %d\n", results.granted_count);
	}
}

#define CLIENT "sync"
#define SET_TRACE_CALLBACK MQTTClient_setTraceCallback
#define SET_TRACE_LEVEL() MQTTClient_setTraceLevel(MQTTCLIENT_TRACE_ERROR)

#else

void trace_callback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Failed to remove heap item"))
	{
		++results.heap_errors;
		MyLog(LOGA_INFO, "Trace: %s", message);
	}
}

volatile int connected = 0;
int requested = 0; /* the number of topics in the current subscribe */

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
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

/* read the granted QoSs as the API documentation says: by the number of topics requested */
void onSubscribe(void* context, MQTTAsync_successData* response)
{
	int i;

	MyLog(LOGA_DEBUG, "In subscribe onSuccess callback");
	results.granted_count = requested;
	if (requested == 1)
		results.granted[0] = response->alt.qos;
	else if (response->alt.qosList)
		for (i = 0; i < requested; ++i)
			results.granted[i] = response->alt.qosList[i];
	results.success++;
}

void onSubscribe5(void* context, MQTTAsync_successData5* response)
{
	int i;

	MyLog(LOGA_DEBUG, "In subscribe onSuccess5 callback, reason code count %d", response->alt.sub.reasonCodeCount);
	results.eyecatcher_ok = (memcmp(response->struct_id, "MQSD", 4) == 0);
	results.reason_code = response->reasonCode;
	results.granted_count = response->alt.sub.reasonCodeCount;
	if (response->alt.sub.reasonCodeCount == 1)
	{
		results.list_ok = (response->alt.sub.reasonCodes == NULL);
		results.granted[0] = response->reasonCode;
	}
	else
	{
		results.list_ok = (response->alt.sub.reasonCodes != NULL);
		for (i = 0; results.list_ok && i < response->alt.sub.reasonCodeCount && i < MAX_TOPICS; ++i)
			results.granted[i] = response->alt.sub.reasonCodes[i];
	}
	results.success++;
}

void onSubscribeFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_DEBUG, "In subscribe onFailure callback, code %d", response->code);
	results.failure_code = response->code;
	results.failure++;
}

void onSubscribeFailure5(void* context, MQTTAsync_failureData5* response)
{
	MyLog(LOGA_DEBUG, "In subscribe onFailure5 callback, code %d reason code %d", response->code, response->reasonCode);
	results.failure_code = response->code;
	results.reason_code = response->reasonCode;
	results.failure++;
}

/**
 * Connect to the test server, subscribe to some topics, and wait for a subscribe callback.
 * @return 0 if the subscribe was sent, otherwise an error code
 */
int subscribe(int mqtt_version, int count)
{
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	MQTTAsync_connectOptions* connopts = (mqtt_version == MQTTVERSION_5) ? &opts5 : &opts;
	int qos[MAX_TOPICS] = {2, 2, 2};
	char uri[64];
	int rc;
	int wait = 0;

	memset(&results, '\0', sizeof(results));
	connected = 0;
	requested = count;
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = mqtt_version;
	rc = MQTTAsync_createWithOptions(&c, uri, "issue1744", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		return rc;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);

	connopts->keepAliveInterval = 20;
	if (mqtt_version == MQTTVERSION_5)
	{
		connopts->onSuccess5 = onConnect5;
		connopts->onFailure5 = onConnectFailure5;
		ropts.onSuccess5 = onSubscribe5;
		ropts.onFailure5 = onSubscribeFailure5;
	}
	else
	{
		connopts->MQTTVersion = mqtt_version;
		connopts->onSuccess = onConnect;
		connopts->onFailure = onConnectFailure;
		ropts.onSuccess = onSubscribe;
		ropts.onFailure = onSubscribeFailure;
	}
	rc = MQTTAsync_connect(c, connopts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	while (connected == 0 && ++wait < 100)
		MySleep(100);
	assert("connected", connected == 1, "connected %d\n", connected);
	if (connected != 1)
	{
		rc = MQTTASYNC_FAILURE;
		goto exit;
	}

	rc = MQTTAsync_subscribeMany(c, count, topics, qos, &ropts);
	assert("good rc from subscribeMany", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;

	wait = 0;
	while (results.success == 0 && results.failure == 0 && ++wait < 50)
		MySleep(100);
	MySleep(200); /* let connectionLost be called, and any second subscribe callback */
	MyLog(LOGA_INFO, "onSuccess %d, onFailure %d code %d reason code %d, connectionLost %d",
			results.success, results.failure, results.failure_code, results.reason_code, results.connection_lost);
	if (MQTTAsync_isConnected(c))
		MQTTAsync_disconnect(c, NULL);
	MySleep(100);
exit:
	MQTTAsync_destroy(&c);
	return rc;
}

/* check the outcome of a subscribe whose SUBACK has the wrong number of return codes */
void check_bad_suback(int mqtt_version, int count)
{
	assert("subscribe onSuccess not called", results.success == 0, "onSuccess called %d times\n", results.success);
	assert("subscribe onFailure called once", results.failure == 1, "onFailure called %d times\n", results.failure);
	assert("onFailure code is MQTTASYNC_FAILURE", results.failure_code == MQTTASYNC_FAILURE,
			"code was %d\n", results.failure_code);
	if (mqtt_version == MQTTVERSION_5)
		assert("reason code is protocol error", results.reason_code == MQTTREASONCODE_PROTOCOL_ERROR,
				"reason code was %d\n", results.reason_code);
}

/* check the outcome of a subscribe whose SUBACK is correct */
void check_good_suback(int mqtt_version, int count)
{
	int i;

	assert("subscribe onSuccess called once", results.success == 1, "onSuccess called %d times\n", results.success);
	assert("subscribe onFailure not called", results.failure == 0, "onFailure called %d times\n", results.failure);
	assert("granted count", results.granted_count == count, "count was %d\n", results.granted_count);
	for (i = 0; i < count; ++i)
		assert("granted QoS", results.granted[i] == GRANTED(i), "granted[%d] was %d\n", i, results.granted[i]);
	if (mqtt_version == MQTTVERSION_5)
	{
		assert("success data eyecatcher", results.eyecatcher_ok, "eyecatcher wrong%s\n", "");
		assert("reason code is the first code", results.reason_code == GRANTED(0), "reason code was %d\n", results.reason_code);
		assert("reasonCodes only set for more than one code", results.list_ok, "count %d\n", results.granted_count);
	}
}

#define CLIENT "async"
#define SET_TRACE_CALLBACK MQTTAsync_setTraceCallback
#define SET_TRACE_LEVEL() MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR)

#endif

struct test_case
{
	char* description;
	int mqtt_version;
	int topics;         /* the number of topics to subscribe to */
	int codes;          /* the number of return codes the server sends */
} test_cases[] =
{
	{NULL},
	{"3 topics, 1 return code", MQTTVERSION_3_1_1, 3, 1},
	{"3 topics, 2 return codes", MQTTVERSION_3_1_1, 3, 2},
	{"2 topics, 3 return codes", MQTTVERSION_3_1_1, 2, 3},
	{"MQTT 5, 3 topics, 1 reason code", MQTTVERSION_5, 3, 1},
	{"MQTT 5, 1 topic, 2 reason codes", MQTTVERSION_5, 1, 2},
	{"1 topic, 1 return code", MQTTVERSION_3_1_1, 1, 1},
	{"3 topics, 3 return codes", MQTTVERSION_3_1_1, 3, 3},
	{"MQTT 5, 1 topic, 1 reason code", MQTTVERSION_5, 1, 1},
	{"MQTT 5, 3 topics, 3 reason codes", MQTTVERSION_5, 3, 3},
};

#endif /* !_WINDOWS */


int run_test(int test_no)
{
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping test1744 %d on Windows", test_no);
	return 0;
#else
	struct test_case* t = &test_cases[test_no];
	char testname[160];
	int rc;

	snprintf(testname, sizeof(testname), "test1744-%d - %s client, %s", test_no, CLIENT, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;

	SET_TRACE_CALLBACK(trace_callback);
	SET_TRACE_LEVEL();
	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;
	server.codes = t->codes;
	server.subscribes = 0;

	rc = subscribe(t->mqtt_version, t->topics);
	assert("subscribe sent", rc == 0 && server.subscribes == 1, "rc %d, server received %d subscribes\n",
			rc, server.subscribes);
	if (t->topics == t->codes)
		check_good_suback(t->mqtt_version, t->topics);
	else
		check_bad_suback(t->mqtt_version, t->topics);
	assert("connectionLost not called", results.connection_lost == 0, "connectionLost called %d times\n", results.connection_lost);
	assert("no bad frees reported", results.heap_errors == 0, "%d bad frees reported\n", results.heap_errors);

	stop_server();
exit:
	SET_TRACE_CALLBACK(NULL);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
#endif
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 9; /* the number of test cases */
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
