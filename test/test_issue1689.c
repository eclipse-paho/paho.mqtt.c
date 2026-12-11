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
 * Test for issue 1689: requests in progress when the connection was lost, which can't complete on
 * the next connection, were kept if the session was: subscribes, unsubscribes, and QoS 0 publishes
 * partly written. Their callbacks weren't called, and memory use grew with each reconnection.
 *
 * The test runs its own minimal MQTT server in a thread, so no broker is needed. It always reports
 * that the session is present, and closes the first CLOSES connections without answering the
 * request the client makes on each, which must then fail once. On the next connection it answers
 * all requests.  A QoS 1 publish sent on the first connection, which is part of the session, must
 * not fail, but be sent again and succeed.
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
#include <signal.h>
#include <unistd.h>
#else
#include <windows.h>
#define snprintf _snprintf
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: SUBSCRIBE; 2: UNSUBSCRIBE; 3: QoS 0 PUBLISH (default all)\n");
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

#define TOPIC "issue 1689"
#define CLOSES 3
#define BIG_LEN (20 * 1024 * 1024)

enum { SUBSCRIBE_TEST = 1, UNSUBSCRIBE_TEST, QOS0_TEST };

struct
{
	volatile int listen_fd;
	int port;
	pthread_t thread;
	volatile int closes;       /* the number of connections closed without answering a request */
	volatile int dup_publish;  /* the number of times the QoS 1 publish was sent again */
} server = {-1, 0};

int test_no = 0;

int read_bytes(int fd, unsigned char* buf, int len)
{
	int got = 0;

	while (got < len)
	{
		int n = (int)recv(fd, buf + got, (size_t)(len - got), 0);
		if (n <= 0)
			return -1;
		got += n;
	}
	return 0;
}

void* server_thread(void* arg)
{
	int fd;
	int listen_fd = server.listen_fd; /* stop_server sets server.listen_fd to -1 */

	while ((fd = accept(listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char type;
		unsigned char buf[1024];

		while (read_bytes(fd, &type, 1) == 0)
		{
			int packet_type = type >> 4, qos = (type >> 1) & 3;
			int multiplier = 1, len = 0;
			unsigned char b;

			do
			{
				if (read_bytes(fd, &b, 1) != 0)
					goto closed;
				len += (b & 127) * multiplier;
				multiplier *= 128;
			} while (b & 128);

			if (packet_type == 3 && qos == 0 && server.closes < CLOSES)
			{
				usleep(300000L); /* read no more, so the client can write only part of it */
				server.closes++;
				break;
			}
			if (packet_type == 3 && qos == 0)
			{
				while (len > 0)
				{
					int chunk = len < (int)sizeof(buf) ? len : (int)sizeof(buf);
					if (read_bytes(fd, buf, chunk) != 0)
						goto closed;
					len -= chunk;
				}
				continue;
			}
			if (len > (int)sizeof(buf) || read_bytes(fd, buf, len) != 0)
				break;

			if (packet_type == 1) /* CONNECT: accepted, session present */
			{
				unsigned char connack[] = {0x20, 0x02, 0x01, 0x00};
				send(fd, connack, sizeof(connack), 0);
			}
			else if (packet_type == 3 && qos == 1 && server.closes >= CLOSES)
			{
				int idpos = 2 + (buf[0] << 8) + buf[1]; /* after the topic name */
				unsigned char puback[] = {0x40, 0x02, buf[idpos], buf[idpos + 1]};

				if (type & 0x08)
					server.dup_publish++;
				send(fd, puback, sizeof(puback), 0);
			}
			else if (packet_type == 8 || packet_type == 10) /* SUBSCRIBE, UNSUBSCRIBE */
			{
				unsigned char ack[] = {packet_type == 8 ? 0x90 : 0xB0, packet_type == 8 ? 3 : 2, buf[0], buf[1], 0};

				if (server.closes < CLOSES)
				{
					server.closes++;
					break;
				}
				send(fd, ack, (size_t)(ack[1] + 2), 0);
			}
			else if (packet_type == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, pingresp, sizeof(pingresp), 0);
			}
			else if (packet_type == 14) /* DISCONNECT */
				break;
		}
closed:
		close(fd);
		if (server.listen_fd < 0)
			break;
	}
	return NULL;
}

int start_server(void)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	server.closes = server.dup_publish = 0;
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
		/* connect to it, to end its wait in accept on every platform */
		int fd, listen_fd = server.listen_fd;
		struct sockaddr_in addr;

		server.listen_fd = -1;
		memset(&addr, '\0', sizeof(addr));
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = htons((unsigned short)server.port);
		if ((fd = socket(AF_INET, SOCK_STREAM, 0)) >= 0)
		{
			connect(fd, (struct sockaddr*)&addr, sizeof(addr));
			close(fd);
		}
		pthread_join(server.thread, NULL);
		close(listen_fd);
	}
}

struct
{
	volatile int connected;       /* the number of times connected */
	volatile int connection_lost;
	volatile int heap_errors;     /* bad frees and leaks reported in the trace by heap tracking */
	volatile int success;         /* of the requests made on each connection */
	volatile int failure;
	volatile int wrong_code;
	volatile int pub_success;     /* of the QoS 1 publish */
	volatile int pub_failure;
	volatile int disconnected;
} results;

char* big = NULL;

void trace_callback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Some memory not freed") || strstr(message, "Failed to remove heap item"))
	{
		MyLog(LOGA_INFO, "Heap error: %s", message);
		results.heap_errors++;
	}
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

void onSuccess(void* context, MQTTAsync_successData* response)
{
	results.success++;
}

void onFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_DEBUG, "onFailure for request, code %d", response->code);
	results.failure++;
	/* an interrupted write can be reported as a socket error instead */
	if (response->code != MQTTASYNC_OPERATION_INCOMPLETE && test_no != QOS0_TEST)
		results.wrong_code++;
}

void onPubSuccess(void* context, MQTTAsync_successData* response)
{
	results.pub_success++;
}

void onPubFailure(void* context, MQTTAsync_failureData* response)
{
	results.pub_failure++;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	results.disconnected = 1;
}

/* on every connection, make the request being tested, after a QoS 1 publish on the first */
void onConnected(void* context, char* cause)
{
	MQTTAsync c = (MQTTAsync)context;
	MQTTAsync_responseOptions ropts = MQTTAsync_responseOptions_initializer;
	int rc = 0;

	if (++results.connected == 1 && test_no != QOS0_TEST)
	{
		ropts.onSuccess = onPubSuccess;
		ropts.onFailure = onPubFailure;
		rc = MQTTAsync_send(c, TOPIC, 4, "qos1", 1, 0, &ropts);
		assert("good rc from QoS 1 publish", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	}
	ropts.onSuccess = onSuccess;
	ropts.onFailure = onFailure;
	if (test_no == SUBSCRIBE_TEST)
		rc = MQTTAsync_subscribe(c, TOPIC, 0, &ropts);
	else if (test_no == UNSUBSCRIBE_TEST)
		rc = MQTTAsync_unsubscribe(c, TOPIC, &ropts);
	else
		rc = MQTTAsync_send(c, TOPIC, BIG_LEN, big, 0, 0, &ropts);
	assert("good rc from request", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
}

#endif /* !_WINDOWS */


int run_test(int no)
{
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping test_issue1689 %d on Windows", no);
	return 0;
#else
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	char uri[64];
	int rc, i;

	MyLog(LOGA_INFO, "Starting test_issue1689-%d", no);
	tests = failures = 0;
	memset((void*)&results, '\0', sizeof(results));
	test_no = no;

	signal(SIGPIPE, SIG_IGN);
	if ((big = malloc(BIG_LEN)) == NULL)
		return 1;
	memset(big, 'x', BIG_LEN);
	MQTTAsync_setTraceCallback(trace_callback);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);
	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTAsync_create(&c, uri, "test_issue1689", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);
	MQTTAsync_setConnected(c, c, onConnected);

	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.cleansession = 0;
	opts.automaticReconnect = 1;
	opts.minRetryInterval = 1;
	opts.maxRetryInterval = 1;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

	/* the timeouts that trigger a reconnect are checked every 3 seconds */
	for (i = 0; i < 4000 && (results.success == 0 || (no != QOS0_TEST && results.pub_success == 0)); ++i)
		MySleep(10);
	MySleep(200); /* to see any further callbacks */

	assert("connections closed by the server", server.closes == CLOSES, "closes was %d\n", server.closes);
	assert("connectionLost called for each", results.connection_lost == CLOSES, "connectionLost called %d times\n",
			results.connection_lost);
	assert("each request not answered failed once", results.failure == CLOSES, "onFailure called %d times\n",
			results.failure);
	assert("failed with MQTTASYNC_OPERATION_INCOMPLETE", results.wrong_code == 0, "%d had another code\n",
			results.wrong_code);
	assert("the last request succeeded once", results.success == 1, "onSuccess called %d times\n", results.success);
	if (no != QOS0_TEST)
	{
		assert("QoS 1 publish sent again", server.dup_publish >= 1, "dup_publish was %d\n", server.dup_publish);
		assert("QoS 1 publish succeeded once", results.pub_success == 1, "onSuccess called %d times\n",
				results.pub_success);
		assert("QoS 1 publish didn't fail", results.pub_failure == 0, "onFailure called %d times\n",
				results.pub_failure);
	}

	dopts.onSuccess = onDisconnect;
	rc = MQTTAsync_disconnect(c, &dopts);
	for (i = 0; i < 300 && results.disconnected == 0; ++i)
		MySleep(10);
	i = results.failure;
	/* the library terminates when the last client is destroyed, and reports any memory not freed */
	MQTTAsync_destroy(&c);
	assert("no requests left to fail", results.failure == i, "%d failed\n", results.failure - i);
	assert("no bad frees or memory left unfreed", results.heap_errors == 0, "%d heap errors\n", results.heap_errors);
stop:
	stop_server();
exit:
	MQTTAsync_setTraceCallback(NULL);
	free(big);
	big = NULL;
	MyLog(LOGA_INFO, "%s: test test_issue1689-%d. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", no, tests, failures);
	return failures;
#endif
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 3; /* the number of test cases */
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
