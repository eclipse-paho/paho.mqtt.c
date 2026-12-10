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
 * Test for MQTTClient_connect, when the options ask for MQTT 5.
 *
 * MQTTClient_connect returns only the reason code, so it can't return the CONNACK
 * properties which MQTTClient_connect5 returns in its response. When a client
 * created with MQTTClient_create connected with MQTTVersion 5 in the options,
 * the connect succeeded as MQTT 5, and the properties were never freed. The
 * client was then an MQTT 5 client, although it wasn't created for MQTT 5, as
 * MQTTClient_createOptions requires. Now MQTTClient_connect rejects MQTT 5.
 *
 * Test 1: MQTTClient_connect, with MQTTVersion 5 in the options, is rejected with
 * MQTTCLIENT_WRONG_MQTT_VERSION, and the client can still connect with MQTT 3.1.1.
 * Test 2: MQTTClient_connect5, with a client created for MQTT 5, and the response
 * freed by the test, as an application does.
 *
 * The test connects to the test broker, which answers an MQTT 5 CONNECT with
 * properties. Memory left unfreed is reported by the heap tracking when the client
 * is destroyed.
 */


#include "MQTTClient.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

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
	printf("  --test_no <n>       1: MQTTClient_connect with MQTT 5 rejected; 2: MQTTClient_connect5 (default all)\n");
	printf("  --connection <uri>  URI of the test broker (default tcp://localhost:1883)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	char* connection;
	int verbose;
	int test_no;
} options =
{
	"tcp://localhost:1883",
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
		else if (strcmp(argv[count], "--connection") == 0)
		{
			if (++count < argc)
				options.connection = argv[count];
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


/* counted in the trace callback, which the library's threads may call too */
struct
{
	int heap_errors;
} results;

void traceCallback(enum MQTTCLIENT_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Some memory not freed") || strstr(message, "Failed to remove heap item"))
	{
		MyLog(LOGA_INFO, "Heap error: %s", message);
		test_shared_add(&results.heap_errors, 1);
	}
	else if (strstr(message, "Heap element size"))
		MyLog(LOGA_INFO, "%s", message);
}

/**
 * Connect to the test broker, disconnect, and destroy the client, which then
 * reports any memory not freed.
 * @param use_connect5 whether to connect with MQTTClient_connect5, with a client
 * created for MQTT 5, rather than with MQTTClient_connect, with a client created
 * by MQTTClient_create, which is rejected with MQTT 5 in the options and then
 * connects with MQTT 3.1.1
 */
int run_test(char* testname, int use_connect5)
{
	MQTTClient c = NULL;
	MQTTClient_createOptions createOpts = MQTTClient_createOptions_initializer;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer5;
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	memset((void*)&results, '\0', sizeof(results));
	MQTTClient_setTraceCallback(traceCallback);
	MQTTClient_setTraceLevel(MQTTCLIENT_TRACE_ERROR);

	if (use_connect5)
	{
		createOpts.MQTTVersion = MQTTVERSION_5;
		rc = MQTTClient_createWithOptions(&c, options.connection, "connect response", MQTTCLIENT_PERSISTENCE_NONE,
				NULL, &createOpts);
	}
	else /* an MQTT 3.1.1 client, which MQTTClient_connect accepts */
		rc = MQTTClient_create(&c, options.connection, "connect response", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto exit;

	opts.keepAliveInterval = 20;
	opts.cleanstart = 1;
	if (use_connect5)
	{
		MQTTResponse response = MQTTClient_connect5(c, &opts, NULL, NULL);

		rc = response.reasonCode;
		assert("CONNACK properties in the response", response.properties != NULL && response.properties->count > 0,
				"properties %p\n", (void*)response.properties);
		MQTTResponse_free(response);
	}
	else
	{
		rc = MQTTClient_connect(c, &opts);
		assert("MQTT 5 rejected by MQTTClient_connect", rc == MQTTCLIENT_WRONG_MQTT_VERSION, "rc was %d\n", rc);
		assert("not connected", !MQTTClient_isConnected(c), "connected %d\n", MQTTClient_isConnected(c));
		if (MQTTClient_isConnected(c)) /* connected with MQTT 5, so close the connection */
			MQTTClient_disconnect(c, 0);
		opts.MQTTVersion = MQTTVERSION_3_1_1;
		opts.cleanstart = 0; /* MQTT 5 only */
		opts.cleansession = 1;
		rc = MQTTClient_connect(c, &opts);
	}
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	if (rc == MQTTCLIENT_SUCCESS)
	{
		rc = use_connect5 ? MQTTClient_disconnect5(c, 1000, MQTTREASONCODE_SUCCESS, NULL) : MQTTClient_disconnect(c, 1000);
		assert("good rc from disconnect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	}

	MQTTClient_destroy(&c); /* the last client, so the heap is checked */
	assert("no memory left unfreed", test_shared_get(&results.heap_errors) == 0, "%d heap errors\n",
			test_shared_get(&results.heap_errors));
exit:
	MQTTClient_setTraceCallback(NULL);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int test1(struct Options options)
{
	char* testname = "test_sync_connect_response - MQTTClient_connect with MQTT 5 rejected";
	return run_test(testname, 0);
}


int test2(struct Options options)
{
	char* testname = "test_sync_connect_response - MQTTClient_connect5";
	return run_test(testname, 1);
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
