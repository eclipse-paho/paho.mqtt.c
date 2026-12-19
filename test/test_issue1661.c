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
 *    Ian Craggs - initial implementation, with the scenario from
 *                 Thomas Nielens' reproducer in issue 1661 and PR 1670
 *******************************************************************************/

/**
 * @file
 * Test for issue 1661: reconnecting with a serverURIs list.
 *
 * A connect works through the serverURIs list from the first entry until one of them
 * succeeds. A reconnect, by MQTTAsync_reconnect or automatic reconnect, used to carry on
 * from wherever the previous connect stopped. Once that was the last entry, only the last
 * entry was ever tried again, so a client could not get back to a server earlier in the list.
 * A reconnect now works through the list from the first entry, as a connect does.
 *
 * The test runs two minimal MQTT servers of its own, in threads, so no broker is needed.
 * Each one counts the CONNECT packets it receives, and either accepts them or refuses them
 * with the CONNACK return code "server unavailable", as the test sets. The test can also
 * close a server's current connection, to make the client lose it.
 *
 * Test 9 checks that the automatic reconnect interval still doubles when each connect fails
 * at once, because the host name doesn't resolve (#1781).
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
 * A minimal MQTT server: it accepts connections one after the other, answers CONNECT
 * with a CONNACK which accepts or refuses it, and answers PINGREQ.
 */
struct server
{
	char* name;
	sock_t listen_fd;
	volatile sock_t fd;        /* the current connection, or BAD_SOCKET */
	int port;
	char uri[64];
	thread_t thread;
	volatile int available;    /* accept CONNECTs, or refuse them */
	volatile int attempts;     /* CONNECT packets received */
	volatile int connected;    /* the current connection has been accepted */
} servers[2] = {{"first"}, {"second"}};

/* read one packet, returning its first byte in type and its contents in buf */
static int read_packet(sock_t fd, unsigned char* type, unsigned char* buf, int buflen, int* len)
{
	unsigned char b;
	int multiplier = 1, got = 0;

	*len = 0;
	if (recv(fd, (char*)type, 1, 0) != 1)
		return -1;
	do
	{
		if (recv(fd, (char*)&b, 1, 0) != 1)
			return -1;
		*len += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	if (*len > buflen)
		return -1;
	while (got < *len)
	{
		int n = (int)recv(fd, (char*)buf + got, *len - got, 0);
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
		int len = 0;

		s->fd = fd;
		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT */
			{
				/* return code 0 accepts the connection, 3 is "server unavailable" */
				unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};

				s->attempts++;
				MyLog(LOGA_DEBUG, "%s server: CONNECT %d, %s", s->name, s->attempts,
						s->available ? "accepting" : "refusing");
				if (!s->available)
					connack[3] = 0x03;
				send(fd, (char*)connack, sizeof(connack), 0);
				if (!s->available)
					break;
				s->connected = 1;
			}
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, (char*)pingresp, sizeof(pingresp), 0);
			}
			else if ((type >> 4) == 14) /* DISCONNECT */
				break;
		}
		s->connected = 0;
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
	s->available = 1;
	s->attempts = 0;
	s->connected = 0;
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
	s->port = ntohs(addr.sin_port);
	snprintf(s->uri, sizeof(s->uri), "tcp://127.0.0.1:%d", s->port);
#if defined(_WIN32)
	return ((s->thread = CreateThread(NULL, 0, server_thread, s, 0, NULL)) == NULL) ? -1 : 0;
#else
	return pthread_create(&s->thread, NULL, server_thread, s);
#endif
}

static void stop_server(struct server* s)
{
	if (s->listen_fd != BAD_SOCKET)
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
		s->listen_fd = BAD_SOCKET;
	}
}

/* close the server's end of its current connection, so that the client loses it */
static void drop_connection(struct server* s)
{
	sock_t fd = s->fd;

	if (fd != BAD_SOCKET)
		shutdown(fd, SHUT_RDWR);
}


struct
{
	volatile int connected;      /* the MQTTAsync_setConnected callback */
	volatile int connection_lost;
	volatile int connect_success;
	volatile int connect_failure;
} results;

void connected(void* context, char* cause)
{
	MyLog(LOGA_DEBUG, "In connected callback: %s", cause ? cause : "");
	results.connected++;
}

void connectionLost(void* context, char* cause)
{
	MyLog(LOGA_DEBUG, "In connectionLost callback");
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
	MyLog(LOGA_DEBUG, "In connect onSuccess callback, %s", response->alt.connect.serverURI);
	results.connect_success++;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_DEBUG, "In connect onFailure callback, code %d", response ? response->code : 0);
	results.connect_failure++;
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

/* wait up to timeout milliseconds for the client to be disconnected */
static int wait_for_disconnected(MQTTAsync c, long timeout)
{
	long waited = 0;

	while (MQTTAsync_isConnected(c) && waited < timeout)
	{
		MySleep(50L);
		waited += 50L;
	}
	return !MQTTAsync_isConnected(c);
}


enum how_to_reconnect { MANUAL_RECONNECT, AUTOMATIC_RECONNECT };

/*
 * Get the client connected to the second (last) server in the list, by one of two routes:
 * - after_loss: connected to the first server, which then refuses connections and drops
 *   the connection, so the client fails over to the second.
 * - otherwise: the first server is refusing connections from the start, so the initial
 *   connect works through the list to the second.
 * Then make the second server refuse connections and drop the connection, with the first
 * server available again, and check that the reconnect gets the client back to the first.
 */
static int reconnect_test(char* testname, enum how_to_reconnect how, int after_loss)
{
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	char* uris[2];
	int rc;
	int first_attempts;

	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	memset(&results, '\0', sizeof(results));

	rc = start_server(&servers[0]);
	assert("first server started", rc == 0, "rc was %d\n", rc);
	rc = start_server(&servers[1]);
	assert("second server started", rc == 0, "rc was %d\n", rc);
	if (failures)
		goto exit;
	uris[0] = servers[0].uri;
	uris[1] = servers[1].uri;

	rc = MQTTAsync_create(&c, uris[0], "issue1661", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);
	MQTTAsync_setConnected(c, NULL, connected);

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.serverURIs = uris;
	opts.serverURIcount = 2;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	if (how == AUTOMATIC_RECONNECT)
	{
		opts.automaticReconnect = 1;
		opts.minRetryInterval = 1;
		opts.maxRetryInterval = 2;
	}

	if (!after_loss)
		servers[0].available = 0;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	wait_for(&results.connect_success, 1, 5000L);
	assert("connect onSuccess called", results.connect_success == 1, "onSuccess called %d times\n", results.connect_success);

	if (after_loss)
	{
		assert("connected to the first server", servers[0].connected, "first server connected %d\n", servers[0].connected);

		/* lose the connection to the first server, which now refuses connections */
		servers[0].available = 0;
		drop_connection(&servers[0]);
		wait_for(&results.connected, 2, 5000L);
	}
	assert("connected to the second server", servers[1].connected,
			"second server connected %d, CONNECTs to the first %d, to the second %d\n",
			servers[1].connected, servers[0].attempts, servers[1].attempts);
	if (!servers[1].connected)
		goto exit;

	/* now lose the connection to the second server, which refuses connections from here
	   on, while the first server is available again */
	servers[0].available = 1;
	servers[1].available = 0;
	first_attempts = servers[0].attempts;
	rc = results.connected;
	drop_connection(&servers[1]);
	wait_for_disconnected(c, 5000L);

	if (how == MANUAL_RECONNECT)
	{
		/* let the client finish whatever it does by itself after losing the connection */
		MySleep(1000L);
		rc = results.connected;
		MyLog(LOGA_DEBUG, "Calling MQTTAsync_reconnect");
		assert("good rc from reconnect", MQTTAsync_reconnect(c) == MQTTASYNC_SUCCESS, "reconnect failed\n", 0);
	}

	/* automatic reconnect retries after 1 second, then every 2 seconds at most */
	wait_for(&results.connected, rc + 1, 8000L);
	assert("reconnected", results.connected == rc + 1, "connected called %d times, expected %d\n", results.connected, rc + 1);
	assert("the reconnect tried the first server", servers[0].attempts > first_attempts,
			"CONNECTs to the first server %d before the reconnect, %d after\n", first_attempts, servers[0].attempts);
	assert("reconnected to the first server", servers[0].connected,
			"first server connected %d, CONNECTs to the first %d, to the second %d\n",
			servers[0].connected, servers[0].attempts, servers[1].attempts);

exit:
	if (c)
	{
		MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;

		dopts.timeout = 1000;
		MQTTAsync_disconnect(c, &dopts);
		MySleep(200L);
		MQTTAsync_destroy(&c);
	}
	stop_server(&servers[0]);
	stop_server(&servers[1]);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


/*
 * The first connect fails: the first server refuses it, and the second one too, or, with
 * dead_second, the second URI's host name doesn't resolve. That makes the connect to it fail
 * as soon as it starts, which is a different route through the client from a connect which is
 * refused by the server. Then the first server becomes available, and a reconnect, by
 * MQTTAsync_reconnect or automatic reconnect, should get the client connected to it.
 */
static int reconnect_after_failed_connect(char* testname, enum how_to_reconnect how, int dead_second)
{
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	char* uris[2];
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	memset(&results, '\0', sizeof(results));

	rc = start_server(&servers[0]);
	assert("first server started", rc == 0, "rc was %d\n", rc);
	rc = start_server(&servers[1]);
	assert("second server started", rc == 0, "rc was %d\n", rc);
	if (failures)
		goto exit;
	uris[0] = servers[0].uri;
	uris[1] = servers[1].uri;
	servers[0].available = 0;
	servers[1].available = 0;
	if (dead_second)
		uris[1] = "tcp://nosuchhost.invalid:1883"; /* the .invalid domain never resolves, RFC 6761 */

	rc = MQTTAsync_create(&c, uris[0], "issue1661", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);
	MQTTAsync_setConnected(c, NULL, connected);

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.serverURIs = uris;
	opts.serverURIcount = 2;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	if (how == AUTOMATIC_RECONNECT)
	{
		opts.automaticReconnect = 1;
		opts.minRetryInterval = 1;
		opts.maxRetryInterval = 2;
	}

	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	wait_for(&results.connect_failure, 1, 5000L);
	assert("connect onFailure called", results.connect_failure == 1, "onFailure called %d times\n", results.connect_failure);
	assert("the first server tried", servers[0].attempts == 1,
			"CONNECTs to the first server %d\n", servers[0].attempts);
	if (!dead_second)
		assert("the second server tried", servers[1].attempts == 1,
				"CONNECTs to the second server %d\n", servers[1].attempts);

	servers[0].available = 1;
	if (how == MANUAL_RECONNECT)
	{
		MyLog(LOGA_DEBUG, "Calling MQTTAsync_reconnect");
		assert("good rc from reconnect", MQTTAsync_reconnect(c) == MQTTASYNC_SUCCESS, "reconnect failed\n", 0);
	}
	/* automatic reconnect retries after 1 second, then every 2 seconds at most */
	wait_for(&results.connected, 1, 8000L);
	assert("reconnected", results.connected == 1, "connected called %d times\n", results.connected);
	assert("reconnected to the first server", servers[0].connected,
			"first server connected %d, CONNECTs to the first %d, to the second %d\n",
			servers[0].connected, servers[0].attempts, servers[1].attempts);

exit:
	if (c)
	{
		MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;

		dopts.timeout = 1000;
		MQTTAsync_disconnect(c, &dopts);
		MySleep(200L);
		MQTTAsync_destroy(&c);
	}
	stop_server(&servers[0]);
	stop_server(&servers[1]);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


/* the times, in milliseconds, of the automatic reconnect attempts, from the library's trace */
#define MAX_ATTEMPTS 10
struct
{
	volatile int count;
	long times[MAX_ATTEMPTS];
} attempts;

static long now_ms(void)
{
#if defined(_WIN32)
	return (long)GetTickCount();
#else
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long)(ts.tv_sec * 1000L + ts.tv_nsec / 1000000L);
#endif
}

void backoffTrace(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Automatically attempting to reconnect") && attempts.count < MAX_ATTEMPTS)
	{
		attempts.times[attempts.count] = now_ms();
		attempts.count++;
	}
}

/*
 * Connect, with automatic reconnect, to a host name that never resolves, so that each connect
 * fails at once. The retry interval must double after each failure: from 2 seconds, the gaps
 * between the attempts are at least about 3.3, then 6.6 seconds, as the jitter takes up to a
 * sixth off. Reconnects are checked only every 3 seconds, so without the doubling the gaps
 * stay at about 3 seconds.
 */
static int reconnect_backoff(char* testname)
{
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	/* the .invalid domain never resolves (RFC 6761); the final dot stops a DNS search domain being added */
	char* uri = "tcp://nosuchhost.invalid.:1883";
	int rc, i;

	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	memset(&results, '\0', sizeof(results));
	memset(&attempts, '\0', sizeof(attempts));

	rc = MQTTAsync_create(&c, uri, "issue1661 backoff", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("client created", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;

	MQTTAsync_setTraceCallback(backoffTrace);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_MINIMUM);

	opts.cleansession = 1;
	opts.automaticReconnect = 1;
	opts.minRetryInterval = 2;
	opts.maxRetryInterval = 64;
	opts.onFailure = onConnectFailure;
	rc = MQTTAsync_connect(c, &opts);
	assert("connect accepted", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;

	wait_for(&attempts.count, 3, 40000L);
	assert("three reconnect attempts", attempts.count >= 3, "there were %d\n", attempts.count);
	for (i = 1; i < attempts.count; ++i)
		MyLog(LOGA_INFO, "Gap before reconnect attempt %d: %ld ms", i + 1, attempts.times[i] - attempts.times[i - 1]);
	if (attempts.count >= 3)
		assert("the reconnect interval doubles", attempts.times[2] - attempts.times[1] >= 5000L,
				"the gap before the third attempt was %ld ms\n", attempts.times[2] - attempts.times[1]);

	MQTTAsync_disconnect(c, NULL);

destroy:
	MQTTAsync_setTraceCallback(NULL);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);
	MQTTAsync_destroy(&c);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d failures.", (failures == 0) ? "passed" : "failed", testname, failures);
	return failures;
}


int run_test(int test_no)
{
	switch (test_no)
	{
	case 1:
		return reconnect_test("test1661-1 - MQTTAsync_reconnect after failing over to the last server",
				MANUAL_RECONNECT, 1);
	case 2:
		return reconnect_test("test1661-2 - automatic reconnect after failing over to the last server",
				AUTOMATIC_RECONNECT, 1);
	case 3:
		return reconnect_test("test1661-3 - MQTTAsync_reconnect after connecting to the last server",
				MANUAL_RECONNECT, 0);
	case 4:
		return reconnect_test("test1661-4 - automatic reconnect after connecting to the last server",
				AUTOMATIC_RECONNECT, 0);
	case 5:
		return reconnect_after_failed_connect("test1661-5 - MQTTAsync_reconnect after a failed connect",
				MANUAL_RECONNECT, 0);
	case 6:
		return reconnect_after_failed_connect("test1661-6 - automatic reconnect after a failed connect",
				AUTOMATIC_RECONNECT, 0);
	case 7:
		return reconnect_after_failed_connect("test1661-7 - MQTTAsync_reconnect after a failed connect, last host name unresolvable",
				MANUAL_RECONNECT, 1);
	case 8:
		return reconnect_after_failed_connect("test1661-8 - automatic reconnect after a failed connect, last host name unresolvable",
				AUTOMATIC_RECONNECT, 1);
	case 9:
		return reconnect_backoff("test1661-9 - automatic reconnect interval doubles when each connect fails at once");
	}
	return 0;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 9; /* the number of test cases */
	int i;
#if defined(_WIN32)
	WSADATA wsaData;

	WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

	getopts(argc, argv);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);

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
#if defined(_WIN32)
	WSACleanup();
#endif
	return rc;
}
