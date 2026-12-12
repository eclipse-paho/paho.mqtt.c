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
 * Test for issue 1763: the send and receive threads set their state to STOPPED,
 * which MQTTAsync_destroy() waits for, before they released their OpenSSL thread
 * state. So destroy could return, and the application exit, while a thread was
 * still in OPENSSL_thread_stop(), and OpenSSL's atexit cleanup crashed it. That
 * happens in an SSL build even when the client doesn't use TLS.
 *
 * The window is a few microseconds wide, so this test replaces the function the
 * library calls, OPENSSL_thread_stop(), or ERR_remove_state() with LibreSSL, with
 * one which sleeps for 300 ms before calling the real one, and counts the threads
 * which have finished it. Defining the function in this program replaces it for the
 * static library, and on Linux for the shared library too, but not for the shared
 * library on macOS, so that isn't tested. The test isn't built on Windows.
 *
 * Test 1: a connect to a closed port, then destroy. No broker is needed.
 * Test 2: a connect to the broker, a disconnect, then destroy.
 * Test 3: a second client connects while the first client's threads are in the
 * OpenSSL cleanup, so new threads start. The old threads must not set the new
 * threads' state to STOPPED, or the second client's destroy doesn't wait for them.
 * No broker is needed.
 */

#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* for RTLD_NEXT on glibc */
#endif

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <sys/time.h>
#include <unistd.h>
#include <pthread.h>
#include <dlfcn.h>
#include <openssl/opensslv.h>

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>          1: closed port, 2: broker, 3: new threads while the old ones stop (default all)\n");
	printf("  --connection <uri>     the broker, for test 2 (default tcp://localhost:1883)\n");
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
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", (unsigned long)(ts.tv_usec / 1000L));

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


/* the worker threads which have entered, and finished, the OpenSSL thread cleanup */
static pthread_mutex_t count_mutex = PTHREAD_MUTEX_INITIALIZER;
static int entered = 0;
static int finished = 0;

static void counts(int* e, int* f)
{
	pthread_mutex_lock(&count_mutex);
	*e = entered;
	*f = finished;
	pthread_mutex_unlock(&count_mutex);
}

static void reset(void)
{
	pthread_mutex_lock(&count_mutex);
	entered = finished = 0;
	pthread_mutex_unlock(&count_mutex);
}

/* count the thread in, sleep to widen the window, call the real function, count it out */
static void cleanup(const char* name, unsigned long arg)
{
	void (*real)(unsigned long) = (void (*)(unsigned long))dlsym(RTLD_NEXT, name);

	pthread_mutex_lock(&count_mutex);
	++entered;
	pthread_mutex_unlock(&count_mutex);
	MySleep(300);
	if (real)
		real(arg);
	pthread_mutex_lock(&count_mutex);
	++finished;
	pthread_mutex_unlock(&count_mutex);
}

/* the function each worker thread calls when it ends, as chosen in MQTTAsyncUtils.c */
#if ((OPENSSL_VERSION_NUMBER < 0x1010000fL) || defined(LIBRESSL_VERSION_NUMBER)) || defined(OPENSSL_IS_BORINGSSL)
void ERR_remove_state(unsigned long pid)
{
	cleanup("ERR_remove_state", pid);
}
#else
void OPENSSL_thread_stop(void)
{
	cleanup("OPENSSL_thread_stop", 0);
}
#endif


/* the result of the last connect or disconnect: 1 connected, -1 failed, 2 disconnected */
static int connect_done = 0;

static void set_done(int value)
{
	pthread_mutex_lock(&count_mutex);
	connect_done = value;
	pthread_mutex_unlock(&count_mutex);
}

static int get_done(void)
{
	int value;

	pthread_mutex_lock(&count_mutex);
	value = connect_done;
	pthread_mutex_unlock(&count_mutex);
	return value;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	set_done(1);
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	set_done(-1);
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	set_done(2);
}

/* connect, which starts the worker threads, and wait for the result */
static int start(MQTTAsync* c, const char* uri, const char* clientid, int expected)
{
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	int rc, i;

	set_done(0);
	rc = MQTTAsync_create(c, uri, clientid, MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		return rc;
	opts.connectTimeout = 5;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	rc = MQTTAsync_connect(*c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	for (i = 0; get_done() == 0 && i < 100; ++i)
		MySleep(100);
	assert("connect result as expected", get_done() == expected, "connect result was %d, expected %d\n",
			get_done(), expected);
	return rc;
}

/* destroy the client, and check that every worker thread started has finished its cleanup */
static void destroy_and_check(MQTTAsync* c, int started)
{
	int e, f;

	MQTTAsync_destroy(c);
	counts(&e, &f);
	MyLog(LOGA_INFO, "after MQTTAsync_destroy: %d threads entered the OpenSSL cleanup, %d finished it", e, f);
	assert("every worker thread entered the OpenSSL cleanup", e == started,
			"%d of %d entered\n", e, started);
	assert("every worker thread finished it before destroy returned", f == started,
			"%d of %d finished\n", f, started);
}


int test1(struct Options options)
{
	char* testname = "test1";
	MQTTAsync c = NULL;

	MyLog(LOGA_INFO, "Starting test 1 - destroy after a connect to a closed port");
	reset();
	if (start(&c, "tcp://127.0.0.1:1", "test_issue1763_1", -1) == MQTTASYNC_SUCCESS)
		destroy_and_check(&c, 2);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int test2(struct Options options)
{
	char* testname = "test2";
	MQTTAsync c = NULL;

	MyLog(LOGA_INFO, "Starting test 2 - destroy after a connection to the broker");
	reset();
	if (start(&c, options.connection, "test_issue1763_2", 1) == MQTTASYNC_SUCCESS)
	{
		MQTTAsync_disconnectOptions opts = MQTTAsync_disconnectOptions_initializer;
		int i;

		opts.onSuccess = onDisconnect;
		MQTTAsync_disconnect(c, &opts);
		for (i = 0; get_done() != 2 && i < 50; ++i)
			MySleep(100);
		destroy_and_check(&c, 2);
	}
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


static void* destroy_thread(void* arg)
{
	MQTTAsync_destroy((MQTTAsync*)arg);
	return NULL;
}

int test3(struct Options options)
{
	char* testname = "test3";
	MQTTAsync first = NULL, second = NULL;
	pthread_t thread;
	int e = 0, f = 0, i;

	MyLog(LOGA_INFO, "Starting test 3 - new worker threads start while the old ones are in the OpenSSL cleanup");
	reset();
	if (start(&first, "tcp://127.0.0.1:1", "test_issue1763_3a", -1) != MQTTASYNC_SUCCESS)
		goto exit;
	/* destroy the first client on another thread, and wait for its worker threads to reach the cleanup */
	pthread_create(&thread, NULL, destroy_thread, &first);
	for (i = 0; e < 2 && i < 100; ++i)
	{
		MySleep(10);
		counts(&e, &f);
	}
	assert("the first client's worker threads are in the OpenSSL cleanup", e == 2 && f == 0,
			"%d entered, %d finished\n", e, f);
	/* a connect now starts two new worker threads */
	if (start(&second, "tcp://127.0.0.1:1", "test_issue1763_3b", -1) == MQTTASYNC_SUCCESS)
	{
		pthread_join(thread, NULL);
		MySleep(500); /* the old threads have finished, and must have left the new threads' states alone */
		counts(&e, &f);
		assert("the old threads have finished the cleanup", f == 2, "%d finished\n", f);
		destroy_and_check(&second, 4);
	}
	else
		pthread_join(thread, NULL);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3};

	getopts(argc, argv);
	if (options.test_no == 0)
	{
		for (options.test_no = 1; options.test_no < (int)(sizeof(test_funcs)/sizeof(test_funcs[0])); ++options.test_no)
			rc += test_funcs[options.test_no](options);
	}
	else if (options.test_no > 0 && options.test_no < (int)(sizeof(test_funcs)/sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();
	MyLog(LOGA_INFO, "Total tests run: %d", tests);
	MyLog(LOGA_INFO, rc == 0 ? "verdict pass" : "verdict fail");
	return rc;
}
