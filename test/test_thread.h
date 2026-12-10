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

#if !defined(TEST_THREAD_H)
#define TEST_THREAD_H

/**
 * @file
 * Threads and mutexes for tests, on POSIX and Windows. Unlike those of the library's
 * Thread.h, whose threads are detached, a thread here is waited for with
 * test_thread_join, so that a test can be sure that it has ended.
 */

/** A thread. */
struct test_thread;

/** A mutex. */
struct test_mutex;

/**
 * Start a thread.
 * @param fn the function the thread runs
 * @param arg passed to fn
 * @return the thread, or NULL if it couldn't be started
 */
struct test_thread* test_thread_start(void (*fn)(void* arg), void* arg);

/**
 * Wait for a thread to end, and free it.
 * @param thread the thread, or NULL
 */
void test_thread_join(struct test_thread* thread);

/** @return a mutex, or NULL if it couldn't be created */
struct test_mutex* test_mutex_create(void);

void test_mutex_lock(struct test_mutex* mutex);
void test_mutex_unlock(struct test_mutex* mutex);

/** @param mutex the mutex, or NULL */
void test_mutex_destroy(struct test_mutex* mutex);

/*
 * An int shared between threads, such as a flag or a counter which a callback sets and
 * the test waits for, is read and written with these, so that each thread sees what the
 * others wrote: volatile isn't enough for that.
 */

/** @return the value of an int shared between threads */
int test_shared_get(const int* value);

/** Set an int shared between threads. */
void test_shared_set(int* value, int v);

/**
 * Add to an int shared between threads.
 * @return the new value
 */
int test_shared_add(int* value, int n);

#endif
