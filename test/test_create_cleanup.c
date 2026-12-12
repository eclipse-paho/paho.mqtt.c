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
 * Test that a failed MQTTClient_createWithOptions leaves nothing behind.
 *
 * When the persistence store could not be opened or restored, create returned an error but
 * left the client in the library's lists with its persistence store open. The handle is only
 * valid after a successful return, so the application can't destroy that client: its memory
 * leaked, an opened store was never closed, and the library was never terminated.
 *
 * The tests use a user persistence implementation which fails to open (test 1) or to list its
 * keys after opening (test 2), and count the calls of popen and pclose. After the failed create,
 * a client is created and destroyed again, which must work and terminate the library, so that
 * a leak checker sees anything left over. No broker is needed.
 */

#include "MQTTClient.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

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

#define assert(a, b) myassert(__FILE__, __LINE__, a, b)

int failures = 0;

void myassert(char* filename, int lineno, char* description, int value)
{
	if (!value)
	{
		++failures;
		printf("Assertion failed, file %s, line %d, description: %s\n", filename, lineno, description);
	}
	else if (options.verbose)
		printf("Assertion succeeded, file %s, line %d, description: %s\n", filename, lineno, description);
	fflush(stdout);
}


/* A user persistence implementation which stores nothing, and fails to open or to list its keys */

static int store = 0; /* the handle of the store */
static int fail_open = 0;
static int open_count = 0;
static int close_count = 0;

int pers_open(void** handle, const char* clientID, const char* serverURI, void* context)
{
	++open_count;
	if (fail_open)
		return MQTTCLIENT_PERSISTENCE_ERROR;
	*handle = &store;
	return 0;
}

int pers_close(void* handle)
{
	++close_count;
	return 0;
}

int pers_put(void* handle, char* key, int bufcount, char* buffers[], int buflens[])
{
	return 0;
}

int pers_get(void* handle, char* key, char** buffer, int* buflen)
{
	return MQTTCLIENT_PERSISTENCE_ERROR;
}

int pers_remove(void* handle, char* key)
{
	return 0;
}

int pers_keys(void* handle, char*** keys, int* nkeys)
{
	return MQTTCLIENT_PERSISTENCE_ERROR;
}

int pers_clear(void* handle)
{
	return 0;
}

int pers_containskey(void* handle, char* key)
{
	return MQTTCLIENT_PERSISTENCE_ERROR;
}

MQTTClient_persistence persistence =
{
	&store,
	pers_open,
	pers_close,
	pers_put,
	pers_get,
	pers_remove,
	pers_keys,
	pers_clear,
	pers_containskey
};


void test_failed_create(int open_fails)
{
	MQTTClient c = NULL;
	int rc;

	printf("Test %d: the persistence store fails to %s\n", open_fails ? 1 : 2, open_fails ? "open" : "list its keys");
	fail_open = open_fails;
	open_count = close_count = 0;

	rc = MQTTClient_create(&c, "tcp://localhost:1883", "create_cleanup", MQTTCLIENT_PERSISTENCE_USER, &persistence);
	assert("create fails", rc == MQTTCLIENT_PERSISTENCE_ERROR);
	assert("the store is opened once", open_count == 1);
	if (open_fails)
		assert("a store which wasn't opened isn't closed", close_count == 0);
	else
		assert("the opened store is closed once", close_count == 1);

	c = NULL;
	rc = MQTTClient_create(&c, "tcp://localhost:1883", "create_cleanup", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("a later create succeeds", rc == MQTTCLIENT_SUCCESS && c != NULL);
	if (rc == MQTTCLIENT_SUCCESS)
	{
		MQTTClient_destroy(&c);
		assert("destroy clears the handle", c == NULL);
	}
}


int main(int argc, char** argv)
{
	getopts(argc, argv);

	if (options.test_no == 0 || options.test_no == 1)
		test_failed_create(1);
	if (options.test_no == 0 || options.test_no == 2)
		test_failed_create(0);
	if (options.test_no < 0 || options.test_no > 2)
		usage();

	printf("verdict %s\n", failures == 0 ? "pass" : "fail");
	return failures;
}
