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
 *    Ian Craggs - stop the test server by connecting to it, as closing its socket can hang on macOS
 *******************************************************************************/

/**
 * @file
 * Test for the server URIs of the connect options, of the synchronous client, or of
 * the asynchronous client when built with TEST_ASYNC defined.
 *
 * The transport (TCP, WebSocket, TLS or a Unix socket) selected by the scheme of a
 * server URI was set for that URI, but never cleared. So after a ws:// URI, a later
 * tcp:// URI, or the URI given to create, was connected with WebSocket.
 * Now each URI is connected with its own transport.
 *
 * Test 1: a ws:// URI which fails, followed by a tcp:// URI.
 * Test 2: a connect with a ws:// URI which fails, followed by a connect without server
 * URIs, to the tcp:// URI given to create.
 * Test 3: a server URI with an unknown scheme is rejected by connect.
 *
 * The test runs its own minimal MQTT server, mqtt_server.c, which counts the connections
 * which start with an MQTT CONNECT and with a WebSocket upgrade request. No broker is
 * needed.
 */

#if defined(TEST_ASYNC)
#include "MQTTAsync.h"
#define TESTNAME "test_async_server_uris"
#define Client MQTTAsync
#define Client_create MQTTAsync_create
#define Client_destroy MQTTAsync_destroy
#define CLIENT_SUCCESS MQTTASYNC_SUCCESS
#define CLIENT_FAILURE MQTTASYNC_FAILURE
#define CLIENT_BAD_PROTOCOL MQTTASYNC_BAD_PROTOCOL
#else
#include "MQTTClient.h"
#define TESTNAME "test_sync_server_uris"
#define Client MQTTClient
#define Client_create MQTTClient_create
#define Client_destroy MQTTClient_destroy
#define CLIENT_SUCCESS MQTTCLIENT_SUCCESS
#define CLIENT_FAILURE MQTTCLIENT_FAILURE
#define CLIENT_BAD_PROTOCOL MQTTCLIENT_BAD_PROTOCOL
#endif
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>

#include "mqtt_server.h"
#include "test_thread.h"

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <unistd.h>
#else
#include <windows.h>
#define snprintf _snprintf
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: ws:// URI which fails, then tcp://;\n");
	printf("                 2: connect with a ws:// URI which fails, then without server URIs;\n");
	printf("                 3: server URI with an unknown scheme (default all)\n");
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
 * The test server answers CONNECT with a CONNACK, and counts the connections which
 * start with a CONNECT, and those which don't, such as with a WebSocket upgrade request.
 */
struct mqtt_server* server;

/* a port on which nothing listens, so that connecting to it fails straight away */
int closed_port(void)
{
	struct mqtt_server* s = mqtt_server_start(NULL, NULL);
	int port = 0;

	if (s)
	{
		port = mqtt_server_port(s);
		mqtt_server_stop(s);
	}
	return port;
}

#endif

#if defined(TEST_ASYNC)
/* set in callbacks, so read and written with test_shared_get and set */
struct
{
	int done;
	int rc;
} conn;

void onConnect(void* context, MQTTAsync_successData* response)
{
	test_shared_set(&conn.rc, MQTTASYNC_SUCCESS);
	test_shared_set(&conn.done, 1);
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	int rc = response ? response->code : MQTTASYNC_FAILURE;

	test_shared_set(&conn.rc, (rc == MQTTASYNC_SUCCESS) ? MQTTASYNC_FAILURE : rc);
	test_shared_set(&conn.done, 1);
}

/**
 * Connect, with the given server URIs if count > 0, and wait for the result.
 * @return the return code of MQTTAsync_connect if it fails, otherwise the result
 */
int do_connect(MQTTAsync c, char** serverURIs, int count)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	int rc, i;

	test_shared_set(&conn.done, 0);
	test_shared_set(&conn.rc, MQTTASYNC_FAILURE);
	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 2;
	opts.serverURIs = serverURIs;
	opts.serverURIcount = count;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	if ((rc = MQTTAsync_connect(c, &opts)) != MQTTASYNC_SUCCESS)
		return rc;
	for (i = 0; !test_shared_get(&conn.done) && i < 100; ++i)
		MySleep(100);
	return test_shared_get(&conn.rc);
}

void do_disconnect(MQTTAsync c)
{
	MQTTAsync_disconnectOptions opts = MQTTAsync_disconnectOptions_initializer;
	int i;

	MQTTAsync_disconnect(c, &opts);
	for (i = 0; MQTTAsync_isConnected(c) && i < 50; ++i)
		MySleep(100);
}
#else
/**
 * Connect, with the given server URIs if count > 0.
 * @return the return code of MQTTClient_connect
 */
int do_connect(MQTTClient c, char** serverURIs, int count)
{
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 2;
	opts.serverURIs = serverURIs;
	opts.serverURIcount = count;
	return MQTTClient_connect(c, &opts);
}

void do_disconnect(MQTTClient c)
{
	MQTTClient_disconnect(c, 1000);
}
#endif


#if !defined(_WINDOWS)
/* a server URI of a test, as a format with the port */
struct uri
{
	const char* format;
	int to_server; /* the port of the test server, otherwise one on which nothing listens */
};

/**
 * Create a client for the test server, connect with the given server URIs, then, if
 * reconnect is set, connect again without server URIs.
 * @param expected_rc the return code expected from the connect with the server URIs
 */
int run_test(char* testname, const struct uri* uris, int count, int expected_rc, int reconnect)
{
	Client c = NULL;
	char buffers[4][64];
	char* serverURIs[4];
	int rc, i, closed = closed_port();

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	if ((server = mqtt_server_start(NULL, NULL)) == NULL)
	{
		assert("test server started", 0, "errno %d\n", errno);
		goto exit;
	}
	for (i = 0; i < count; ++i)
	{
		snprintf(buffers[i], sizeof(buffers[i]), uris[i].format, uris[i].to_server ? mqtt_server_port(server) : closed);
		serverURIs[i] = buffers[i];
		MyLog(LOGA_DEBUG, "server URI %s", serverURIs[i]);
	}

	rc = Client_create(&c, mqtt_server_uri(server), "server uris", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == CLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != CLIENT_SUCCESS)
		goto exit;

	rc = do_connect(c, serverURIs, count);
	assert("expected rc from connect with server URIs", rc == expected_rc, "rc was %d, expected %d\n", rc, expected_rc);
	if (rc == CLIENT_SUCCESS)
		do_disconnect(c);
	if (reconnect)
	{
		rc = do_connect(c, NULL, 0);
		assert("good rc from connect without server URIs", rc == CLIENT_SUCCESS, "rc was %d\n", rc);
		if (rc == CLIENT_SUCCESS)
			do_disconnect(c);
	}
	assert("connected with MQTT", mqtt_server_connects(server) == (expected_rc == CLIENT_SUCCESS) + reconnect,
			"MQTT connects %d\n", mqtt_server_connects(server));
	assert("no WebSocket upgrade request", mqtt_server_other_connections(server) == 0,
			"WebSocket upgrade requests %d\n", mqtt_server_other_connections(server));

	Client_destroy(&c);
exit:
	mqtt_server_stop(server);
	server = NULL;
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}
#endif


int test1(struct Options options)
{
	char* testname = TESTNAME " - ws:// URI which fails, then tcp://";
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping %s on Windows", testname);
	return 0;
#else
	static const struct uri uris[] = {{"ws://127.0.0.1:%d", 0}, {"tcp://127.0.0.1:%d", 1}};

	return run_test(testname, uris, 2, CLIENT_SUCCESS, 0);
#endif
}


int test2(struct Options options)
{
	char* testname = TESTNAME " - connect with a ws:// URI which fails, then without server URIs";
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping %s on Windows", testname);
	return 0;
#else
	static const struct uri uris[] = {{"ws://127.0.0.1:%d", 0}};

	return run_test(testname, uris, 1, CLIENT_FAILURE, 1);
#endif
}


int test3(struct Options options)
{
	char* testname = TESTNAME " - server URI with an unknown scheme";
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping %s on Windows", testname);
	return 0;
#else
	static const struct uri uris[] = {{"tcp://127.0.0.1:%d", 0}, {"foo://127.0.0.1:%d", 1}};

	return run_test(testname, uris, 2, CLIENT_BAD_PROTOCOL, 0);
#endif
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3};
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
