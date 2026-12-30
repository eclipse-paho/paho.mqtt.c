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
 * Test that malformed packets received from the server are rejected without
 * leaking what was read from them before the error was found.
 * Test 1: a QoS 1 PUBLISH without a packet identifier, after the topic
 * Test 2: an MQTT 5 PUBLISH whose properties are malformed, after the topic
 * Test 3: an MQTT 5 SUBACK with properties but no reason codes
 * Test 4: an MQTT 5 UNSUBACK with properties but no reason codes
 * Test 5: an MQTT 3.1.1 PUBLISH whose topic name contains '+'
 * Test 6: an MQTT 3.1.1 PUBLISH whose topic name contains '#'
 * Test 7: an MQTT 5 PUBLISH whose topic name contains '+'
 * Test 8: an MQTT 5 PUBLISH whose topic name contains '#'
 * The PUBLISH topic names of tests 5 to 8 break MQTT-3.3.2-2 / MQTT-4.7.1-1: the
 * wildcards can be used in subscription topic filters, but not in a PUBLISH.
 * The packets are passed to the deserialization functions directly, so the test
 * is built with the static library. Without PAHO_HIGH_PERFORMANCE, the library's
 * heap tracking shows any memory left allocated. With it, the error paths are
 * still run, so that LeakSanitizer reports leaks when the tests are built with it.
 */

#include "MQTTClient.h"
#include "MQTTPacket.h"
#include "MQTTPacketOut.h"
#if !defined(HIGH_PERFORMANCE)
#include "Heap.h"
#endif
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#else
#include <windows.h>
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


/* the size of the library's heap, or 0 when it isn't tracked */
static size_t heap_size(void)
{
#if !defined(HIGH_PERFORMANCE)
	return Heap_get_info()->current_size;
#else
	return 0;
#endif
}

/* MQTT 5 properties with a Reason String and a User Property, whose values are copied when read */
#define PROPERTIES \
	14, \
	0x1f, 0x00, 0x03, 'b', 'a', 'd', \
	0x26, 0x00, 0x01, 'k', 0x00, 0x02, 'v', 'v'

typedef void* deserialize_fn(int, unsigned char, char*, size_t);

/* the packet must be rejected, and leave the heap as it was */
static int run_test(const char* testname, deserialize_fn* deserialize, int MQTTVersion, unsigned char header,
		const unsigned char* data, size_t len)
{
	char* buf = malloc(len);
	size_t before;
	void* pack;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	memcpy(buf, data, len);
	before = heap_size();
	pack = (*deserialize)(MQTTVersion, header, buf, len);
	assert("malformed packet rejected", pack == NULL, "pack was %p\n", pack);
	assert("nothing left allocated", heap_size() == before, "%d bytes left allocated\n",
		(int)(heap_size() - before));
	free(buf);

	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}

int test1(struct Options options)
{
	/* the topic "a/b", and no room for the packet identifier which QoS 1 needs */
	static const unsigned char data[] = {0x00, 0x03, 'a', '/', 'b', 0x00};

	return run_test("test_malformed_packets-1 - PUBLISH without a packet identifier", MQTTPacket_publish,
		MQTTVERSION_3_1_1, 0x32, data, sizeof(data));
}

int test2(struct Options options)
{
	/* the topic, the packet identifier, and properties longer than the packet */
	static const unsigned char data[] = {0x00, 0x03, 'a', '/', 'b', 0x00, 0x01, 0x10, 0x26};

	return run_test("test_malformed_packets-2 - MQTT 5 PUBLISH with malformed properties", MQTTPacket_publish,
		MQTTVERSION_5, 0x32, data, sizeof(data));
}

int test3(struct Options options)
{
	/* the packet identifier and properties, but no reason codes */
	static const unsigned char data[] = {0x00, 0x01, PROPERTIES};

	return run_test("test_malformed_packets-3 - MQTT 5 SUBACK without reason codes", MQTTPacket_suback,
		MQTTVERSION_5, 0x90, data, sizeof(data));
}

int test4(struct Options options)
{
	static const unsigned char data[] = {0x00, 0x01, PROPERTIES};

	return run_test("test_malformed_packets-4 - MQTT 5 UNSUBACK without reason codes", MQTTPacket_unsuback,
		MQTTVERSION_5, 0xb0, data, sizeof(data));
}

int test5(struct Options options)
{
	/* the topic "sensor/+/temp" */
	static const unsigned char data[] = {0x00, 0x0d, 's', 'e', 'n', 's', 'o', 'r', '/', '+', '/',
		't', 'e', 'm', 'p'};

	return run_test("test_malformed_packets-5 - MQTT 3.1.1 PUBLISH topic with '+'", MQTTPacket_publish,
		MQTTVERSION_3_1_1, 0x30, data, sizeof(data));
}

int test6(struct Options options)
{
	/* the topic "sensor/#" */
	static const unsigned char data[] = {0x00, 0x08, 's', 'e', 'n', 's', 'o', 'r', '/', '#'};

	return run_test("test_malformed_packets-6 - MQTT 3.1.1 PUBLISH topic with '#'", MQTTPacket_publish,
		MQTTVERSION_3_1_1, 0x30, data, sizeof(data));
}

int test7(struct Options options)
{
	/* the topic "sensor/+/temp", and no properties */
	static const unsigned char data[] = {0x00, 0x0d, 's', 'e', 'n', 's', 'o', 'r', '/', '+', '/',
		't', 'e', 'm', 'p', 0x00};

	return run_test("test_malformed_packets-7 - MQTT 5 PUBLISH topic with '+'", MQTTPacket_publish,
		MQTTVERSION_5, 0x30, data, sizeof(data));
}

int test8(struct Options options)
{
	/* the topic "sensor/#", and no properties */
	static const unsigned char data[] = {0x00, 0x08, 's', 'e', 'n', 's', 'o', 'r', '/', '#', 0x00};

	return run_test("test_malformed_packets-8 - MQTT 5 PUBLISH topic with '#'", MQTTPacket_publish,
		MQTTVERSION_5, 0x30, data, sizeof(data));
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3, test4, test5, test6, test7, test8};
	MQTTClient c = NULL;
	int i;

	getopts(argc, argv);

	/* creating a client initializes the library, including its heap tracking */
	if (MQTTClient_create(&c, "tcp://localhost:1883", "malformed packets", MQTTCLIENT_PERSISTENCE_NONE,
			NULL) != MQTTCLIENT_SUCCESS)
	{
		MyLog(LOGA_INFO, "Failed to create a client");
		return 1;
	}

	if (options.test_no == 0)
	{
		for (i = 1; i < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])); ++i)
			rc += test_funcs[i](options);
	}
	else if (options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();

	MQTTClient_destroy(&c);

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
