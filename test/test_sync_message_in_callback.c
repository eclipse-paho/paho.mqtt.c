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
 * Test that the synchronous client doesn't free a message while messageArrived is using it
 * (Eclipse security report #1570). MQTTClient_run left the message in the client's message
 * queue while it called messageArrived without the client mutex, so a disconnect of a clean
 * session on another thread emptied the queue and freed the message, the topic name and the
 * queue entry out from under the callback.
 * Client c, with a clean session, publishes a message to itself. While messageArrived is
 * delayed, the main thread disconnects client c. messageArrived then checks the message.
 * Test 1: messageArrived frees the message and returns 1
 * Test 2: messageArrived returns 0, so the library must free the message
 * Both tests check that the message was intact in messageArrived, and that no memory is
 * freed twice or left unfreed when the library terminates.
 */

#include "MQTTClient.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <unistd.h>
#else
#include <windows.h>
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: messageArrived returns 1; 2: messageArrived returns 0 (default all)\n");
	printf("  --connection <uri>  broker to connect to (default tcp://localhost:1883)\n");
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
#if defined(_WIN32) || defined(_WINDOWS)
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


#define TOPIC "sync message freed in callback"
#define PAYLOAD "a message for messageArrived to read after the disconnect"

volatile int in_callback = 0;
volatile int callback_done = 0;
volatile int message_intact = 0;
int callback_rc = 1;
int heap_errors = 0;

void traceCallback(enum MQTTCLIENT_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Some memory not freed") || strstr(message, "Failed to remove heap item"))
	{
		MyLog(LOGA_INFO, "Heap error: %s", message);
		++heap_errors;
	}
	else if (strstr(message, "Heap element size"))
		MyLog(LOGA_INFO, "%s", message);
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTClient_message* message)
{
	if (in_callback) /* only the first delivery is checked */
		return 1;
	in_callback = 1;
	MySleep(500); /* the main thread disconnects meanwhile */
	message_intact = strcmp(topicName, TOPIC) == 0 && message->payloadlen == (int)strlen(PAYLOAD) &&
		memcmp(message->payload, PAYLOAD, message->payloadlen) == 0;
	MyLog(LOGA_INFO, "messageArrived: message intact %d, returning %d", message_intact, callback_rc);
	if (callback_rc)
	{
		MQTTClient_freeMessage(&message);
		MQTTClient_free(topicName);
	}
	callback_done = 1;
	return callback_rc;
}


int run_test(char* testname, int rc_from_callback)
{
	MQTTClient c = NULL;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_deliveryToken dt;
	int rc, i;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = heap_errors = 0;
	in_callback = callback_done = message_intact = 0;
	callback_rc = rc_from_callback;
	MQTTClient_setTraceCallback(traceCallback);
	MQTTClient_setTraceLevel(MQTTCLIENT_TRACE_ERROR);

	rc = MQTTClient_create(&c, options.connection, "sync message freed in callback", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (c == NULL)
		goto exit;
	rc = MQTTClient_setCallbacks(c, NULL, NULL, messageArrived, NULL);
	assert("good rc from setCallbacks", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	opts.cleansession = 1;
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	rc = MQTTClient_connect(c, &opts);
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto destroy;

	rc = MQTTClient_subscribe(c, TOPIC, 0);
	assert("good rc from subscribe", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	rc = MQTTClient_publish(c, TOPIC, (int)strlen(PAYLOAD), PAYLOAD, 0, 0, &dt);
	assert("good rc from publish", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	for (i = 0; i < 500 && !in_callback; ++i)
		MySleep(10);
	assert("messageArrived called", in_callback, "in_callback was %d\n", in_callback);

	/* empties the message queue of the clean session while messageArrived is running */
	rc = MQTTClient_disconnect(c, 0);
	assert("good rc from disconnect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	for (i = 0; i < 500 && !callback_done; ++i)
		MySleep(10);
	assert("messageArrived finished", callback_done, "callback_done was %d\n", callback_done);
	assert("message intact in messageArrived", message_intact, "message_intact was %d\n", message_intact);

destroy:
	/* the library terminates when the last client is destroyed, and reports any memory not freed */
	MQTTClient_destroy(&c);
exit:
	assert("no memory freed twice or left unfreed", heap_errors == 0, "%d heap errors\n", heap_errors);
	MQTTClient_setTraceCallback(NULL);

	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}

int test1(struct Options options)
{
	return run_test("test_sync_message_in_callback-1 - messageArrived returns 1", 1);
}

int test2(struct Options options)
{
	return run_test("test_sync_message_in_callback-2 - messageArrived returns 0", 0);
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
	else if (options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
