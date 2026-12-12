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
 * Threads and mutexes for tests. See test_thread.h.
 */

#include "test_thread.h"

#include <stdlib.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#endif

#if !defined(_WIN32)
static pthread_mutex_t shared_mutex = PTHREAD_MUTEX_INITIALIZER;
#endif

struct test_thread
{
	void (*fn)(void* arg);
	void* arg;
#if defined(_WIN32)
	HANDLE handle;
#else
	pthread_t handle;
#endif
};

struct test_mutex
{
#if defined(_WIN32)
	CRITICAL_SECTION cs;
#else
	pthread_mutex_t m;
#endif
};

#if defined(_WIN32)
static DWORD WINAPI run(LPVOID p)
#else
static void* run(void* p)
#endif
{
	struct test_thread* t = p;

	t->fn(t->arg);
#if defined(_WIN32)
	return 0;
#else
	return NULL;
#endif
}

struct test_thread* test_thread_start(void (*fn)(void* arg), void* arg)
{
	struct test_thread* t = malloc(sizeof(*t));

	if (t == NULL)
		return NULL;
	t->fn = fn;
	t->arg = arg;
#if defined(_WIN32)
	if ((t->handle = CreateThread(NULL, 0, run, t, 0, NULL)) == NULL)
#else
	if (pthread_create(&t->handle, NULL, run, t) != 0)
#endif
	{
		free(t);
		return NULL;
	}
	return t;
}

void test_thread_join(struct test_thread* t)
{
	if (t == NULL)
		return;
#if defined(_WIN32)
	WaitForSingleObject(t->handle, INFINITE);
	CloseHandle(t->handle);
#else
	pthread_join(t->handle, NULL);
#endif
	free(t);
}

struct test_mutex* test_mutex_create(void)
{
	struct test_mutex* m = malloc(sizeof(*m));

	if (m == NULL)
		return NULL;
#if defined(_WIN32)
	InitializeCriticalSection(&m->cs);
#else
	if (pthread_mutex_init(&m->m, NULL) != 0)
	{
		free(m);
		return NULL;
	}
#endif
	return m;
}

void test_mutex_lock(struct test_mutex* m)
{
#if defined(_WIN32)
	EnterCriticalSection(&m->cs);
#else
	pthread_mutex_lock(&m->m);
#endif
}

void test_mutex_unlock(struct test_mutex* m)
{
#if defined(_WIN32)
	LeaveCriticalSection(&m->cs);
#else
	pthread_mutex_unlock(&m->m);
#endif
}

void test_mutex_destroy(struct test_mutex* m)
{
	if (m == NULL)
		return;
#if defined(_WIN32)
	DeleteCriticalSection(&m->cs);
#else
	pthread_mutex_destroy(&m->m);
#endif
	free(m);
}

/* On Windows an int is the size of a LONG, so the Interlocked functions are used */

int test_shared_get(const int* value)
{
#if defined(_WIN32)
	return (int)InterlockedCompareExchange((volatile LONG*)value, 0, 0);
#else
	int v;

	pthread_mutex_lock(&shared_mutex);
	v = *value;
	pthread_mutex_unlock(&shared_mutex);
	return v;
#endif
}

void test_shared_set(int* value, int v)
{
#if defined(_WIN32)
	InterlockedExchange((volatile LONG*)value, (LONG)v);
#else
	pthread_mutex_lock(&shared_mutex);
	*value = v;
	pthread_mutex_unlock(&shared_mutex);
#endif
}

int test_shared_add(int* value, int n)
{
#if defined(_WIN32)
	return (int)InterlockedExchangeAdd((volatile LONG*)value, (LONG)n) + n;
#else
	int v;

	pthread_mutex_lock(&shared_mutex);
	v = (*value += n);
	pthread_mutex_unlock(&shared_mutex);
	return v;
#endif
}
