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
 *    Ian Craggs - initial implementation of test_issue1541.c, the harness this test is adapted from
 *    skyscater - reproducer in issue #1776, which the tests are adapted from
 *    Elsa-is-My-Muse - adaptation for issue #1776, disconnect completion latency
 *******************************************************************************/

/**
 * @file
 * Test for issue 1776: MQTTAsync_disconnect() with messages in flight completed up to
 * about 3 seconds after its timeout expired or the last PUBACK arrived.
 *
 * MQTTAsync_disconnect() waits for in-flight QoS 1 and 2 messages to be acknowledged,
 * up to its timeout. Whether the timeout had expired, or nothing was in flight any
 * more, was only checked when MQTTAsync_checkTimeouts() ran, and that returned early
 * unless 3 seconds had passed since its last run. A PUBACK woke the send thread, but
 * its check of the pending disconnect stopped at the same throttle. Now a pending
 * disconnect is checked on every send thread wakeup, and the send thread waits no
 * longer than the time until the disconnect timeout is due.
 *
 * The test runs its own minimal MQTT 3.1.1 server in a thread, which acknowledges no
 * PUBLISH unless the test sends the PUBACK, so no broker is needed.
 *
 * Test 1: timeout 3500 ms, no PUBACK: the disconnect completes at about 3500 ms,
 *         not about 6000 ms.
 * Test 2: timeout 10000 ms, PUBACK 500 ms after the disconnect call: the disconnect
 *         completes at about 500 ms, not about 3500 ms.
 */

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>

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
	printf("  --test_no <n>  1: disconnect timeout expires; 2: PUBACK arrives before the timeout (default all)\n");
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

#define TOPIC "issue1776/disconnect"
#define MAX_LATE_MS 500 /* the disconnect must complete within this of the timeout or PUBACK */

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)(t.tv_sec * 1000L + t.tv_nsec / 1000000L);
}

/*
 * A minimal MQTT 3.1.1 server, enough for this test: it accepts connections one after
 * the other, answers CONNECT and PINGREQ, notes the packet id of any PUBLISH, records
 * when it receives DISCONNECT and when the client closes the connection, and never
 * acknowledges a PUBLISH itself.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int conn_fd;
	volatile int msgid;
	volatile long t_disconnect;   /* when DISCONNECT was received */
	volatile long t_closed;       /* when the client closed the connection */
} server = {-1, 0, 0, -1, 0, -1, -1};

/* read one packet: its first byte in type, and its remaining body in buf */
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

	(void)arg;
	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char type, buf[1024];
		int len = 0;

		server.conn_fd = fd;
		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT */
			{
				unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};
				send(fd, connack, sizeof(connack), 0);
			}
			else if ((type >> 4) == 3) /* PUBLISH: topic name length, topic name, then packet id */
			{
				int topiclen = (len >= 2) ? (buf[0] << 8 | buf[1]) : 0;

				if (len >= 2 + topiclen + 2)
					server.msgid = buf[2 + topiclen] << 8 | buf[3 + topiclen];
			}
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, pingresp, sizeof(pingresp), 0);
			}
			else if ((type >> 4) == 14) /* DISCONNECT */
				server.t_disconnect = now_ms();
		}
		server.t_closed = now_ms();
		server.conn_fd = -1;
		close(fd);
	}
	return NULL;
}

int start_server(void)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	server.conn_fd = -1;
	server.msgid = 0;
	server.t_disconnect = server.t_closed = -1;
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

/* send a PUBACK for the PUBLISH the server saw */
void send_puback(void)
{
	int fd = server.conn_fd;
	unsigned char ack[] = {0x40, 0x02, (unsigned char)(server.msgid >> 8), (unsigned char)server.msgid};

	if (fd >= 0)
		send(fd, ack, sizeof(ack), 0);
}


struct
{
	volatile int connected;
	volatile int connection_lost;
	volatile int disconnect_success;
	volatile int disconnect_failure;
	volatile int disconnect_failure_code;
	volatile long t_success;
} results;

void onConnect(void* context, MQTTAsync_successData* response)
{
	(void)context;
	(void)response;
	results.connected = 1;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	(void)context;
	MyLog(LOGA_INFO, "In connect onFailure callback, rc %d", response ? response->code : 0);
	results.connected = -1;
}

void connectionLost(void* context, char* cause)
{
	(void)context;
	(void)cause;
	MyLog(LOGA_INFO, "In connectionLost callback");
	results.connection_lost++;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	(void)context;
	(void)topicLen;
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	(void)context;
	(void)response;
	MyLog(LOGA_INFO, "In disconnect onSuccess callback");
	results.disconnect_success++;
	results.t_success = now_ms();
}

void onDisconnectFailure(void* context, MQTTAsync_failureData* response)
{
	(void)context;
	MyLog(LOGA_INFO, "In disconnect onFailure callback, rc %d", response ? response->code : 0);
	results.disconnect_failure++;
	results.disconnect_failure_code = response ? response->code : 0;
}

struct test_case
{
	char* description;
	int timeout;    /* disconnect timeout in ms */
	int puback_ms;  /* when to send the PUBACK after the call, or -1 for never */
	int expected;   /* when the disconnect should complete, in ms after the call */
} test_cases[] =
{
	{NULL},
	{"disconnect timeout expires with no PUBACK", 3500, -1, 3500},
	{"PUBACK arrives before the disconnect timeout", 10000, 500, 500},
};

#endif /* !defined(_WINDOWS) */


int run_test(int test_no)
{
#if defined(_WINDOWS)
	(void)test_no;
	MyLog(LOGA_INFO, "Skipping test1776 %d on Windows", test_no);
	return 0;
#else
	struct test_case* t = &test_cases[test_no];
	char testname[160];
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_message pubmsg = MQTTAsync_message_initializer;
	char uri[64];
	long t_call, deadline, late;
	int rc, count;

	snprintf(testname, sizeof(testname), "test1776-%d - %s", test_no, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	results.connected = 0;
	results.connection_lost = 0;
	results.disconnect_success = 0;
	results.disconnect_failure = 0;
	results.disconnect_failure_code = 0;
	results.t_success = -1;

	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTAsync_create(&c, uri, "issue1776", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 30;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	for (count = 0; results.connected == 0 && count < 100; ++count)
		MySleep(100);
	assert("connected", results.connected == 1, "connected %d\n", results.connected);
	if (results.connected != 1)
		goto destroy;

	pubmsg.payload = "inflight message";
	pubmsg.payloadlen = (int)strlen(pubmsg.payload);
	pubmsg.qos = 1;
	rc = MQTTAsync_sendMessage(c, TOPIC, &pubmsg, NULL);
	assert("good rc from sendMessage", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;
	for (count = 0; server.msgid == 0 && count < 100; ++count)
		MySleep(100);
	assert("server received the PUBLISH", server.msgid != 0, "msgid %d\n", server.msgid);
	if (server.msgid == 0)
		goto destroy;

	dopts.timeout = t->timeout;
	dopts.onSuccess = onDisconnect;
	dopts.onFailure = onDisconnectFailure;
	t_call = now_ms();
	rc = MQTTAsync_disconnect(c, &dopts);
	assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;

	if (t->puback_ms >= 0)
	{
		MySleep(t->puback_ms); /* let the disconnect wait for the in-flight message */
		send_puback();
	}

	/* wait for the disconnect callback and the connection to close */
	deadline = t_call + t->expected + 10000;
	while ((results.disconnect_success == 0 || server.t_closed < 0) && now_ms() < deadline)
		MySleep(1);
	MySleep(200); /* allow any other callbacks to run */

	MyLog(LOGA_INFO, "timeout %d ms, PUBACK %s: expected after %d ms", t->timeout,
			(t->puback_ms >= 0) ? "sent after the call" : "never sent", t->expected);
	if (server.t_disconnect >= 0)
		MyLog(LOGA_INFO, "  DISCONNECT         after %5ld ms", server.t_disconnect - t_call);
	else
		MyLog(LOGA_INFO, "  no DISCONNECT received");
	if (server.t_closed >= 0)
		MyLog(LOGA_INFO, "  connection closed  after %5ld ms", server.t_closed - t_call);
	else
		MyLog(LOGA_INFO, "  connection not closed");
	if (results.t_success >= 0)
		MyLog(LOGA_INFO, "  onSuccess          after %5ld ms", results.t_success - t_call);
	else
		MyLog(LOGA_INFO, "  no onSuccess");

	assert("disconnect onSuccess called", results.disconnect_success == 1,
			"onSuccess called %d times\n", results.disconnect_success);
	assert("disconnect onFailure not called", results.disconnect_failure == 0,
			"onFailure called %d times, code %d\n", results.disconnect_failure, results.disconnect_failure_code);
	assert("connectionLost not called", results.connection_lost == 0,
			"connectionLost called %d times\n", results.connection_lost);
	assert("DISCONNECT sent", server.t_disconnect >= 0,
			"t_disconnect %ld\n", server.t_disconnect);
	assert("connection closed", server.t_closed >= 0,
			"t_closed %ld\n", server.t_closed);

	late = (results.t_success >= 0) ? results.t_success - t_call - t->expected : now_ms() - t_call;
	assert("disconnect completed in time", late <= MAX_LATE_MS,
			"onSuccess was %ld ms late (limit %d ms)\n", late, MAX_LATE_MS);
	if (server.t_disconnect >= 0)
	{
		long disconnect_late = server.t_disconnect - t_call - t->expected;
		assert("DISCONNECT sent in time", disconnect_late <= MAX_LATE_MS,
				"DISCONNECT was %ld ms late (limit %d ms)\n", disconnect_late, MAX_LATE_MS);
	}
	if (server.t_closed >= 0)
	{
		long closed_late = server.t_closed - t_call - t->expected;
		assert("connection closed in time", closed_late <= MAX_LATE_MS,
				"connection was closed %ld ms late (limit %d ms)\n", closed_late, MAX_LATE_MS);
	}

destroy:
	if (c)
		MQTTAsync_destroy(&c);
stop:
	stop_server();
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			testname, (failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
#endif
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
