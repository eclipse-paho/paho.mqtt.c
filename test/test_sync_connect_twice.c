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
 * Test for MQTTClient_connect of a client which is still connected.
 *
 * The new connection replaced the old one without closing it, so its socket was
 * left open and, for a TLS connection, its SSL object and SSL_CTX were leaked.
 * Now the old connection is closed first.
 *
 * The test connects twice without disconnecting, checks that the second
 * connection works, then disconnects and destroys the client, a few times, and
 * checks that the number of open descriptors in the process doesn't grow. Test 1
 * connects with TCP, test 2 with TLS. The TLS memory itself is checked by the leak
 * sanitizer, when the test is built with it.
 */

#include "MQTTClient.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <fcntl.h>
#include <unistd.h>
#else
#include <windows.h>
#define snprintf _snprintf
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>          1: connect twice with TCP, 2: connect twice with TLS (default all)\n");
	printf("  --connection <uri>     URI of the test broker for TCP (default tcp://localhost:1883)\n");
	printf("  --hostname <host>      hostname of the TLS test broker (default localhost)\n");
	printf("  --server_key <file>    CA certificate to verify the broker with\n");
	printf("  --cycles <n>           number of cycles of connecting twice (default 3)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	char* connection;
	char ssl_connection[256];
	char* server_key_file;
	int verbose;
	int test_no;
	int cycles;
} options =
{
	"tcp://localhost:1883",
	"ssl://localhost:18885",
	"../../../test/ssl/test-root-ca.crt",
	0,
	0,
	3,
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
		else if (strcmp(argv[count], "--connection") == 0)
		{
			if (++count < argc)
				options.connection = argv[count];
			else
				usage();
		}
		else if (strcmp(argv[count], "--hostname") == 0)
		{
			if (++count < argc)
				snprintf(options.ssl_connection, sizeof(options.ssl_connection), "ssl://%s:18885", argv[count]);
			else
				usage();
		}
		else if (strcmp(argv[count], "--server_key") == 0)
		{
			if (++count < argc)
				options.server_key_file = argv[count];
			else
				usage();
		}
		else if (strcmp(argv[count], "--cycles") == 0)
		{
			if (++count < argc)
				options.cycles = atoi(argv[count]);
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


/* the number of open descriptors (handles on Windows) in this process */
int open_descriptors(void)
{
#if defined(_WIN32)
	DWORD count = 0;

	GetProcessHandleCount(GetCurrentProcess(), &count);
	return (int)count;
#else
	int count = 0;
	int fd;
	int max = (int)sysconf(_SC_OPEN_MAX);

	if (max <= 0 || max > 65536)
		max = 65536;
	for (fd = 0; fd < max; ++fd)
	{
		if (fcntl(fd, F_GETFD) != -1)
			count++;
	}
	return count;
#endif
}


/* one create, connect, connect again, publish, disconnect, destroy cycle */
int cycle(char* uri, int ssl)
{
	MQTTClient c;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_SSLOptions sslopts = MQTTClient_SSLOptions_initializer;
	MQTTClient_deliveryToken token;
	int rc;

	rc = MQTTClient_create(&c, uri, "connect_twice", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		return rc;

	if (ssl)
	{
		sslopts.trustStore = options.server_key_file;
		opts.ssl = &sslopts;
	}
	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	rc = MQTTClient_connect(c, &opts);
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto exit;

	rc = MQTTClient_connect(c, &opts);
	assert("good rc from the second connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto exit;
	assert("connected", MQTTClient_isConnected(c), "isConnected %d\n", MQTTClient_isConnected(c));

	/* the second connection works */
	rc = MQTTClient_publish(c, "connect_twice", 5, "hello", 1, 0, &token);
	assert("good rc from publish", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTCLIENT_SUCCESS)
	{
		rc = MQTTClient_waitForCompletion(c, token, 5000L);
		assert("publish completed", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	}

	rc = MQTTClient_disconnect(c, 1000);
	assert("good rc from disconnect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
exit:
	MQTTClient_destroy(&c);
	return rc;
}


int run_test(char* testname, char* uri, int ssl)
{
	int before, after, i;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	/* a first cycle, so that what is made once for the process is open before counting */
	cycle(uri, ssl);
	before = open_descriptors();
	for (i = 0; i < options.cycles; ++i)
		cycle(uri, ssl);
	after = open_descriptors();
	MyLog(LOGA_DEBUG, "Open descriptors before %d, after %d", before, after);
	/* a leak is a socket for each cycle. On Windows the count is of all the process's handles, of
	 * which the system can open one in a while, so fewer than one for each cycle isn't a leak */
	assert("no descriptors leaked by the second connect", after - before < options.cycles,
			"%d descriptors open before, %d after %d cycles\n", before, after, options.cycles);

	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int test1(struct Options options)
{
	return run_test("test_sync_connect_twice - connect twice with TCP", options.connection, 0);
}


int test2(struct Options options)
{
	return run_test("test_sync_connect_twice - connect twice with TLS", options.ssl_connection, 1);
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2};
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
