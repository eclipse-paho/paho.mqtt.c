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
 * longer than the earliest pending disconnect deadline, measured against one reference
 * time and recomputed when the scan is over.
 *
 * The test runs its own minimal MQTT 3.1.1 server in threads, which acknowledges no
 * PUBLISH unless the test sends the PUBACK, so no broker is needed. The state shared
 * between the test thread, the server threads and the library's callbacks is protected
 * by a mutex.
 *
 * Test 1: timeout 3500 ms, no PUBACK: the disconnect completes at about 3500 ms,
 *         not about 6000 ms, and not before the timeout.
 * Test 2: timeout 10000 ms, PUBACK 500 ms after the disconnect call: the disconnect
 *         completes at about 500 ms, not about 3500 ms, and not before the PUBACK.
 * Test 3: two clients with staggered deadlines. Client B's timeout is 300 ms and its
 *         onSuccess callback takes 700 ms; the send thread's scan reaches client A,
 *         whose timeout is 1200 ms, before it completes B. A must still complete at
 *         its own deadline, not 700 ms late.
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
#include <signal.h>
#include <unistd.h>
#else
#include <windows.h>
#define snprintf _snprintf
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: disconnect timeout expires; 2: PUBACK arrives before the timeout;\n");
	printf("                 3: two clients with staggered disconnect deadlines (default all)\n");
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
#if !defined(_WINDOWS)
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER; /* protects msg_buf and localtime's result */
#endif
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

#if !defined(_WINDOWS)
	pthread_mutex_lock(&log_mutex);
#endif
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
#if !defined(_WINDOWS)
	pthread_mutex_unlock(&log_mutex);
#endif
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
#define MAX_LATE_MS 500     /* the disconnect must complete at most this much after its deadline or the PUBACK */
#define MAX_EARLY_MS 100    /* and must not complete earlier than this before its deadline or the PUBACK */
#define MAX_CONNS 2         /* the number of client connections the test server serves */
#define SLOW_CALLBACK_MS 700 /* time test 3's client B spends in its onSuccess callback */
#define CLIENT_A_TIMEOUT 1200 /* test 3: client A's disconnect timeout, in milliseconds */
#define CLIENT_B_TIMEOUT 300  /* test 3: client B's disconnect timeout, due at the scan that completes it */

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)(t.tv_sec * 1000L + t.tv_nsec / 1000000L);
}

/*
 * One mutex protects all the state shared between the test thread, the server threads and
 * the library's callbacks.  It is never held while sleeping or logging.
 */
static pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;

static void state_lock(void)
{
	pthread_mutex_lock(&state_mutex);
}

static void state_unlock(void)
{
	pthread_mutex_unlock(&state_mutex);
}

/*
 * A minimal MQTT 3.1.1 server, enough for this test: it accepts up to MAX_CONNS connections,
 * one after the other, and handles each in its own thread.  It answers CONNECT and PINGREQ,
 * notes the packet id of any PUBLISH, records when it receives DISCONNECT and when the client
 * closes the connection, and never acknowledges a PUBLISH itself.
 */
struct server_conn
{
	int fd;                 /* the connection's socket, -1 when there is none */
	int msgid;              /* packet id of the PUBLISH received, 0 until one arrives */
	long t_disconnect;      /* when DISCONNECT was received, -1 until then */
	long t_closed;          /* when the server saw the connection close, -1 until then */
};

struct server_state
{
	int listen_fd;
	int port;
	pthread_t accept_thread;
	struct server_conn conns[MAX_CONNS];
	pthread_t conn_threads[MAX_CONNS];
	int conn_thread_started[MAX_CONNS];
	int conn_count;         /* connections accepted so far; also the next slot */
};

static struct server_state server = {.listen_fd = -1};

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

void* conn_thread(void* arg)
{
	struct server_conn* conn = (struct server_conn*)arg;
	unsigned char type, buf[1024];
	int len = 0, fd;

	state_lock();
	fd = conn->fd;
	state_unlock();

	while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
	{
		if ((type >> 4) == 1) /* CONNECT */
		{
			unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};
			if (send(fd, connack, sizeof(connack), 0) != (int)sizeof(connack))
				break;
		}
		else if ((type >> 4) == 3) /* PUBLISH: topic name length, topic name, then packet id */
		{
			int topiclen = (len >= 2) ? (buf[0] << 8 | buf[1]) : 0;
			int msgid = 0;

			if (len >= 2 + topiclen + 2)
				msgid = buf[2 + topiclen] << 8 | buf[3 + topiclen];
			state_lock();
			conn->msgid = msgid;
			state_unlock();
		}
		else if ((type >> 4) == 12) /* PINGREQ */
		{
			unsigned char pingresp[] = {0xD0, 0x00};
			send(fd, pingresp, sizeof(pingresp), 0);
		}
		else if ((type >> 4) == 14) /* DISCONNECT */
		{
			state_lock();
			conn->t_disconnect = now_ms();
			state_unlock();
		}
	}
	state_lock();
	conn->t_closed = now_ms();
	conn->fd = -1;
	state_unlock();
	close(fd);
	return NULL;
}

void* accept_thread(void* arg)
{
	int fd;

	(void)arg;
	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		struct server_conn* conn = NULL;
		int slot;

		state_lock();
		slot = server.conn_count;
		if (slot < MAX_CONNS)
		{
			conn = &server.conns[slot];
			conn->fd = fd;
			conn->msgid = 0;
			conn->t_disconnect = -1;
			conn->t_closed = -1;
			server.conn_count++;
		}
		state_unlock();
		if (conn == NULL)
		{
			close(fd);
			continue;
		}
		if (pthread_create(&server.conn_threads[slot], NULL, conn_thread, conn) == 0)
		{
			state_lock();
			server.conn_thread_started[slot] = 1;
			state_unlock();
		}
		else
		{
			state_lock();
			conn->fd = -1;
			conn->t_closed = now_ms();
			state_unlock();
			close(fd);
		}
	}
	return NULL;
}

int start_server(void)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	state_lock();
	memset(server.conns, 0, sizeof(server.conns));
	memset(server.conn_thread_started, 0, sizeof(server.conn_thread_started));
	server.conn_count = 0;
	state_unlock();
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
	return pthread_create(&server.accept_thread, NULL, accept_thread, NULL);
}

void stop_server(void)
{
	int i, n;

	if (server.listen_fd >= 0)
	{
		shutdown(server.listen_fd, SHUT_RDWR);
		close(server.listen_fd);
		pthread_join(server.accept_thread, NULL);
		server.listen_fd = -1;
	}
	/* the accept thread has finished, so the connection slots are final: wake and join them */
	state_lock();
	n = server.conn_count;
	for (i = 0; i < n; ++i)
	{
		if (server.conns[i].fd >= 0)
			shutdown(server.conns[i].fd, SHUT_RDWR);
	}
	state_unlock();
	for (i = 0; i < n; ++i)
	{
		int started;
		state_lock();
		started = server.conn_thread_started[i];
		state_unlock();
		if (started)
			pthread_join(server.conn_threads[i], NULL);
	}
	state_lock();
	memset(server.conns, 0, sizeof(server.conns));
	memset(server.conn_thread_started, 0, sizeof(server.conn_thread_started));
	server.conn_count = 0;
	state_unlock();
}

static int server_msgid(int slot)
{
	int v;

	state_lock();
	v = server.conns[slot].msgid;
	state_unlock();
	return v;
}

static long server_t_disconnect(int slot)
{
	long v;

	state_lock();
	v = server.conns[slot].t_disconnect;
	state_unlock();
	return v;
}

static long server_t_closed(int slot)
{
	long v;

	state_lock();
	v = server.conns[slot].t_closed;
	state_unlock();
	return v;
}

/* Send a PUBACK for the PUBLISH received on a connection.  Returns 4 on success, -1 on error.
 * The socket is sent on and only closed under the state mutex, so the connection thread can't
 * close it between looking it up and sending. */
static int send_puback(int slot)
{
	unsigned char ack[] = {0x40, 0x02, 0, 0};
	int fd, msgid, sent = 0;

	state_lock();
	fd = server.conns[slot].fd;
	msgid = server.conns[slot].msgid;
	if (fd >= 0)
	{
		ack[2] = (unsigned char)(msgid >> 8);
		ack[3] = (unsigned char)msgid;
		while (sent < (int)sizeof(ack))
		{
			int n = (int)send(fd, ack + sent, sizeof(ack) - (size_t)sent, 0);
			if (n <= 0)
			{
				if (n < 0 && errno == EINTR)
					continue;
				sent = -1;
				break;
			}
			sent += n;
		}
	}
	else
		sent = -1;
	state_unlock();
	return sent;
}


/* per-client results, written by the library's callbacks and read by the test thread */
struct client_result
{
	int connected;            /* 1 when connect succeeded, -1 when it failed */
	int connection_lost;
	int disconnect_success;
	int disconnect_failure;
	int disconnect_failure_code;
	long t_success;           /* when the disconnect onSuccess callback started, -1 if none */
};

static struct client_result results[MAX_CONNS];

static void reset_results(void)
{
	int i;

	state_lock();
	for (i = 0; i < MAX_CONNS; ++i)
	{
		results[i].connected = 0;
		results[i].connection_lost = 0;
		results[i].disconnect_success = 0;
		results[i].disconnect_failure = 0;
		results[i].disconnect_failure_code = 0;
		results[i].t_success = -1;
	}
	state_unlock();
}

static int res_connected(int client)
{
	int v;

	state_lock();
	v = results[client].connected;
	state_unlock();
	return v;
}

static int res_connection_lost(int client)
{
	int v;

	state_lock();
	v = results[client].connection_lost;
	state_unlock();
	return v;
}

static int res_disconnect_success(int client)
{
	int v;

	state_lock();
	v = results[client].disconnect_success;
	state_unlock();
	return v;
}

static int res_disconnect_failure(int client)
{
	int v;

	state_lock();
	v = results[client].disconnect_failure;
	state_unlock();
	return v;
}

static int res_disconnect_failure_code(int client)
{
	int v;

	state_lock();
	v = results[client].disconnect_failure_code;
	state_unlock();
	return v;
}

static long res_t_success(int client)
{
	long v;

	state_lock();
	v = results[client].t_success;
	state_unlock();
	return v;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	struct client_result* r = (struct client_result*)context;
	(void)response;
	state_lock();
	r->connected = 1;
	state_unlock();
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	struct client_result* r = (struct client_result*)context;

	MyLog(LOGA_INFO, "In connect onFailure callback, rc %d", response ? response->code : 0);
	state_lock();
	r->connected = -1;
	state_unlock();
}

void connectionLost(void* context, char* cause)
{
	struct client_result* r = (struct client_result*)context;
	(void)cause;
	MyLog(LOGA_INFO, "In connectionLost callback");
	state_lock();
	r->connection_lost++;
	state_unlock();
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	(void)context;
	(void)topicLen;
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

/* called with state_mutex held: record the time before making the completion visible */
static void record_disconnect_success(struct client_result* r)
{
	r->t_success = now_ms();
	r->disconnect_success++;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	struct client_result* r = (struct client_result*)context;
	(void)response;
	MyLog(LOGA_INFO, "In disconnect onSuccess callback");
	state_lock();
	record_disconnect_success(r);
	state_unlock();
}

/* test 3: the second client's onSuccess takes time, delaying the rest of the send thread's scan */
void onDisconnectSlow(void* context, MQTTAsync_successData* response)
{
	struct client_result* r = (struct client_result*)context;
	(void)response;
	state_lock();
	record_disconnect_success(r);
	state_unlock();
	MyLog(LOGA_INFO, "In disconnect onSuccess callback, sleeping %d ms", SLOW_CALLBACK_MS);
	MySleep(SLOW_CALLBACK_MS);
}

void onDisconnectFailure(void* context, MQTTAsync_failureData* response)
{
	struct client_result* r = (struct client_result*)context;

	MyLog(LOGA_INFO, "In disconnect onFailure callback, rc %d", response ? response->code : 0);
	state_lock();
	r->disconnect_failure++;
	r->disconnect_failure_code = response ? response->code : 0;
	state_unlock();
}

/* Check that an observed time is neither before earliest nor later than MAX_LATE_MS after
 * the expected time, t_call + expected_ms. */
static void check_timing(char* observation, long observed, long t_call, int expected_ms, long earliest)
{
	long late = observed - t_call - expected_ms;
	long early = earliest - observed;

	assert("not premature", early <= MAX_EARLY_MS,
			"%s was %ld ms before the expected time (tolerance %d ms)\n", observation, early, MAX_EARLY_MS);
	assert("in time", late <= MAX_LATE_MS,
			"%s was %ld ms late (limit %d ms)\n", observation, late, MAX_LATE_MS);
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

/*
 * Test 3: client A is created first, so the send thread's scan visits it before client B.
 * B's timeout expires during the scan and its onSuccess callback then takes SLOW_CALLBACK_MS,
 * during which A's deadline draws nearer.  A must still complete at its own deadline.
 */
int run_two_client_test(void)
{
	char* testname = "test1776-3 - two clients with staggered disconnect deadlines";
	MQTTAsync c[MAX_CONNS] = {NULL, NULL};
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_message pubmsg = MQTTAsync_message_initializer;
	char uri[64];
	long t_call[MAX_CONNS], earliest, deadline;
	int timeouts[MAX_CONNS] = {CLIENT_A_TIMEOUT, CLIENT_B_TIMEOUT};
	int i, rc, count;

	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	reset_results();

	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	pubmsg.payload = "inflight message";
	pubmsg.payloadlen = (int)strlen(pubmsg.payload);
	pubmsg.qos = 1;
	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 30;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;

	for (i = 0; i < MAX_CONNS; ++i)
	{
		char clientid[32];

		snprintf(clientid, sizeof(clientid), "issue1776-3-%c", 'a' + i);
		rc = MQTTAsync_create(&c[i], uri, clientid, MQTTCLIENT_PERSISTENCE_NONE, NULL);
		assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		if (rc != MQTTASYNC_SUCCESS)
			goto destroy;
		MQTTAsync_setCallbacks(c[i], &results[i], connectionLost, messageArrived, NULL);
		opts.context = &results[i];
		rc = MQTTAsync_connect(c[i], &opts);
		assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		if (rc != MQTTASYNC_SUCCESS)
			goto destroy;
		for (count = 0; count < 100 && res_connected(i) == 0; ++count)
			MySleep(100);
		assert("connected", res_connected(i) == 1, "client %d connected %d\n", i, res_connected(i));
		if (res_connected(i) != 1)
			goto destroy;

		rc = MQTTAsync_sendMessage(c[i], TOPIC, &pubmsg, NULL);
		assert("good rc from sendMessage", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		if (rc != MQTTASYNC_SUCCESS)
			goto destroy;
		for (count = 0; count < 100 && server_msgid(i) == 0; ++count)
			MySleep(100);
		assert("server received the PUBLISH", server_msgid(i) != 0, "client %d msgid %d\n", i, server_msgid(i));
		if (server_msgid(i) == 0)
			goto destroy;
	}

	dopts.timeout = timeouts[0];
	dopts.context = &results[0];
	dopts.onSuccess = onDisconnect;
	dopts.onFailure = onDisconnectFailure;
	t_call[0] = now_ms();
	rc = MQTTAsync_disconnect(c[0], &dopts);
	assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;

	dopts.timeout = timeouts[1];
	dopts.context = &results[1];
	dopts.onSuccess = onDisconnectSlow;
	t_call[1] = now_ms();
	rc = MQTTAsync_disconnect(c[1], &dopts);
	assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;

	/* wait for the disconnect callbacks and the connections to close */
	deadline = t_call[0] + timeouts[0] + 10000;
	while ((res_disconnect_success(0) == 0 || res_disconnect_success(1) == 0 ||
			server_t_closed(0) < 0 || server_t_closed(1) < 0) && now_ms() < deadline)
		MySleep(1);
	MySleep(200); /* allow any other callbacks to run */

	for (i = 0; i < MAX_CONNS; ++i)
	{
		earliest = t_call[i] + timeouts[i];
		MyLog(LOGA_INFO, "client %c: timeout %d ms, expected after %d ms", 'A' + i, timeouts[i], timeouts[i]);
		if (server_t_disconnect(i) >= 0)
			MyLog(LOGA_INFO, "  DISCONNECT         after %5ld ms", server_t_disconnect(i) - t_call[i]);
		else
			MyLog(LOGA_INFO, "  no DISCONNECT received");
		if (server_t_closed(i) >= 0)
			MyLog(LOGA_INFO, "  connection closed  after %5ld ms", server_t_closed(i) - t_call[i]);
		else
			MyLog(LOGA_INFO, "  connection not closed");
		if (res_t_success(i) >= 0)
			MyLog(LOGA_INFO, "  onSuccess          after %5ld ms", res_t_success(i) - t_call[i]);
		else
			MyLog(LOGA_INFO, "  no onSuccess");

		assert("disconnect onSuccess called", res_disconnect_success(i) == 1,
				"client %d onSuccess called %d times\n", i, res_disconnect_success(i));
		assert("disconnect onFailure not called", res_disconnect_failure(i) == 0,
				"client %d onFailure called %d times, code %d\n", i,
				res_disconnect_failure(i), res_disconnect_failure_code(i));
		assert("connectionLost not called", res_connection_lost(i) == 0,
				"client %d connectionLost called %d times\n", i, res_connection_lost(i));
		assert("DISCONNECT sent", server_t_disconnect(i) >= 0, "client %d t_disconnect %ld\n", i, server_t_disconnect(i));
		assert("connection closed", server_t_closed(i) >= 0, "client %d t_closed %ld\n", i, server_t_closed(i));

		if (res_t_success(i) >= 0)
			check_timing(i == 0 ? "client A onSuccess" : "client B onSuccess",
					res_t_success(i), t_call[i], timeouts[i], earliest);
		if (server_t_disconnect(i) >= 0)
			check_timing(i == 0 ? "client A DISCONNECT" : "client B DISCONNECT",
					server_t_disconnect(i), t_call[i], timeouts[i], earliest);
		if (server_t_closed(i) >= 0)
			check_timing(i == 0 ? "client A closed" : "client B closed",
					server_t_closed(i), t_call[i], timeouts[i], earliest);
	}

destroy:
	for (i = 0; i < MAX_CONNS; ++i)
	{
		if (c[i])
			MQTTAsync_destroy(&c[i]);
	}
	stop_server();
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			testname, (failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}

#endif /* !defined(_WINDOWS) */


int run_test(int test_no)
{
#if defined(_WINDOWS)
	(void)test_no;
	MyLog(LOGA_INFO, "Skipping test1776 %d on Windows", test_no);
	return 0;
#else
	struct test_case* t;
	char testname[160];
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_message pubmsg = MQTTAsync_message_initializer;
	char uri[64];
	long t_call, t_puback = -1, earliest, deadline;
	int rc, count;

	if (test_no == 3)
		return run_two_client_test();

	t = &test_cases[test_no];
	snprintf(testname, sizeof(testname), "test1776-%d - %s", test_no, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	reset_results();

	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTAsync_create(&c, uri, "issue1776", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, &results[0], connectionLost, messageArrived, NULL);

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 30;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	opts.context = &results[0];
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	for (count = 0; count < 100 && res_connected(0) == 0; ++count)
		MySleep(100);
	assert("connected", res_connected(0) == 1, "connected %d\n", res_connected(0));
	if (res_connected(0) != 1)
		goto destroy;

	pubmsg.payload = "inflight message";
	pubmsg.payloadlen = (int)strlen(pubmsg.payload);
	pubmsg.qos = 1;
	rc = MQTTAsync_sendMessage(c, TOPIC, &pubmsg, NULL);
	assert("good rc from sendMessage", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;
	for (count = 0; count < 100 && server_msgid(0) == 0; ++count)
		MySleep(100);
	assert("server received the PUBLISH", server_msgid(0) != 0, "msgid %d\n", server_msgid(0));
	if (server_msgid(0) == 0)
		goto destroy;

	dopts.timeout = t->timeout;
	dopts.onSuccess = onDisconnect;
	dopts.onFailure = onDisconnectFailure;
	dopts.context = &results[0];
	t_call = now_ms();
	rc = MQTTAsync_disconnect(c, &dopts);
	assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;

	if (t->puback_ms >= 0)
	{
		int puback_rc;

		MySleep(t->puback_ms); /* let the disconnect wait for the in-flight message */
		t_puback = now_ms();
		puback_rc = send_puback(0);
		assert("PUBACK sent", puback_rc == 4, "send returned %d\n", puback_rc);
	}

	/* wait for the disconnect callback and the connection to close */
	deadline = t_call + t->expected + 10000;
	while ((res_disconnect_success(0) == 0 || server_t_closed(0) < 0) && now_ms() < deadline)
		MySleep(1);
	MySleep(200); /* allow any other callbacks to run */

	MyLog(LOGA_INFO, "timeout %d ms, PUBACK %s: expected after %d ms", t->timeout,
			(t->puback_ms >= 0) ? "sent after the call" : "never sent", t->expected);
	if (server_t_disconnect(0) >= 0)
		MyLog(LOGA_INFO, "  DISCONNECT         after %5ld ms", server_t_disconnect(0) - t_call);
	else
		MyLog(LOGA_INFO, "  no DISCONNECT received");
	if (server_t_closed(0) >= 0)
		MyLog(LOGA_INFO, "  connection closed  after %5ld ms", server_t_closed(0) - t_call);
	else
		MyLog(LOGA_INFO, "  connection not closed");
	if (res_t_success(0) >= 0)
		MyLog(LOGA_INFO, "  onSuccess          after %5ld ms", res_t_success(0) - t_call);
	else
		MyLog(LOGA_INFO, "  no onSuccess");

	assert("disconnect onSuccess called", res_disconnect_success(0) == 1,
			"onSuccess called %d times\n", res_disconnect_success(0));
	assert("disconnect onFailure not called", res_disconnect_failure(0) == 0,
			"onFailure called %d times, code %d\n", res_disconnect_failure(0), res_disconnect_failure_code(0));
	assert("connectionLost not called", res_connection_lost(0) == 0,
			"connectionLost called %d times\n", res_connection_lost(0));
	assert("DISCONNECT sent", server_t_disconnect(0) >= 0,
			"t_disconnect %ld\n", server_t_disconnect(0));
	assert("connection closed", server_t_closed(0) >= 0,
			"t_closed %ld\n", server_t_closed(0));

	/* Completing a PUBACK case before the PUBACK is sent, or before the timeout in the
	 * other case, would skip the wait for the in-flight message. */
	earliest = (t_puback >= 0) ? t_puback : t_call + t->expected;
	if (res_t_success(0) >= 0)
		check_timing("onSuccess", res_t_success(0), t_call, t->expected, earliest);
	if (server_t_disconnect(0) >= 0)
		check_timing("DISCONNECT", server_t_disconnect(0), t_call, t->expected, earliest);
	if (server_t_closed(0) >= 0)
		check_timing("connection closed", server_t_closed(0), t_call, t->expected, earliest);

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
	int count = 3; /* the number of test cases */
	int i;

#if !defined(_WINDOWS)
	/* send_puback() must return an error, not kill the test, if a buggy client has already closed */
	signal(SIGPIPE, SIG_IGN);
#endif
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
