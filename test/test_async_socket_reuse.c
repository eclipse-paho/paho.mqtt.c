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
 * Test for a connect of MQTTAsync made straight after a connect which failed.
 *
 * When a connect failed while the receive thread handled its socket, as when the
 * connection was closed before the CONNACK, the socket was closed and the failure
 * reported, but MQTTAsync_cycle still returned the socket with an error. The receive
 * thread then handled the error again, for the client which had that socket. A
 * connect made in the meantime, as by the application once its onFailure callback
 * had been called, could already have been given the same socket number by the
 * system, so its connection was closed and its connect failed. Now the socket of a
 * failure which has been handled isn't returned.
 *
 * The test runs its own minimal MQTT server in a thread, which closes the first
 * connection when it receives the CONNECT, and answers the CONNECT of the next ones
 * with a CONNACK. The receive thread is held, in a trace callback, between
 * MQTTAsync_cycle returning the error and handling it, while the test connects
 * again, so that the second connect gets its socket first. No broker is needed.
 */

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>

#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>

#if !defined(MSG_NOSIGNAL)
#define MSG_NOSIGNAL 0 /* macOS: the library ignores SIGPIPE */
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: connect from the onFailure callback of a connect which failed (default all)\n");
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


/*
 * A minimal MQTT server: it accepts connections one after the other, closes the first
 * when it receives its CONNECT, answers the CONNECT of the next ones with a CONNACK,
 * and reads until the client disconnects.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int connects; /* the number of CONNECT packets received */
} server;

int read_packet(int fd, unsigned char* type)
{
	unsigned char b;
	int len = 0, multiplier = 1;
	char buf[256];

	if (recv(fd, type, 1, 0) != 1)
		return -1;
	do
	{
		if (recv(fd, &b, 1, 0) != 1)
			return -1;
		len += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	while (len > 0)
	{
		int n = (int)recv(fd, buf, (len > (int)sizeof(buf)) ? sizeof(buf) : (size_t)len, 0);
		if (n <= 0)
			return -1;
		len -= n;
	}
	return 0;
}

void* server_thread(void* arg)
{
	int fd;

	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char type;

		while (read_packet(fd, &type) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT */
			{
				static const unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};

				if (++server.connects == 1)
					break; /* close the first connection before the CONNACK */
				send(fd, connack, sizeof(connack), MSG_NOSIGNAL);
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

	server.connects = 0;
	server.listen_fd = -1;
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


static pthread_mutex_t results_mutex = PTHREAD_MUTEX_INITIALIZER;
static struct
{
	int first_failed;    /* onFailure of the first connect */
	int second_rc;       /* the return code of the second connect */
	int second_success;  /* onSuccess of the second connect */
	int second_failure;  /* onFailure of the second connect */
	int held;            /* the receive thread has been held */
} results;

static MQTTAsync client;

static int get(int* value)
{
	int v;

	pthread_mutex_lock(&results_mutex);
	v = *value;
	pthread_mutex_unlock(&results_mutex);
	return v;
}

static void set(int* value, int v)
{
	pthread_mutex_lock(&results_mutex);
	*value = v;
	pthread_mutex_unlock(&results_mutex);
}

/*
 * Hold the receive thread once, after MQTTAsync_cycle has returned the socket of the
 * first connect with an error, and before the error is handled, so that the second
 * connect, which the test makes meanwhile, gets its socket first. The trace callback is
 * called with the log mutex held, which the other threads would wait for at their next
 * trace entry: so the trace level is raised first, as trace entries below it don't
 * take the mutex.
 */
void traceCallback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "MQTTAsync_cycle returns") && strstr(message, "rc -1") &&
			get(&results.first_failed) && !get(&results.held))
	{
		MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);
		MyLog(LOGA_DEBUG, "Holding the receive thread after: %s", message);
		set(&results.held, 1);
		MySleep(500L);
	}
}

void onSecondConnect(void* context, MQTTAsync_successData* response)
{
	MyLog(LOGA_DEBUG, "In onSuccess callback of the second connect");
	set(&results.second_success, 1);
}

void onSecondConnectFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_INFO, "In onFailure callback of the second connect, rc %d, %s", response ? response->code : 0,
			(response && response->message) ? response->message : "");
	set(&results.second_failure, 1);
}

void onFirstConnect(void* context, MQTTAsync_successData* response)
{
	MyLog(LOGA_INFO, "Unexpected onSuccess callback of the first connect");
}

void onFirstConnectFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_DEBUG, "In onFailure callback of the first connect, rc %d", response ? response->code : 0);
	set(&results.first_failed, 1);
}


int test1(struct Options options)
{
	char* testname = "test_async_socket_reuse - connect from the onFailure callback of a connect which failed";
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions second_opts;
	char uri[64];
	int i, rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	memset(&results, '\0', sizeof(results));
	client = NULL;

	if (start_server() != 0)
	{
		assert("test server started", 0, "errno %d\n", errno);
		goto exit;
	}
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTAsync_create(&client, uri, "socket reuse", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;

	MQTTAsync_setTraceCallback(traceCallback);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_MINIMUM);

	/* MQTT 3.1.1 only, so that a failed connect isn't tried again with MQTT 3.1 */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.onSuccess = onFirstConnect;
	opts.onFailure = onFirstConnectFailure;
	second_opts = opts;
	second_opts.onSuccess = onSecondConnect;
	second_opts.onFailure = onSecondConnectFailure;

	rc = MQTTAsync_connect(client, &opts);
	assert("good rc from the first connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto destroy;

	/* connect again while the receive thread is held after the failure of the first connect */
	for (i = 0; i < 2000 && !get(&results.held); ++i)
		MySleep(5L);
	assert("receive thread held", get(&results.held) == 1, "held %d\n", get(&results.held));
	if (get(&results.first_failed))
	{
		rc = MQTTAsync_connect(client, &second_opts);
		set(&results.second_rc, rc);
	}
	for (i = 0; i < 100 && !get(&results.second_success) && !get(&results.second_failure); ++i)
		MySleep(100L);

	assert("first connect failed", get(&results.first_failed) == 1, "first_failed %d\n", get(&results.first_failed));
	assert("good rc from the second connect", get(&results.second_rc) == MQTTASYNC_SUCCESS,
			"rc was %d\n", get(&results.second_rc));
	assert("second connect succeeded", get(&results.second_success) == 1 && get(&results.second_failure) == 0,
			"onSuccess %d, onFailure %d\n", get(&results.second_success), get(&results.second_failure));
	assert("server received both CONNECTs", server.connects == 2, "connects %d\n", server.connects);

	if (MQTTAsync_isConnected(client))
	{
		MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;

		dopts.timeout = 1000;
		MQTTAsync_disconnect(client, &dopts);
		for (i = 0; i < 20 && MQTTAsync_isConnected(client); ++i)
			MySleep(100L);
	}

destroy:
	MQTTAsync_setTraceCallback(NULL);
	MQTTAsync_destroy(&client);
stop:
	stop_server();
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1};
	int i;

	getopts(argc, argv);

	if (options.test_no == 0)
	{
		for (i = 1; i < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])); ++i)
			rc += test_funcs[i](options);
	}
	else if (options.test_no > 0 && options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");
	return rc;
}
