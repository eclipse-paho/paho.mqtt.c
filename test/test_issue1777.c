/*******************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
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
 * SPDX-License-Identifier: EPL-2.0 OR BSD-3-Clause
 *******************************************************************************/

/**
 * @file
 * Test for issue #1777: calling MQTTAsync_connect() on an already-connected client.
 *
 * Previously, MQTTAsync_connect() returned MQTTASYNC_SUCCESS when the client was already
 * connected, overwrote the client's stored connect callbacks and options, and queued a
 * CONNECT command that MQTTAsync_processCommand() skipped without invoking any callback
 * while still overwriting client->connect. On the next connection loss, the second
 * connect's onFailure/onFailure5 callback fired spuriously and automatic reconnect used
 * the second connect's overwritten options.
 *
 * MQTTAsync_connect() must instead return MQTTASYNC_COMMAND_IGNORED without mutating
 * callbacks or client options, while still accepting a new connect after disconnect.
 *
 * The test runs its own minimal in-process MQTT server on 127.0.0.1:0; no external
 * broker is required.
 */

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS) && !defined(_WIN32)
#include <sys/time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#else
#include <windows.h>
#include <sys/timeb.h>
#define snprintf _snprintf
#endif

static void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  run test n (default all)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

static struct Options
{
	int verbose;
	int test_no;
} options =
{
	0,
	0,
};

static void getopts(int argc, char** argv)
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

static void MyLog(int LOGA_level, const char* format, ...)
{
	static char msg_buf[256];
	va_list args;
#if defined(_WIN32) || defined(_WINDOWS)
	struct timeb ts;
#else
	struct timeval ts;
#endif
	struct tm* timeinfo;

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
	snprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), ".%.3hu ", ts.millitm);
#else
	snprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), ".%.3lu ", (unsigned long)(ts.tv_usec / 1000L));
#endif

	va_start(args, format);
	vsnprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), format, args);
	va_end(args);

	printf("%s\n", msg_buf);
	fflush(stdout);
}

static void MySleep(long milliseconds)
{
#if defined(_WIN32) || defined(_WINDOWS)
	Sleep((DWORD)milliseconds);
#else
	usleep((useconds_t)(milliseconds * 1000));
#endif
}

#define assert(a, b, c, ...) myassert(__FILE__, __LINE__, a, b, c, __VA_ARGS__)

static int tests = 0;
static int failures = 0;

static void myassert(const char* filename, int lineno, const char* description, int value,
		const char* format, ...)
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
		fflush(stdout);
	}
	else
		MyLog(LOGA_DEBUG, "Assertion succeeded, file %s, line %d, description: %s",
				filename, lineno, description);
}


#if !defined(_WINDOWS) && !defined(_WIN32)

/*
 * Minimal in-process MQTT 3.1.1 / 5.0 server.
 * Accepts connections sequentially, answers CONNECT with CONNACK and PINGREQ with PINGRESP,
 * records the number of CONNECT packets and the keepalive of the last CONNECT, and drops the
 * active client connection on demand when drop_connection is set.
 */
struct mock_server
{
	int listen_fd;
	int port;
	pthread_t thread;
	pthread_mutex_t lock;
	int stop;
	int drop_connection;
	int connects;
	int keepalive;
};

static struct mock_server server;

static int server_get_connects(void)
{
	int val;
	pthread_mutex_lock(&server.lock);
	val = server.connects;
	pthread_mutex_unlock(&server.lock);
	return val;
}

static int server_get_keepalive(void)
{
	int val;
	pthread_mutex_lock(&server.lock);
	val = server.keepalive;
	pthread_mutex_unlock(&server.lock);
	return val;
}

static void server_request_drop(void)
{
	pthread_mutex_lock(&server.lock);
	server.drop_connection = 1;
	pthread_mutex_unlock(&server.lock);
}

static int read_packet(int fd, unsigned char* type, unsigned char* buf, int buflen, int* len)
{
	unsigned char b;
	int multiplier = 1;
	int got = 0;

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
		ssize_t n = recv(fd, buf + got, (size_t)(*len - got), 0);
		if (n <= 0)
			return -1;
		got += (int)n;
	}
	return 0;
}

static void* server_thread(void* arg)
{
	(void)arg;

	for (;;)
	{
		fd_set rfds;
		struct timeval tv;
		int sel, fd, stop;

		pthread_mutex_lock(&server.lock);
		stop = server.stop;
		pthread_mutex_unlock(&server.lock);
		if (stop)
			break;

		FD_ZERO(&rfds);
		FD_SET(server.listen_fd, &rfds);
		tv.tv_sec = 0;
		tv.tv_usec = 20000; /* 20ms */
		sel = select(server.listen_fd + 1, &rfds, NULL, NULL, &tv);
		if (sel <= 0)
			continue;

		fd = accept(server.listen_fd, NULL, NULL);
		if (fd < 0)
			continue;

		for (;;)
		{
			unsigned char type = 0;
			unsigned char buf[1024];
			int len = 0;
			int drop = 0;

			pthread_mutex_lock(&server.lock);
			stop = server.stop;
			if (server.drop_connection)
			{
				drop = 1;
				server.drop_connection = 0;
			}
			pthread_mutex_unlock(&server.lock);
			if (stop || drop)
				break;

			FD_ZERO(&rfds);
			FD_SET(fd, &rfds);
			tv.tv_sec = 0;
			tv.tv_usec = 20000; /* 20ms */
			sel = select(fd + 1, &rfds, NULL, NULL, &tv);
			if (sel == 0)
				continue;
			if (sel < 0)
				break;

			if (read_packet(fd, &type, buf, (int)sizeof(buf), &len) != 0)
				break;

			if ((type >> 4) == 1 && len >= 10) /* CONNECT */
			{
				unsigned char connack[5] = {0x20, 0x02, 0x00, 0x00, 0x00};
				int version = buf[6];
				int keepalive = buf[8] * 256 + buf[9];

				pthread_mutex_lock(&server.lock);
				server.keepalive = keepalive;
				server.connects++;
				pthread_mutex_unlock(&server.lock);

				if (version == 5)
					connack[1] = 0x03; /* empty properties length */
				if (send(fd, connack, (size_t)(connack[1] + 2), 0) < 0)
					break;
			}
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[2] = {0xD0, 0x00};
				if (send(fd, pingresp, sizeof(pingresp), 0) < 0)
					break;
			}
			else if ((type >> 4) == 14) /* DISCONNECT */
			{
				break;
			}
		}
		close(fd);
	}
	return NULL;
}

static int start_server(void)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	memset(&server, 0, sizeof(server));
	server.listen_fd = -1;
	if (pthread_mutex_init(&server.lock, NULL) != 0)
		return -1;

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
	{
		close(server.listen_fd);
		server.listen_fd = -1;
		return -1;
	}
	server.port = ntohs(addr.sin_port);
	return pthread_create(&server.thread, NULL, server_thread, NULL);
}

static void stop_server(void)
{
	if (server.listen_fd >= 0)
	{
		pthread_mutex_lock(&server.lock);
		server.stop = 1;
		pthread_mutex_unlock(&server.lock);
		pthread_join(server.thread, NULL);
		close(server.listen_fd);
		server.listen_fd = -1;
		pthread_mutex_destroy(&server.lock);
	}
}


#define FIRST_KEEPALIVE 30
#define SECOND_KEEPALIVE 20

static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static int successes[2];
static int failure_calls[2];
static int connected_calls;
static int connection_lost_calls;
static int disconnect_success;
static int disconnect_failure;
static int context_id[2] = {0, 1};

static void reset_state(void)
{
	pthread_mutex_lock(&state_lock);
	successes[0] = successes[1] = 0;
	failure_calls[0] = failure_calls[1] = 0;
	connected_calls = 0;
	connection_lost_calls = 0;
	disconnect_success = 0;
	disconnect_failure = 0;
	pthread_mutex_unlock(&state_lock);
}

static int which(void* context)
{
	return *(int*)context;
}

static void onConnect(void* context, MQTTAsync_successData* response)
{
	(void)response;
	pthread_mutex_lock(&state_lock);
	successes[which(context)]++;
	pthread_mutex_unlock(&state_lock);
}

static void onConnect5(void* context, MQTTAsync_successData5* response)
{
	(void)response;
	pthread_mutex_lock(&state_lock);
	successes[which(context)]++;
	pthread_mutex_unlock(&state_lock);
}

static void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	(void)response;
	pthread_mutex_lock(&state_lock);
	failure_calls[which(context)]++;
	pthread_mutex_unlock(&state_lock);
}

static void onConnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	(void)response;
	pthread_mutex_lock(&state_lock);
	failure_calls[which(context)]++;
	pthread_mutex_unlock(&state_lock);
}

static void onConnected(void* context, char* cause)
{
	(void)context;
	(void)cause;
	pthread_mutex_lock(&state_lock);
	connected_calls++;
	pthread_mutex_unlock(&state_lock);
}

static void onConnectionLost(void* context, char* cause)
{
	(void)context;
	(void)cause;
	pthread_mutex_lock(&state_lock);
	connection_lost_calls++;
	pthread_mutex_unlock(&state_lock);
}

static int onMessageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	(void)context;
	(void)topicLen;
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

static void onDisconnectSuccess(void* context, MQTTAsync_successData* response)
{
	(void)context;
	(void)response;
	pthread_mutex_lock(&state_lock);
	disconnect_success++;
	pthread_mutex_unlock(&state_lock);
}

static void onDisconnectSuccess5(void* context, MQTTAsync_successData5* response)
{
	(void)context;
	(void)response;
	pthread_mutex_lock(&state_lock);
	disconnect_success++;
	pthread_mutex_unlock(&state_lock);
}

static void onDisconnectFailure(void* context, MQTTAsync_failureData* response)
{
	(void)context;
	(void)response;
	pthread_mutex_lock(&state_lock);
	disconnect_failure++;
	pthread_mutex_unlock(&state_lock);
}

static void onDisconnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	(void)context;
	(void)response;
	pthread_mutex_lock(&state_lock);
	disconnect_failure++;
	pthread_mutex_unlock(&state_lock);
}

static void init_connect_options(MQTTAsync_connectOptions* opts, int mqtt_version, int keepalive,
		int auto_reconnect, int idx)
{
	MQTTAsync_connectOptions init3 = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions init5 = MQTTAsync_connectOptions_initializer5;

	*opts = (mqtt_version == MQTTVERSION_5) ? init5 : init3;
	opts->keepAliveInterval = keepalive;
	opts->automaticReconnect = auto_reconnect;
	opts->minRetryInterval = 1;
	opts->maxRetryInterval = 1;
	opts->context = &context_id[idx];
	if (mqtt_version == MQTTVERSION_5)
	{
		opts->onSuccess5 = onConnect5;
		opts->onFailure5 = onConnectFailure5;
	}
	else
	{
		opts->MQTTVersion = mqtt_version;
		opts->onSuccess = onConnect;
		opts->onFailure = onConnectFailure;
	}
}

static int get_counter(const int* ptr)
{
	int val;
	pthread_mutex_lock(&state_lock);
	val = *ptr;
	pthread_mutex_unlock(&state_lock);
	return val;
}

static int wait_for_at_least(const int* ptr, int target, int timeout_ms)
{
	int elapsed = 0;
	while (get_counter(ptr) < target && elapsed < timeout_ms)
	{
		MySleep(20);
		elapsed += 20;
	}
	return get_counter(ptr) >= target;
}

enum test_mode
{
	MODE_IGNORED_WHILE_CONNECTED = 1,
	MODE_ACCEPTED_AFTER_DISCONNECT = 2
};

struct test_case
{
	const char* description;
	int mqtt_version;
	enum test_mode mode;
};

static const struct test_case test_cases[] =
{
	{NULL, 0, MODE_IGNORED_WHILE_CONNECTED},
	{"MQTT 3.1.1 connect ignored while already connected", MQTTVERSION_3_1_1, MODE_IGNORED_WHILE_CONNECTED},
	{"MQTT 5 connect ignored while already connected", MQTTVERSION_5, MODE_IGNORED_WHILE_CONNECTED},
	{"MQTT 3.1.1 connect accepted after normal disconnect", MQTTVERSION_3_1_1, MODE_ACCEPTED_AFTER_DISCONNECT},
	{"MQTT 5 connect accepted after normal disconnect", MQTTVERSION_5, MODE_ACCEPTED_AFTER_DISCONNECT},
};

#endif /* !_WINDOWS && !_WIN32 */


static int run_test(int test_no)
{
#if defined(_WINDOWS) || defined(_WIN32)
	MyLog(LOGA_INFO, "Skipping issue 1777 test %d on Windows", test_no);
	return 0;
#else
	const struct test_case* t = &test_cases[test_no];
	MQTTAsync client = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_connectOptions first_opts;
	MQTTAsync_connectOptions second_opts;
	MQTTAsync_willOptions will_opts = MQTTAsync_willOptions_initializer;
	MQTTProperties props2 = MQTTProperties_initializer;
	MQTTProperty prop;
	char testname[160];
	char uri[64];
	int rc;

	snprintf(testname, sizeof(testname), "test_issue1777-%d - %s", test_no, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	reset_state();

	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = t->mqtt_version;
	rc = MQTTAsync_createWithOptions(&client, uri, "issue1777_client", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;

	rc = MQTTAsync_setCallbacks(client, NULL, onConnectionLost, onMessageArrived, NULL);
	assert("good rc from setCallbacks", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	rc = MQTTAsync_setConnected(client, NULL, onConnected);
	assert("good rc from setConnected", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

	if (t->mode == MODE_IGNORED_WHILE_CONNECTED)
	{
		init_connect_options(&first_opts, t->mqtt_version, FIRST_KEEPALIVE, 1, 0);
		first_opts.username = "user1";
		first_opts.password = "pass1";

		init_connect_options(&second_opts, t->mqtt_version, SECOND_KEEPALIVE, 1, 1);
		second_opts.username = "user2";
		second_opts.password = "pass2";
		will_opts.topicName = "will/topic";
		will_opts.message = "will payload";
		second_opts.will = &will_opts;
		if (t->mqtt_version == MQTTVERSION_5)
		{
			prop.identifier = MQTTPROPERTY_CODE_SESSION_EXPIRY_INTERVAL;
			prop.value.integer4 = 120;
			MQTTProperties_add(&props2, &prop);
			second_opts.connectProperties = &props2;
		}

		/* Connect #1 */
		rc = MQTTAsync_connect(client, &first_opts);
		assert("good rc from first connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		assert("first connect succeeded", wait_for_at_least(&successes[0], 1, 5000),
				"successes[0]=%d failure_calls[0]=%d\n", get_counter(&successes[0]), get_counter(&failure_calls[0]));
		assert("connected callback called once", wait_for_at_least(&connected_calls, 1, 5000),
				"connected_calls=%d\n", get_counter(&connected_calls));
		assert("client is connected", MQTTAsync_isConnected(client) == 1,
				"isConnected=%d\n", MQTTAsync_isConnected(client));
		assert("first CONNECT used keepalive 30", server_get_keepalive() == FIRST_KEEPALIVE,
				"keepalive was %d\n", server_get_keepalive());

		/* Connect #2 while already connected: must be ignored without mutating callbacks/options */
		rc = MQTTAsync_connect(client, &second_opts);
		assert("second connect while connected returns MQTTASYNC_COMMAND_IGNORED",
				rc == MQTTASYNC_COMMAND_IGNORED, "rc was %d\n", rc);

		/* Brief settle to verify no spurious callbacks or extra CONNECT packet */
		MySleep(300);
		assert("second connect callbacks not called while connected",
				get_counter(&successes[1]) == 0 && get_counter(&failure_calls[1]) == 0,
				"successes[1]=%d failure_calls[1]=%d\n",
				get_counter(&successes[1]), get_counter(&failure_calls[1]));
		assert("still only one CONNECT sent", server_get_connects() == 1,
				"connects was %d\n", server_get_connects());

		/* Drop connection from the server side to trigger connectionLost + automatic reconnect */
		server_request_drop();
		assert("connectionLost called after server drop",
				wait_for_at_least(&connection_lost_calls, 1, 5000),
				"connection_lost_calls=%d\n", get_counter(&connection_lost_calls));

		/* Wait for automatic reconnect (checkTimeouts polls every 3s + 1s minRetryInterval) */
		assert("automatic reconnect succeeded",
				wait_for_at_least(&connected_calls, 2, 10000),
				"connected_calls=%d connects=%d\n", get_counter(&connected_calls), server_get_connects());

		assert("second connect onFailure NOT called on connection loss",
				get_counter(&failure_calls[1]) == 0,
				"failure_calls[1] was %d\n", get_counter(&failure_calls[1]));
		assert("second connect onSuccess NOT called on reconnect",
				get_counter(&successes[1]) == 0,
				"successes[1] was %d\n", get_counter(&successes[1]));
		assert("first connect callbacks not called again",
				get_counter(&successes[0]) == 1 && get_counter(&failure_calls[0]) == 0,
				"successes[0]=%d failure_calls[0]=%d\n",
				get_counter(&successes[0]), get_counter(&failure_calls[0]));
		assert("two CONNECTs received total", server_get_connects() == 2,
				"connects was %d\n", server_get_connects());
		assert("automatic reconnect kept first connect keepalive (30, not 20)",
				server_get_keepalive() == FIRST_KEEPALIVE,
				"reconnect keepalive was %d\n", server_get_keepalive());
		assert("client is connected after reconnect", MQTTAsync_isConnected(client) == 1,
				"isConnected=%d\n", MQTTAsync_isConnected(client));
	}
	else
	{
		MQTTAsync_disconnectOptions disc_opts = MQTTAsync_disconnectOptions_initializer;
		MQTTAsync_disconnectOptions disc_opts5 = MQTTAsync_disconnectOptions_initializer5;

		init_connect_options(&first_opts, t->mqtt_version, FIRST_KEEPALIVE, 0, 0);
		init_connect_options(&second_opts, t->mqtt_version, SECOND_KEEPALIVE, 0, 1);

		/* Connect #1 */
		rc = MQTTAsync_connect(client, &first_opts);
		assert("good rc from first connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		assert("first connect succeeded", wait_for_at_least(&successes[0], 1, 5000),
				"successes[0]=%d failure_calls[0]=%d\n", get_counter(&successes[0]), get_counter(&failure_calls[0]));

		/* Ignored while connected */
		rc = MQTTAsync_connect(client, &second_opts);
		assert("connect while connected ignored", rc == MQTTASYNC_COMMAND_IGNORED, "rc was %d\n", rc);

		/* Normal disconnect */
		if (t->mqtt_version == MQTTVERSION_5)
		{
			disc_opts5.onSuccess5 = onDisconnectSuccess5;
			disc_opts5.onFailure5 = onDisconnectFailure5;
			rc = MQTTAsync_disconnect(client, &disc_opts5);
		}
		else
		{
			disc_opts.onSuccess = onDisconnectSuccess;
			disc_opts.onFailure = onDisconnectFailure;
			rc = MQTTAsync_disconnect(client, &disc_opts);
		}
		assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		assert("disconnect succeeded", wait_for_at_least(&disconnect_success, 1, 5000),
				"disconnect_success=%d disconnect_failure=%d\n",
				get_counter(&disconnect_success), get_counter(&disconnect_failure));
		assert("client is disconnected", MQTTAsync_isConnected(client) == 0,
				"isConnected=%d\n", MQTTAsync_isConnected(client));

		/* Connect #2 after disconnect must succeed with second connect's options */
		rc = MQTTAsync_connect(client, &second_opts);
		assert("connect after disconnect accepted", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		assert("second connect succeeded", wait_for_at_least(&successes[1], 1, 5000),
				"successes[1]=%d failure_calls[1]=%d\n", get_counter(&successes[1]), get_counter(&failure_calls[1]));
		assert("second connect had no failures", get_counter(&failure_calls[1]) == 0,
				"failure_calls[1] was %d\n", get_counter(&failure_calls[1]));
		assert("two CONNECTs received total", server_get_connects() == 2,
				"connects was %d\n", server_get_connects());
		assert("second CONNECT used keepalive 20", server_get_keepalive() == SECOND_KEEPALIVE,
				"keepalive was %d\n", server_get_keepalive());
	}

	MQTTProperties_free(&props2);
	MQTTAsync_destroy(&client);
stop:
	stop_server();
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
#endif
}

int main(int argc, char** argv)
{
	int rc = 0;
	int count = 4;
	int i;

#if !defined(_WINDOWS) && !defined(_WIN32)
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
