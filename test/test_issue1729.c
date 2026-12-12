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
 * Test for issue 1729: the library allocated a new OpenSSL ex-data index each time it was
 * initialized, that is, whenever a client was created after the last one had been destroyed.
 * OpenSSL keeps an index until the process ends, so its memory use grew. The index was also
 * allocated for SSL objects, but used with SSL_CTX objects, so it could be the same as one
 * which the application had allocated for its own use with SSL_CTX objects.
 *
 * OpenSSL allocates the indexes of each type of object in sequence, so the number the library
 * has allocated is found by allocating one before and one after creating and destroying clients.
 *
 * No broker is needed. Built with MQTTAsync, or with MQTTClient if TEST_SYNC is defined.
 */

#if defined(TEST_SYNC)
#include "MQTTClient.h"
#else
#include "MQTTAsync.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <openssl/ssl.h>

#define CYCLES 100

static int failures = 0;

static void check(const char* description, int actual, int expected)
{
	printf("%s: %s, was %d, expected %d\n", (actual == expected) ? "passed" : "FAILED",
			description, actual, expected);
	if (actual != expected)
		++failures;
}

/* create and destroy the only client, so that the library is initialized and terminated */
static void create_and_destroy(void)
{
	int rc;
#if defined(TEST_SYNC)
	MQTTClient c = NULL;

	rc = MQTTClient_create(&c, "ssl://localhost:8883", "test_issue1729", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	if (rc == MQTTCLIENT_SUCCESS)
		MQTTClient_destroy(&c);
#else
	MQTTAsync c = NULL;

	rc = MQTTAsync_create(&c, "ssl://localhost:8883", "test_issue1729", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	if (rc == MQTTASYNC_SUCCESS)
		MQTTAsync_destroy(&c);
#endif
	if (rc != 0)
	{
		printf("FAILED: create returned %d\n", rc);
		exit(EXIT_FAILURE);
	}
}

static int new_ssl_index(void)
{
	return SSL_get_ex_new_index(0, "test", NULL, NULL, NULL);
}

static int new_ctx_index(void)
{
	return SSL_CTX_get_ex_new_index(0, "test", NULL, NULL, NULL);
}

int main(void)
{
	int ssl_before, ssl_after, ctx_before, ctx_first, ctx_after, i;

	ssl_before = new_ssl_index();
	ctx_before = new_ctx_index();
	if (ssl_before < 0 || ctx_before < 0)
	{
		printf("FAILED: can't allocate indexes\n");
		return EXIT_FAILURE;
	}
	create_and_destroy();
	ctx_first = new_ctx_index();
	for (i = 0; i < CYCLES; ++i)
		create_and_destroy();
	ctx_after = new_ctx_index();
	ssl_after = new_ssl_index();

	check("SSL_CTX indexes allocated by the first initialization", ctx_first - ctx_before - 1, 1);
	check("SSL_CTX indexes allocated by later initializations", ctx_after - ctx_first - 1, 0);
	check("SSL indexes allocated", ssl_after - ssl_before - 1, 0);

	printf("verdict %s\n", (failures == 0) ? "pass" : "fail");
	return (failures == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
