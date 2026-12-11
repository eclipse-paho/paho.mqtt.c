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
 * Test that the asynchronous client matches an ack to a command of the right type
 * (Eclipse security report #1568).
 *
 * Publishes, subscribes and unsubscribes share message ids, but the client matched a SUBACK,
 * UNSUBACK, PUBACK, PUBREC or PUBCOMP to the first command waiting for a response with that
 * message id, whatever its type. A server could answer a QoS 1 publish with a SUBACK, for
 * instance, so that the publish command was completed as a subscribe and freed, while the
 * stored publication still used its topic and payload.
 *
 * The test runs its own minimal MQTT server in a thread, which answers each request first with
 * an ack of the wrong type, with the request's message id, and then with the right ack. No broker
 * is needed. Each request must succeed once, after the right ack, with its own success data.
 */

#include "MQTTAsync.h"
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
	printf("  --test_no <n>  1: PUBLISH answered by SUBACK; 2: SUBSCRIBE by PUBACK;\n"
	       "                 3: UNSUBSCRIBE by SUBACK; 4: SUBSCRIBE by UNSUBACK (default all)\n");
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

#define TOPIC "async wrong ack"
#define PAYLOAD "a QoS 1 message"

/* the wrong ack the server sends first, for each test */
enum { WRONG_SUBACK = 0x90, WRONG_PUBACK = 0x40, WRONG_UNSUBACK = 0xB0 };

struct test_case
{
	char* description;
	int request;    /* the request the test makes: PUBLISH 3, SUBSCRIBE 8, UNSUBSCRIBE 10 */
	int wrong_ack;  /* the first byte of the wrong ack the server sends first */
} test_cases[] =
{
	{NULL, 0, 0},
	{"QoS 1 PUBLISH answered by SUBACK, then PUBACK", 3, WRONG_SUBACK},
	{"SUBSCRIBE answered by PUBACK, then SUBACK", 8, WRONG_PUBACK},
	{"UNSUBSCRIBE answered by SUBACK, then UNSUBACK", 10, WRONG_SUBACK},
	{"SUBSCRIBE answered by UNSUBACK, then SUBACK", 8, WRONG_UNSUBACK},
};

/*
 * A minimal MQTT 3.1.1 server, enough for this test: it accepts connections one after the other,
 * answers CONNECT and PINGREQ, and answers a QoS 1 PUBLISH, SUBSCRIBE or UNSUBSCRIBE with
 * server.wrong_ack, then with the right ack, both with the request's message id.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int wrong_ack;
	volatile int wrong_acks_sent;
	volatile int right_acks_sent;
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

/* send an ack: the first byte, then the message id, and for SUBACK a granted QoS of 1 */
void send_ack(int fd, unsigned char first, unsigned char msb, unsigned char lsb)
{
	unsigned char ack[5] = {first, 0x02, msb, lsb, 0x01};

	if (first == 0x90)
		ack[1] = 0x03;
	send(fd, ack, ack[1] + 2, 0);
}

void* server_thread(void* arg)
{
	int fd;

	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char type;
		unsigned char buf[1024];
		int len = 0;

		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			int packet_type = type >> 4;
			unsigned char right_ack = 0;
			int idpos = 0;

			if (packet_type == 1) /* CONNECT */
			{
				unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};
				send(fd, connack, sizeof(connack), 0);
			}
			else if (packet_type == 3 && ((type >> 1) & 3) == 1 && len >= 2) /* QoS 1 PUBLISH */
			{
				idpos = 2 + (buf[0] << 8) + buf[1]; /* after the topic name */
				right_ack = 0x40;
			}
			else if (packet_type == 8) /* SUBSCRIBE */
				right_ack = 0x90;
			else if (packet_type == 10) /* UNSUBSCRIBE */
				right_ack = 0xB0;
			else if (packet_type == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, pingresp, sizeof(pingresp), 0);
			}
			else if (packet_type == 14) /* DISCONNECT */
				break;

			if (right_ack && idpos + 2 <= len)
			{
				send_ack(fd, (unsigned char)server.wrong_ack, buf[idpos], buf[idpos + 1]);
				server.wrong_acks_sent++;
				usleep(200000L); /* so that the client handles the wrong ack on its own */
				server.right_acks_sent++; /* before the client can see it */
				send_ack(fd, right_ack, buf[idpos], buf[idpos + 1]);
			}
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
	volatile int connected;
	volatile int connection_lost;
	volatile int heap_errors;   /* bad frees and leaks reported in the trace by heap tracking */
	volatile int success;       /* the number of times the request's onSuccess was called */
	volatile int failure;       /* the number of times the request's onFailure was called */
	volatile int data_ok;       /* the success data was for the request made */
	volatile int after_right_ack; /* onSuccess was called after the right ack was sent */
	volatile int disconnected;
} results;

int request = 0; /* the request being made: 3, 8 or 10 */

void trace_callback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Some memory not freed") || strstr(message, "Failed to remove heap item"))
	{
		MyLog(LOGA_INFO, "Heap error: %s", message);
		results.heap_errors++;
	}
	else if (strstr(message, "Heap element size"))
		MyLog(LOGA_INFO, "%s", message);
}

void connectionLost(void* context, char* cause)
{
	results.connection_lost++;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	results.connected = 1;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	results.connected = -1;
}

void onSuccess(void* context, MQTTAsync_successData* response)
{
	MyLog(LOGA_INFO, "onSuccess for request %d, server sent %d wrong acks", request, server.wrong_acks_sent);
	results.success++;
	results.after_right_ack = server.right_acks_sent > 0;
	if (request == 3)
		results.data_ok = response->alt.pub.destinationName != NULL &&
			strcmp(response->alt.pub.destinationName, TOPIC) == 0 &&
			response->alt.pub.message.payloadlen == (int)strlen(PAYLOAD) &&
			response->alt.pub.message.payload != NULL &&
			memcmp(response->alt.pub.message.payload, PAYLOAD, strlen(PAYLOAD)) == 0;
	else if (request == 8)
		results.data_ok = response->alt.qos == 1;
	else
		results.data_ok = 1;
}

void onFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_INFO, "onFailure for request %d, code %d", request, response ? response->code : 0);
	results.failure++;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	results.disconnected = 1;
}

#endif /* !_WINDOWS */


int run_test(int test_no)
{
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping test_async_wrong_ack %d on Windows", test_no);
	return 0;
#else
	struct test_case* t = &test_cases[test_no];
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	char uri[64];
	char testname[160];
	int rc, i;

	snprintf(testname, sizeof(testname), "test_async_wrong_ack-%d - %s", test_no, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	memset((void*)&results, '\0', sizeof(results));
	request = t->request;

	MQTTAsync_setTraceCallback(trace_callback);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);
	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;
	server.wrong_ack = t->wrong_ack;
	server.wrong_acks_sent = server.right_acks_sent = 0;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTAsync_create(&c, uri, "async wrong ack", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);

	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.cleansession = 1;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	for (i = 0; i < 500 && results.connected == 0; ++i)
		MySleep(10);
	assert("connected", results.connected == 1, "connected was %d\n", results.connected);
	if (results.connected != 1)
		goto destroy;

	ropts.onSuccess = onSuccess;
	ropts.onFailure = onFailure;
	if (t->request == 3)
	{
		MQTTAsync_message msg = MQTTAsync_message_initializer;

		msg.payload = PAYLOAD;
		msg.payloadlen = (int)strlen(PAYLOAD);
		msg.qos = 1;
		rc = MQTTAsync_sendMessage(c, TOPIC, &msg, &ropts);
	}
	else if (t->request == 8)
		rc = MQTTAsync_subscribe(c, TOPIC, 1, &ropts);
	else
		rc = MQTTAsync_unsubscribe(c, TOPIC, &ropts);
	assert("good rc from request", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

	/* the wrong ack is sent 200ms before the right one */
	for (i = 0; i < 300 && results.success + results.failure == 0; ++i)
		MySleep(10);
	MySleep(300); /* to see any further callbacks */

	assert("wrong ack sent", server.wrong_acks_sent == 1, "wrong acks sent %d\n", server.wrong_acks_sent);
	assert("onSuccess called once", results.success == 1, "onSuccess called %d times\n", results.success);
	assert("onFailure not called", results.failure == 0, "onFailure called %d times\n", results.failure);
	assert("success data for the request made", results.data_ok, "data_ok was %d\n", results.data_ok);
	assert("onSuccess called after the right ack", results.after_right_ack, "after_right_ack was %d\n",
			results.after_right_ack);

	dopts.onSuccess = onDisconnect;
	rc = MQTTAsync_disconnect(c, &dopts);
	for (i = 0; i < 300 && results.disconnected == 0; ++i)
		MySleep(10);
	assert("connectionLost not called", results.connection_lost == 0, "connectionLost called %d times\n",
			results.connection_lost);

destroy:
	/* the library terminates when the last client is destroyed, and reports any memory not freed */
	MQTTAsync_destroy(&c);
	assert("no bad frees or memory left unfreed", results.heap_errors == 0, "%d heap errors\n", results.heap_errors);
stop:
	stop_server();
exit:
	MQTTAsync_setTraceCallback(NULL);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
#endif
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 4; /* the number of test cases */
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
