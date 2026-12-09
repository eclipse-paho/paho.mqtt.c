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
 * through the proxy of the previous connect. A proxy, http_proxy.c, stands in
 * for the proxy, and for the broker: it rejects a proxy CONNECT
 * request, and closes an MQTT connection, so the connects fail and no broker
 * is needed. The leak is found by LeakSanitizer, when the test is built with it.
 * Test 1: MQTTClient, two connects through a proxy with a user and password
 * Test 2: MQTTAsync, two connects through a proxy with a user and password
 * Test 3: MQTTClient, a connect through a proxy, then one without
 * The MQTTClient and MQTTAsync libraries can't be linked into one program, so
 * test 2 is built into a program of its own, with TEST_ASYNC defined.
 * The test uses POSIX functions and threads, so it isn't built on Windows.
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
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include "http_proxy.h"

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


/* The proxy, http_proxy.c, rejects proxy CONNECT requests and closes MQTT connections */

/* check that request i was a proxy CONNECT request with the user and password */
static void check_proxy_request(const struct http_proxy* proxy, int i)
{
	/* base64 of "user:pass" */
	static const char* auth = "\r\nProxy-authorization: Basic dXNlcjpwYXNz\r\n";
	const char* request = http_proxy_request(proxy, i);

	MyLog(LOGA_DEBUG, "Request %d:\n%s", i + 1, request ? request : "(none)");
	assert("proxy CONNECT request", request != NULL, "no request %d\n", i + 1);
	if (request)
		assert("proxy authorization", strstr(request, auth) != NULL, "request %d was\n%s\n", i + 1, request);
}


#if !defined(TEST_ASYNC)
int test1(struct Options options)
{
	char* testname = "test_proxy_leak-1 - MQTTClient, two connects through a proxy";
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient c = NULL;
	struct http_proxy* proxy;
	char proxy_uri[100];
	int i, rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	proxy = http_proxy_start(403);
	assert("proxy started", proxy != NULL, "proxy %p\n", (void*)proxy);
	if (proxy == NULL)
		goto exit;

	rc = MQTTClient_create(&c, "tcp://broker.invalid", "proxy leak", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto stop;

	opts.connectTimeout = 2;
	/* only one attempt: with the default, the client tries MQTT 3.1 after 3.1.1 */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	snprintf(proxy_uri, sizeof(proxy_uri), "http://user:pass@127.0.0.1:%d", http_proxy_port(proxy));
	opts.httpProxy = proxy_uri;
	for (i = 0; i < 2; ++i)
	{
		/* the proxy rejects the CONNECT request, so the connect fails */
		rc = MQTTClient_connect(c, &opts);
		assert("connect fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	}
	MQTTClient_destroy(&c);

stop:
	assert("two CONNECT requests", http_proxy_requests(proxy) == 2, "%d requests\n", http_proxy_requests(proxy));
	for (i = 0; i < 2; ++i)
		check_proxy_request(proxy, i);
	http_proxy_stop(proxy);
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
	struct http_proxy* proxy;
	char proxy_uri[100];
	int i, rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	proxy = http_proxy_start(403);
	assert("proxy started", proxy != NULL, "proxy %p\n", (void*)proxy);
	if (proxy == NULL)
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
	snprintf(proxy_uri, sizeof(proxy_uri), "http://user:pass@127.0.0.1:%d", http_proxy_port(proxy));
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
	assert("two CONNECT requests", http_proxy_requests(proxy) == 2, "%d requests\n", http_proxy_requests(proxy));
	for (i = 0; i < 2; ++i)
		check_proxy_request(proxy, i);
	http_proxy_stop(proxy);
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
	struct http_proxy* proxy;
	char uri[100];
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	proxy = http_proxy_start(403);
	assert("proxy started", proxy != NULL, "proxy %p\n", (void*)proxy);
	if (proxy == NULL)
		goto exit;

	/* the proxy is the broker too */
	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", http_proxy_port(proxy));
	rc = MQTTClient_create(&c, uri, "proxy leak", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto stop;

	opts.connectTimeout = 2;
	/* only one attempt: with the default, the client tries MQTT 3.1 after 3.1.1 */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	snprintf(uri, sizeof(uri), "http://user:pass@127.0.0.1:%d", http_proxy_port(proxy));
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
	assert("one CONNECT request", http_proxy_requests(proxy) == 1, "%d requests\n", http_proxy_requests(proxy));
	check_proxy_request(proxy, 0);
	assert("MQTT CONNECT without the proxy", http_proxy_mqtt_connects(proxy) == 1, "%d MQTT connects\n",
		http_proxy_mqtt_connects(proxy));
	http_proxy_stop(proxy);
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
