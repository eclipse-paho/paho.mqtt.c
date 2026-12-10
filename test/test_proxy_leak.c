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
 *    Ian Craggs - define snprintf for Visual Studio 2013
 *******************************************************************************/

/**
 * @file
 * Test the HTTP proxy settings over several connects of one client. Each
 * connect copied the httpProxy option without freeing the copy made by the
 * previous one, which leaked it, and a connect without a proxy still went
 * through the proxy of the previous connect. A server in a thread of this test
 * stands in for the proxy, and for the broker: it rejects a proxy CONNECT
 * request, and closes an MQTT connection, so the connects fail and no broker
 * is needed. The leak is found by LeakSanitizer, when the test is built with it.
 * Test 1: MQTTClient, two connects through a proxy with a user and password
 * Test 2: MQTTAsync, two connects through a proxy with a user and password
 * Test 3: MQTTClient, a connect through a proxy, then one without
 * The MQTTClient and MQTTAsync libraries can't be linked into one program, so
 * test 2 is built into a program of its own, with TEST_ASYNC defined.
 * The test uses POSIX sockets and threads, so it isn't built on Windows.
 */

#if defined(TEST_ASYNC)
#include "MQTTAsync.h"
#else
#include "MQTTClient.h"
#endif
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf /* Visual Studio 2013 and earlier have no snprintf */
#endif
#include <stdarg.h>
#include <time.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#if !defined(MSG_NOSIGNAL)
#define MSG_NOSIGNAL 0 /* macOS: SIGPIPE is ignored in main instead */
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  run test number n (default all)\n");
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
	static char msg_buf[1024];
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


/* The server, which rejects proxy CONNECT requests and closes MQTT connections */

#define MAX_CONNECTIONS 2
#define REQUEST_SIZE 4096

enum request_kind { NONE, PROXY, MQTT };

struct server
{
	int listen_fd;
	int port;
	int connections; /* the number of connections to accept */
	enum request_kind kinds[MAX_CONNECTIONS];
	char requests[MAX_CONNECTIONS][REQUEST_SIZE];
	const char* error; /* set if the server failed */
	pthread_t thread;
};

/* read an HTTP request, up to the empty line which ends its headers */
static int read_request(int fd, char* request, size_t size)
{
	size_t len = strlen(request);

	while (len < size - 1 && (len < 4 || memcmp(&request[len - 4], "\r\n\r\n", 4) != 0))
	{
		ssize_t rc = recv(fd, &request[len], 1, 0);

		if (rc <= 0)
			return -1;
		++len;
	}
	request[len] = '\0';
	return 0;
}

static void* server_thread(void* arg)
{
	static const char* rejected = "HTTP/1.1 403 Forbidden\r\n\r\n";
	struct server* s = arg;
	struct timeval timeout = {10, 0};
	int i;

	for (i = 0; i < s->connections; ++i)
	{
		struct pollfd pfd;
		int fd;

		pfd.fd = s->listen_fd;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 10000) != 1 || (fd = accept(s->listen_fd, NULL, NULL)) < 0)
		{
			s->error = "the client didn't connect";
			break;
		}
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

		/* an MQTT CONNECT packet starts with 0x10, a proxy CONNECT request with 'C' */
		if (recv(fd, s->requests[i], 1, 0) != 1)
			s->error = "failed to read the request";
		else if (s->requests[i][0] == 0x10)
			s->kinds[i] = MQTT;
		else if (read_request(fd, s->requests[i], sizeof(s->requests[i])) != 0)
			s->error = "failed to read the CONNECT request";
		else
		{
			s->kinds[i] = PROXY;
			/* rejecting the request makes the client's connect fail straight away */
			send(fd, rejected, strlen(rejected), MSG_NOSIGNAL);
		}
		close(fd);
		if (s->error)
			break;
	}
	return NULL;
}

static int start_server(struct server* s, int connections)
{
	struct sockaddr_in addr;
	socklen_t addr_len = sizeof(addr);
	int on = 1;

	memset(s, '\0', sizeof(*s));
	s->connections = connections;
	if ((s->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
		return -1;
	setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0; /* any free port */
	if (bind(s->listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
			listen(s->listen_fd, MAX_CONNECTIONS) != 0 ||
			getsockname(s->listen_fd, (struct sockaddr*)&addr, &addr_len) != 0)
	{
		close(s->listen_fd);
		return -1;
	}
	s->port = ntohs(addr.sin_port);
	if (pthread_create(&s->thread, NULL, server_thread, s) != 0)
	{
		close(s->listen_fd);
		return -1;
	}
	return 0;
}

static void stop_server(const struct server* s)
{
	pthread_join(s->thread, NULL);
	close(s->listen_fd);
}

/* check that the request of connection i was a proxy CONNECT request with the user and password */
static void check_proxy_request(const struct server* s, int i)
{
	/* base64 of "user:pass" */
	static const char* auth = "\r\nProxy-authorization: Basic dXNlcjpwYXNz\r\n";

	MyLog(LOGA_DEBUG, "Request %d:\n%s", i + 1, s->requests[i]);
	assert("proxy CONNECT request", s->kinds[i] == PROXY, "request %d kind was %d\n", i + 1, s->kinds[i]);
	assert("proxy authorization", strstr(s->requests[i], auth) != NULL, "request %d was\n%s\n", i + 1,
		s->requests[i]);
}


#if !defined(TEST_ASYNC)
int test1(struct Options options)
{
	char* testname = "test_proxy_leak-1 - MQTTClient, two connects through a proxy";
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient c = NULL;
	struct server server;
	char proxy_uri[100];
	int i, rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	rc = start_server(&server, 2);
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	rc = MQTTClient_create(&c, "tcp://broker.invalid", "proxy leak", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto stop;

	opts.connectTimeout = 2;
	/* only one attempt: with the default, the client tries MQTT 3.1 after 3.1.1 */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	snprintf(proxy_uri, sizeof(proxy_uri), "http://user:pass@127.0.0.1:%d", server.port);
	opts.httpProxy = proxy_uri;
	for (i = 0; i < 2; ++i)
	{
		/* the proxy rejects the CONNECT request, so the connect fails */
		rc = MQTTClient_connect(c, &opts);
		assert("connect fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	}
	MQTTClient_destroy(&c);

stop:
	stop_server(&server);
	assert("server succeeded", server.error == NULL, "server error: %s\n", server.error);
	if (server.error == NULL)
	{
		for (i = 0; i < 2; ++i)
			check_proxy_request(&server, i);
	}
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}
#endif


#if defined(TEST_ASYNC)
static pthread_mutex_t failure_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t failure_cond = PTHREAD_COND_INITIALIZER;
static int failure_count = 0;

void test2_onFailure(void* context, MQTTAsync_failureData* response)
{
	pthread_mutex_lock(&failure_mutex);
	++failure_count;
	pthread_cond_signal(&failure_cond);
	pthread_mutex_unlock(&failure_mutex);
}

void test2_onSuccess(void* context, MQTTAsync_successData* response)
{
	MyLog(LOGA_INFO, "Unexpected connect success");
	test2_onFailure(context, NULL);
}

/* wait for the onFailure callback of connect number count */
static int wait_for_failure(int count)
{
	struct timespec deadline;
	int rc = 0;

	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += 10;
	pthread_mutex_lock(&failure_mutex);
	while (failure_count < count && rc == 0)
		rc = pthread_cond_timedwait(&failure_cond, &failure_mutex, &deadline);
	rc = (failure_count >= count) ? 0 : -1;
	pthread_mutex_unlock(&failure_mutex);
	return rc;
}

int test2(struct Options options)
{
	char* testname = "test_proxy_leak-2 - MQTTAsync, two connects through a proxy";
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync c = NULL;
	struct server server;
	char proxy_uri[100];
	int i, rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	rc = start_server(&server, 2);
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	rc = MQTTAsync_create(&c, "tcp://broker.invalid", "proxy leak", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;

	opts.connectTimeout = 2;
	/* only one attempt: with the default, the client tries MQTT 3.1 after 3.1.1 */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.onSuccess = test2_onSuccess;
	opts.onFailure = test2_onFailure;
	snprintf(proxy_uri, sizeof(proxy_uri), "http://user:pass@127.0.0.1:%d", server.port);
	opts.httpProxy = proxy_uri;
	for (i = 0; i < 2; ++i)
	{
		rc = MQTTAsync_connect(c, &opts);
		assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		if (rc != MQTTASYNC_SUCCESS)
			break;
		/* the proxy rejects the CONNECT request, so the connect fails */
		rc = wait_for_failure(i + 1);
		assert("connect fails", rc == 0, "no onFailure callback for connect %d\n", i + 1);
		if (rc != 0)
			break;
	}
	MQTTAsync_destroy(&c);

stop:
	stop_server(&server);
	assert("server succeeded", server.error == NULL, "server error: %s\n", server.error);
	if (server.error == NULL)
	{
		for (i = 0; i < 2; ++i)
			check_proxy_request(&server, i);
	}
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}
#endif


#if !defined(TEST_ASYNC)
int test3(struct Options options)
{
	char* testname = "test_proxy_leak-3 - MQTTClient, a connect through a proxy, then one without";
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient c = NULL;
	struct server server;
	char uri[100];
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	rc = start_server(&server, 2);
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	/* the server is both the proxy and the broker */
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTClient_create(&c, uri, "proxy leak", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto stop;

	opts.connectTimeout = 2;
	/* only one attempt: with the default, the client tries MQTT 3.1 after 3.1.1 */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	snprintf(uri, sizeof(uri), "http://user:pass@127.0.0.1:%d", server.port);
	opts.httpProxy = uri;
	/* the proxy rejects the CONNECT request, so the connect fails */
	rc = MQTTClient_connect(c, &opts);
	assert("connect through the proxy fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	/* the server closes the MQTT connection, so the connect fails */
	opts.httpProxy = NULL;
	rc = MQTTClient_connect(c, &opts);
	assert("connect without the proxy fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	MQTTClient_destroy(&c);

stop:
	stop_server(&server);
	assert("server succeeded", server.error == NULL, "server error: %s\n", server.error);
	if (server.error == NULL)
	{
		check_proxy_request(&server, 0);
		assert("MQTT CONNECT without the proxy", server.kinds[1] == MQTT, "request 2 kind was %d\n",
			server.kinds[1]);
	}
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}
#endif


int main(int argc, char** argv)
{
	int rc = 0;
#if defined(TEST_ASYNC)
	int (*test_funcs[])(struct Options) = {NULL, NULL, test2};
#else
	int (*test_funcs[])(struct Options) = {NULL, test1, NULL, test3};
#endif
	int i;

	getopts(argc, argv);
	signal(SIGPIPE, SIG_IGN);
	/* the proxies are only set through the API */
	unsetenv("PAHO_C_CLIENT_USE_HTTP_PROXY");

	if (options.test_no == 0)
	{
		for (i = 1; i < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])); ++i)
		{
			if (test_funcs[i])
				rc += test_funcs[i](options);
		}
	}
	else if (options.test_no > 0 && options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])) &&
			test_funcs[options.test_no])
		rc = test_funcs[options.test_no](options);
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
