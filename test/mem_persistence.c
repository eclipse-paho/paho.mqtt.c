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
 * A user persistence for tests, which keeps the data in memory. See mem_persistence.h.
 */

#include "mem_persistence.h"
#include "Thread.h"
#include <stdlib.h>
#include <string.h>

#define STORE_SIZE 128

struct store_entry
{
	char* key;
	char* data;
	int len;
};

static struct
{
	struct store_entry entries[STORE_SIZE];
	mutex_type lock;
	/* allocates the buffers returned by get and keys, which the library frees:
	 * MQTTClient_malloc or MQTTAsync_malloc, which work whether or not the library
	 * tracks its heap */
	void* (*alloc)(size_t);
} store;

static struct store_entry* store_find(const char* key)
{
	int i;

	for (i = 0; i < STORE_SIZE; ++i)
		if (store.entries[i].key && strcmp(store.entries[i].key, key) == 0)
			return &store.entries[i];
	return NULL;
}

static void store_remove_entry(struct store_entry* e)
{
	free(e->key);
	free(e->data);
	e->key = NULL;
	e->data = NULL;
	e->len = 0;
}

static int pers_open(void** handle, const char* clientID, const char* serverURI, void* context)
{
	*handle = context;
	return 0;
}

static int pers_close(void* handle)
{
	return 0;
}

static int pers_put(void* handle, char* key, int bufcount, char* buffers[], int buflens[])
{
	return mem_persistence_put(key, bufcount, buffers, buflens);
}

static int pers_get(void* handle, char* key, char** buffer, int* buflen)
{
	const struct store_entry* e;
	int rc = MQTTCLIENT_PERSISTENCE_ERROR;

	Paho_thread_lock_mutex(store.lock);
	if ((e = store_find(key)) != NULL && (*buffer = store.alloc(e->len > 0 ? e->len : 1)) != NULL)
	{
		memcpy(*buffer, e->data, e->len);
		*buflen = e->len;
		rc = 0;
	}
	Paho_thread_unlock_mutex(store.lock);
	return rc;
}

static int pers_remove(void* handle, char* key)
{
	struct store_entry* e;

	Paho_thread_lock_mutex(store.lock);
	if ((e = store_find(key)) != NULL)
		store_remove_entry(e);
	Paho_thread_unlock_mutex(store.lock);
	return 0;
}

static int pers_keys(void* handle, char*** keys, int* nkeys)
{
	int rc = 0;
	int i, count = 0;

	*keys = NULL;
	*nkeys = 0;
	Paho_thread_lock_mutex(store.lock);
	for (i = 0; i < STORE_SIZE; ++i)
		if (store.entries[i].key)
			++count;
	if (count > 0 && (*keys = store.alloc(count * sizeof(char*))) == NULL)
		rc = MQTTCLIENT_PERSISTENCE_ERROR;
	for (i = 0; rc == 0 && count > 0 && i < STORE_SIZE; ++i)
	{
		if (store.entries[i].key)
		{
			size_t keylen = strlen(store.entries[i].key) + 1; /* stored by put, so null terminated */
			char* key = store.alloc(keylen);

			if (key == NULL)
				rc = MQTTCLIENT_PERSISTENCE_ERROR;
			else
			{
				memcpy(key, store.entries[i].key, keylen);
				(*keys)[(*nkeys)++] = key;
			}
		}
	}
	Paho_thread_unlock_mutex(store.lock);
	return rc;
}

static int pers_clear(void* handle)
{
	mem_persistence_clear();
	return 0;
}

static int pers_containskey(void* handle, char* key)
{
	int rc;

	Paho_thread_lock_mutex(store.lock);
	rc = store_find(key) ? 0 : MQTTCLIENT_PERSISTENCE_ERROR;
	Paho_thread_unlock_mutex(store.lock);
	return rc;
}

/**
 * Initialize the store, once before it is used.
 * @param alloc MQTTClient_malloc or MQTTAsync_malloc, for the buffers which the
 * library frees
 * @return 0, or -1 if the lock can't be created
 */
int mem_persistence_init(void* (*alloc)(size_t))
{
	int rc = 0;

	store.alloc = alloc;
	if ((store.lock = Paho_thread_create_mutex(&rc)) == NULL)
		return -1;
	return rc == 0 ? 0 : -1;
}

/**
 * Set the callbacks of a user persistence which uses the store.
 */
void mem_persistence_get(MQTTClient_persistence* persistence)
{
	persistence->context = &store;
	persistence->popen = pers_open;
	persistence->pclose = pers_close;
	persistence->pput = pers_put;
	persistence->pget = pers_get;
	persistence->premove = pers_remove;
	persistence->pkeys = pers_keys;
	persistence->pclear = pers_clear;
	persistence->pcontainskey = pers_containskey;
}

/**
 * Remove every entry from the store.
 */
void mem_persistence_clear(void)
{
	int i;

	Paho_thread_lock_mutex(store.lock);
	for (i = 0; i < STORE_SIZE; ++i)
		if (store.entries[i].key)
			store_remove_entry(&store.entries[i]);
	Paho_thread_unlock_mutex(store.lock);
}

/**
 * The number of entries whose key starts with a prefix, such as "q-" for the
 * persisted message queue.
 */
int mem_persistence_count(const char* prefix)
{
	size_t len = strlen(prefix);
	int i, count = 0;

	Paho_thread_lock_mutex(store.lock);
	for (i = 0; i < STORE_SIZE; ++i)
		if (store.entries[i].key && strncmp(store.entries[i].key, prefix, len) == 0)
			++count;
	Paho_thread_unlock_mutex(store.lock);
	return count;
}

/**
 * Store the concatenated buffers under a key, as the library does, or a test which
 * puts entries of its own.
 * @return 0, or MQTTCLIENT_PERSISTENCE_ERROR if the store is full or memory can't be
 * allocated
 */
int mem_persistence_put(const char* key, int bufcount, char* buffers[], int buflens[])
{
	struct store_entry* e;
	size_t keylen = strlen(key) + 1;
	int rc = MQTTCLIENT_PERSISTENCE_ERROR;
	int i, len = 0;
	char* ptr = NULL;

	Paho_thread_lock_mutex(store.lock);
	if ((e = store_find(key)) != NULL)
		store_remove_entry(e);
	else
	{
		for (i = 0; i < STORE_SIZE && e == NULL; ++i)
			if (store.entries[i].key == NULL)
				e = &store.entries[i];
		if (e == NULL)
			goto exit;
	}

	for (i = 0; i < bufcount; ++i)
		len += buflens[i];
	e->key = malloc(keylen);
	e->data = malloc(len > 0 ? len : 1);
	if (e->key == NULL || e->data == NULL)
	{
		store_remove_entry(e);
		goto exit;
	}
	memcpy(e->key, key, keylen);
	ptr = e->data;
	for (i = 0; i < bufcount; ++i)
	{
		memcpy(ptr, buffers[i], buflens[i]);
		ptr += buflens[i];
	}
	e->len = len;
	rc = 0;
exit:
	Paho_thread_unlock_mutex(store.lock);
	return rc;
}
