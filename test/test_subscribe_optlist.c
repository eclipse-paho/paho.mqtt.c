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
 *******************************************************************************/

/**
 * @file
 * Test that an MQTT 5 SUBSCRIBE command for more than one topic is freed completely
 * when it is freed before it has been sent.
 *
 * MQTTAsync_subscribeMany allocates a list of subscribe options for more than one topic
 * in MQTT 5. It was freed only after the SUBSCRIBE packet had been sent, so it leaked
 * when the command was freed while still queued, as when the client is destroyed.
 *
 * The test runs its own minimal MQTT 5 server in a thread, which allows one inflight
 * message (Receive Maximum 1) and never acknowledges a PUBLISH. A QoS 1 publish then
 * holds back a subscribeMany by flow control, and the client is destroyed with the
 * SUBSCRIBE command still queued. The leak is reported by LeakSanitizer, in a build
 * with AddressSanitizer and PAHO_HIGH_PERFORMANCE.
 */

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if defined(_WIN32)
#include <sys/timeb.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
typedef HANDLE thread_t;
#define BAD_SOCKET INVALID_SOCKET
#define close_socket closesocket
#define SHUT_RDWR SD_BOTH
#define snprintf _snprintf
#else
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>
typedef int sock_t;
typedef pthread_t thread_t;
#define BAD_SOCKET (-1)
#define close_socket close
#endif

#include "MQTTAsync.h"

void usage(void)
{
	printf("Options:\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	int verbose;
} options =
{
	0,
};

void getopts(int argc, char** argv)
{
	int count = 1;

	while (count < argc)
	{
		if (strcmp(argv[count], "--verbose") == 0)
			options.verbose = 1;
		else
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
#if defined(_WIN32)
	struct timeb ts;
#else
	struct timeval ts;
#endif
	struct tm *timeinfo;

	if (LOGA_level == LOGA_DEBUG && options.verbose == 0)
	  return;

#if defined(_WIN32)
	ftime(&ts);
	timeinfo = localtime(&ts.time);
#else
	gettimeofday(&ts, NULL);
	timeinfo = localtime(&ts.tv_sec);
#endif
	strftime(msg_buf, 80, "%Y%m%d %H%M%S", timeinfo);
#if defined(_WIN32)
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3hu ", ts.millitm);
#else
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", (unsigned long)(ts.tv_usec / 1000L));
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


/*
 * A minimal MQTT 5 server: it accepts a CONNECT with a CONNACK allowing one inflight
 * message, counts the PUBLISH and SUBSCRIBE packets, and acknowledges none of them.
 */
struct server
{
	sock_t listen_fd;
	volatile sock_t fd;        /* the current connection, or BAD_SOCKET */
	char uri[64];
	thread_t thread;
	volatile int publishes;    /* PUBLISH packets received */
	volatile int subscribes;   /* SUBSCRIBE packets received */
} server;

/* read one packet, returning its first byte in type */
static int read_packet(sock_t fd, unsigned char* type, unsigned char* buf, int buflen)
{
	unsigned char b;
	int multiplier = 1, got = 0, len = 0;

	if (recv(fd, (char*)type, 1, 0) != 1)
		return -1;
	do
	{
		if (recv(fd, (char*)&b, 1, 0) != 1)
			return -1;
		len += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	if (len > buflen)
		return -1;
	while (got < len)
	{
		int n = (int)recv(fd, (char*)buf + got, len - got, 0);
		if (n <= 0)
			return -1;
		got += n;
	}
	return 0;
}

#if defined(_WIN32)
static DWORD WINAPI server_thread(LPVOID arg)
#else
static void* server_thread(void* arg)
#endif
{
	struct server* s = (struct server*)arg;
	sock_t fd;

	while ((fd = accept(s->listen_fd, NULL, NULL)) != BAD_SOCKET)
	{
		unsigned char type;
		unsigned char buf[1024];

		s->fd = fd;
		while (read_packet(fd, &type, buf, sizeof(buf)) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT */
			{
				/* success, with the property Receive Maximum (0x21) 1 */
				unsigned char connack[] = {0x20, 0x06, 0x00, 0x00, 0x03, 0x21, 0x00, 0x01};

				send(fd, (char*)connack, sizeof(connack), 0);
			}
			else if ((type >> 4) == 3) /* PUBLISH */
				s->publishes++;
			else if ((type >> 4) == 8) /* SUBSCRIBE */
				s->subscribes++;
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};

				send(fd, (char*)pingresp, sizeof(pingresp), 0);
			}
			else if ((type >> 4) == 14) /* DISCONNECT */
				break;
		}
		s->fd = BAD_SOCKET;
		close_socket(fd);
	}
#if defined(_WIN32)
	return 0;
#else
	return NULL;
#endif
}

static int start_server(struct server* s)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	s->fd = BAD_SOCKET;
	s->publishes = 0;
	s->subscribes = 0;
	if ((s->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) == BAD_SOCKET)
		return -1;
	setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, (char*)&on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;
	if (bind(s->listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
		listen(s->listen_fd, 5) != 0 ||
		getsockname(s->listen_fd, (struct sockaddr*)&addr, &len) != 0)
		return -1;
	snprintf(s->uri, sizeof(s->uri), "tcp://127.0.0.1:%d", ntohs(addr.sin_port));
#if defined(_WIN32)
	return ((s->thread = CreateThread(NULL, 0, server_thread, s, 0, NULL)) == NULL) ? -1 : 0;
#else
	return pthread_create(&s->thread, NULL, server_thread, s);
#endif
}

static void stop_server(struct server* s)
{
	sock_t fd = s->fd;

	if (fd != BAD_SOCKET)
		shutdown(fd, SHUT_RDWR);
	shutdown(s->listen_fd, SHUT_RDWR);
	close_socket(s->listen_fd);
#if defined(_WIN32)
	WaitForSingleObject(s->thread, INFINITE);
	CloseHandle(s->thread);
#else
	pthread_join(s->thread, NULL);
#endif
}


struct
{
	volatile int connect_success;
	volatile int connect_failure;
	volatile int subscribe_success;
	volatile int subscribe_failure;
	volatile int subscribe_failure_code;
} results;

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData5* response)
{
	MyLog(LOGA_DEBUG, "In connect onSuccess callback");
	results.connect_success++;
}

void onConnectFailure(void* context, MQTTAsync_failureData5* response)
{
	MyLog(LOGA_DEBUG, "In connect onFailure callback, code %d", response ? response->code : 0);
	results.connect_failure++;
}

void onSubscribe(void* context, MQTTAsync_successData5* response)
{
	MyLog(LOGA_DEBUG, "In subscribe onSuccess callback");
	results.subscribe_success++;
}

void onSubscribeFailure(void* context, MQTTAsync_failureData5* response)
{
	MyLog(LOGA_DEBUG, "In subscribe onFailure callback, code %d", response ? response->code : 0);
	results.subscribe_failure_code = response ? response->code : 0;
	results.subscribe_failure++;
}

/* wait up to timeout milliseconds for *value to reach at least target */
static int wait_for(volatile int* value, int target, long timeout)
{
	long waited = 0;

	while (*value < target && waited < timeout)
	{
		MySleep(50L);
		waited += 50L;
	}
	return *value >= target;
}


int test_queued_subscribe_many(void)
{
	char* testname = "test_subscribe_optlist - destroy with an MQTT 5 subscribeMany still queued";
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer5;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer5;
	MQTTAsync_responseOptions pubopts = MQTTAsync_responseOptions_initializer;
	MQTTAsync_responseOptions subopts = MQTTAsync_responseOptions_initializer;
	MQTTAsync_message msg = MQTTAsync_message_initializer;
	MQTTSubscribe_options optlist[2] = {MQTTSubscribe_options_initializer, MQTTSubscribe_options_initializer};
	char* topics[2] = {"subscribe_optlist/a", "subscribe_optlist/b"};
	int qoss[2] = {1, 2};
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	memset(&results, '\0', sizeof(results));

	rc = start_server(&server);
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	rc = MQTTAsync_createWithOptions(&c, server.uri, "subscribe_optlist", MQTTCLIENT_PERSISTENCE_NONE,
			NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, NULL, NULL, messageArrived, NULL);

	opts.keepAliveInterval = 20;
	opts.onSuccess5 = onConnect;
	opts.onFailure5 = onConnectFailure;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;
	wait_for(&results.connect_success, 1, 5000L);
	assert("connected", results.connect_success == 1, "connect onSuccess called %d times\n", results.connect_success);
	if (results.connect_success != 1)
		goto destroy;

	/* the server never acknowledges this message, so it uses up the one inflight slot */
	msg.payload = "x";
	msg.payloadlen = 1;
	msg.qos = 1;
	rc = MQTTAsync_sendMessage(c, "subscribe_optlist/pub", &msg, &pubopts);
	assert("good rc from sendMessage", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	wait_for(&server.publishes, 1, 5000L);
	assert("server received the PUBLISH", server.publishes == 1, "publishes %d\n", server.publishes);

	optlist[0].noLocal = 1;
	optlist[1].retainAsPublished = 1;
	subopts.onSuccess5 = onSubscribe;
	subopts.onFailure5 = onSubscribeFailure;
	subopts.subscribeOptionsCount = 2;
	subopts.subscribeOptionsList = optlist;
	rc = MQTTAsync_subscribeMany(c, 2, topics, qoss, &subopts);
	assert("good rc from subscribeMany", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

	MySleep(500L);
	assert("SUBSCRIBE held back by flow control", server.subscribes == 0, "subscribes %d\n", server.subscribes);

destroy:
	/* destroy with the SUBSCRIBE command still queued */
	MQTTAsync_destroy(&c);
	if (rc == MQTTASYNC_SUCCESS && results.connect_success == 1)
	{
		assert("subscribe onFailure called", results.subscribe_failure == 1,
				"subscribe onFailure called %d times\n", results.subscribe_failure);
		assert("subscribe failure code", results.subscribe_failure_code == MQTTASYNC_OPERATION_INCOMPLETE,
				"code was %d\n", results.subscribe_failure_code);
		assert("subscribe onSuccess not called", results.subscribe_success == 0,
				"subscribe onSuccess called %d times\n", results.subscribe_success);
	}
stop:
	stop_server(&server);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
#if defined(_WIN32)
	WSADATA wsaData;

	WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

	getopts(argc, argv);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);

	rc = test_queued_subscribe_many();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");
#if defined(_WIN32)
	WSACleanup();
#endif
	return rc;
}
