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
 * Test for issue 1741: a persistence key with no '-'.
 *
 * When an asynchronous client is created, it sorts the keys in its persistence store by the
 * sequence number after the '-' in each key, to restore its commands in order. A key with
 * no '-' made the comparison function dereference NULL + 1. The library's own keys always
 * have a '-', but an application's persistence can return others.
 *
 * The test uses an application persistence whose store always holds the same keys, some of
 * which have no '-', and whose remove does nothing, so that the keys are still there when
 * the commands are restored. Creating the client must not crash. No broker is needed.
 */

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>

int tests = 0;
int failures = 0;

#define assert(a, b, c, ...) myassert(__FILE__, __LINE__, a, b, c, __VA_ARGS__)

void myassert(char* filename, int lineno, char* description, int value, char* format, ...)
{
	++tests;
	if (!value)
	{
		va_list args;

		++failures;
		printf("Assertion failed, file %s, line %d, description: %s\n", filename, lineno, description);
		va_start(args, format);
		vprintf(format, args);
		va_end(args);
	}
}


/* the keys in the store: some have no '-' */
static const char* store_keys[] = {"bad", "s-1", "notes", "c5x", "q"};
#define NKEYS (int)(sizeof(store_keys) / sizeof(store_keys[0]))

static int keys_calls = 0;

static int test_open(void** handle, const char* clientID, const char* serverURI, void* context)
{
	*handle = context;
	return 0;
}

static int test_close(void* handle)
{
	return 0;
}

static int test_put(void* handle, char* key, int bufcount, char* buffers[], int buflens[])
{
	return 0;
}

/* each record is a single byte, which isn't a valid persisted packet */
static int test_get(void* handle, char* key, char** buffer, int* buflen)
{
	if ((*buffer = MQTTAsync_malloc(1)) == NULL)
		return MQTTCLIENT_PERSISTENCE_ERROR;
	**buffer = 0;
	*buflen = 1;
	return 0;
}

/* do nothing, so the keys are still there when the commands are restored */
static int test_remove(void* handle, char* key)
{
	return 0;
}

static int test_keys(void* handle, char*** keys, int* nkeys)
{
	int i;

	++keys_calls;
	if ((*keys = MQTTAsync_malloc(NKEYS * sizeof(char*))) == NULL)
		return MQTTCLIENT_PERSISTENCE_ERROR;
	for (i = 0; i < NKEYS; ++i)
	{
		if (((*keys)[i] = MQTTAsync_malloc(strlen(store_keys[i]) + 1)) == NULL)
			return MQTTCLIENT_PERSISTENCE_ERROR;
		strcpy((*keys)[i], store_keys[i]);
	}
	*nkeys = NKEYS;
	return 0;
}

static int test_clear(void* handle)
{
	return 0;
}

static int test_containskey(void* handle, char* key)
{
	int i;

	for (i = 0; i < NKEYS; ++i)
		if (strcmp(key, store_keys[i]) == 0)
			return 0;
	return MQTTCLIENT_PERSISTENCE_ERROR;
}


int test1(void)
{
	MQTTAsync c = NULL;
	MQTTClient_persistence persistence;
	int rc;

	printf("Starting test 1 - persistence keys with no '-'\n");
	memset(&persistence, '\0', sizeof(persistence));
	persistence.context = &persistence;
	persistence.popen = test_open;
	persistence.pclose = test_close;
	persistence.pput = test_put;
	persistence.pget = test_get;
	persistence.premove = test_remove;
	persistence.pkeys = test_keys;
	persistence.pclear = test_clear;
	persistence.pcontainskey = test_containskey;

	rc = MQTTAsync_create(&c, "tcp://localhost:1883", "issue1741", MQTTCLIENT_PERSISTENCE_USER, &persistence);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	/* the keys are read when restoring packets, commands, and queued messages */
	assert("commands restored", keys_calls >= 2, "keys were read %d times\n", keys_calls);
	MQTTAsync_destroy(&c);

	printf("%s: test 1. %d tests run, %d failures.\n", (failures == 0) ? "passed" : "failed", tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = test1();

	printf("verdict %s\n", (rc == 0) ? "pass" : "fail");
	return rc;
}
