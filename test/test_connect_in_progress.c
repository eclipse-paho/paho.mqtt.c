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
 * Test that MQTTAsync_connect() is ignored while another connect is in progress.
 *
 * The send and receive threads use the client's connect data until a connect succeeds or
 * fails, and a connect frees the SSL and proxy options of the one before it. So a connect made
 * while another is waiting to start, or is under way, now returns MQTTASYNC_COMMAND_IGNORED
 * and changes nothing. A connect from the onFailure callback of the one before it, which
 * applications use to retry, is still accepted.
 *
 * The test runs its own minimal MQTT server in a thread, which holds back the CONNACK until
 * the test releases it, or refuses the first CONNECT, and records the keep alive interval of
 * each CONNECT, which tells which connect's options were used. No broker is needed.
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

/*
 * A minimal MQTT server, enough for this test: it accepts connections one after the other and
 * answers CONNECT, after the test sets release if hold is set, and with "not authorized" for
 * the first refuse CONNECTs. It records the number of CONNECTs and the keep alive interval of
 * the last one.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int hold;       /* don't send a CONNACK until release is set */
	volatile int release;
	volatile int refuse;     /* the number of CONNECTs to refuse */
	volatile int connects;   /* CONNECT packets received */
	volatile int keepalive;  /* the keep alive interval of the last CONNECT */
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

		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT: "MQTT", the protocol level, the flags, then the keep alive */
			{
				unsigned char connack[] = {0x20, 0x02, 0x00, 0x00, 0x00};
				int version = buf[6];

				server.keepalive = buf[8] * 256 + buf[9];
				server.connects++;
				while (server.hold && !server.release)
					usleep(10000);
				if (server.refuse > 0)
				{
					server.refuse--;
					connack[3] = (version == 5) ? 0x87 : 0x05; /* not authorized */
				}
				if (version == 5)
					connack[1] = 0x03; /* with an empty property length */
				send(fd, connack, connack[1] + 2, 0);
			}
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, pingresp, sizeof(pingresp), 0);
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


/* the connects are told apart by their context, and by their keep alive interval */
#define FIRST_KEEPALIVE 20
#define SECOND_KEEPALIVE 30

MQTTAsync client = NULL;
MQTTAsync_connectOptions second_opts;
volatile int successes[2];    /* onSuccess calls for the first and second connect */
volatile int failure_calls[2];  /* onFailure calls for the first and second connect */
volatile int retry_rc = 0;    /* the return code of the connect made in onFailure */
volatile int retry_in_failure = 0;

int which(void* context)
{
	return (context == (void*)&second_opts) ? 1 : 0;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	successes[which(context)]++;
}

void onConnect5(void* context, MQTTAsync_successData5* response)
{
	successes[which(context)]++;
}

void retry(void* context)
{
	failure_calls[which(context)]++;
	if (retry_in_failure && which(context) == 0)
		retry_rc = MQTTAsync_connect(client, &second_opts);
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	retry(context);
}

void onConnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	retry(context);
}


#define SECOND_WHILE_WAITING 0  /* the second connect is made while the first waits for its CONNACK */
#define SECOND_AT_ONCE 1        /* the second connect is made straight after the first */
#define SECOND_IN_ONFAILURE 2   /* the first is refused, and its onFailure makes the second */

struct test_case
{
	char* description;
	int mqtt_version;
	int when;
} test_cases[] =
{
	{NULL},
	{"MQTT 3.1.1 connect ignored while one waits for its CONNACK", MQTTVERSION_3_1_1, SECOND_WHILE_WAITING},
	{"MQTT 5 connect ignored while one waits for its CONNACK", MQTTVERSION_5, SECOND_WHILE_WAITING},
	{"MQTT 3.1.1 connect ignored straight after another", MQTTVERSION_3_1_1, SECOND_AT_ONCE},
	{"MQTT 3.1.1 connect from onFailure accepted", MQTTVERSION_3_1_1, SECOND_IN_ONFAILURE},
	{"MQTT 5 connect from onFailure accepted", MQTTVERSION_5, SECOND_IN_ONFAILURE},
};

void set_options(MQTTAsync_connectOptions* opts, int mqtt_version, int keepalive)
{
	MQTTAsync_connectOptions initializer = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions initializer5 = MQTTAsync_connectOptions_initializer5;

	*opts = (mqtt_version == MQTTVERSION_5) ? initializer5 : initializer;
	opts->keepAliveInterval = keepalive;
	opts->context = opts;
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

#endif /* !_WINDOWS */


int run_test(int test_no)
{
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping connect in progress test %d on Windows", test_no);
	return 0;
#else
	struct test_case* t = &test_cases[test_no];
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_connectOptions first_opts;
	char testname[160];
	char uri[64];
	int rc, count;

	snprintf(testname, sizeof(testname), "test_connect_in_progress-%d - %s", test_no, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	successes[0] = successes[1] = failure_calls[0] = failure_calls[1] = 0;
	retry_rc = 0;
	retry_in_failure = (t->when == SECOND_IN_ONFAILURE);

	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;
	server.connects = server.keepalive = server.release = 0;
	server.hold = (t->when != SECOND_IN_ONFAILURE);
	server.refuse = (t->when == SECOND_IN_ONFAILURE) ? 1 : 0;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = t->mqtt_version;
	rc = MQTTAsync_createWithOptions(&client, uri, "connect_in_progress", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;

	set_options(&first_opts, t->mqtt_version, FIRST_KEEPALIVE);
	set_options(&second_opts, t->mqtt_version, SECOND_KEEPALIVE);

	rc = MQTTAsync_connect(client, &first_opts);
	assert("good rc from the first connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);

	if (t->when == SECOND_WHILE_WAITING || t->when == SECOND_AT_ONCE)
	{
		if (t->when == SECOND_WHILE_WAITING)
		{
			count = 0;
			while (server.connects == 0 && ++count < 100)
				MySleep(100);
			assert("first CONNECT received", server.connects == 1, "%d CONNECTs\n", server.connects);
		}
		rc = MQTTAsync_connect(client, &second_opts);
		assert("second connect ignored", rc == MQTTASYNC_COMMAND_IGNORED, "rc was %d\n", rc);
		server.release = 1;

		count = 0;
		while (successes[0] + failure_calls[0] == 0 && ++count < 100)
			MySleep(100);
		MySleep(500); /* time for anything else to arrive */
		assert("first connect succeeded", successes[0] == 1 && failure_calls[0] == 0,
				"%d successes, %d failures\n", successes[0], failure_calls[0]);
		assert("second connect's callbacks not called", successes[1] == 0 && failure_calls[1] == 0,
				"%d successes, %d failures\n", successes[1], failure_calls[1]);
		assert("one CONNECT sent", server.connects == 1, "%d CONNECTs\n", server.connects);
		assert("first connect's options used", server.keepalive == FIRST_KEEPALIVE,
				"keep alive was %d\n", server.keepalive);
	}
	else
	{
		count = 0;
		while (successes[1] + failure_calls[1] == 0 && ++count < 100)
			MySleep(100);
		assert("first connect failed", failure_calls[0] == 1 && successes[0] == 0,
				"%d successes, %d failures\n", successes[0], failure_calls[0]);
		assert("connect from onFailure accepted", retry_rc == MQTTASYNC_SUCCESS, "rc was %d\n", retry_rc);
		assert("second connect succeeded", successes[1] == 1 && failure_calls[1] == 0,
				"%d successes, %d failures\n", successes[1], failure_calls[1]);
		assert("two CONNECTs sent", server.connects == 2, "%d CONNECTs\n", server.connects);
		assert("second connect's options used", server.keepalive == SECOND_KEEPALIVE,
				"keep alive was %d\n", server.keepalive);
	}

	server.release = 1;
	MQTTAsync_destroy(&client);
stop:
	server.release = 1;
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
	int count = 5; /* the number of test cases */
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
