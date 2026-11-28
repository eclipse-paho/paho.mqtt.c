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

#if !defined(MEM_PERSISTENCE_H)
#define MEM_PERSISTENCE_H

#include "MQTTClientPersistence.h"
#include <stddef.h>

/**
 * @file
 * A user persistence for tests, which keeps the data in memory, so that it survives
 * the client being destroyed and recreated, and leaves nothing on disk. It is locked,
 * so its callbacks can be called on library threads.
 */

int mem_persistence_init(void* (*alloc)(size_t));
void mem_persistence_get(MQTTClient_persistence* persistence);
void mem_persistence_clear(void);
int mem_persistence_count(const char* prefix);
int mem_persistence_put(const char* key, int bufcount, char* buffers[], int buflens[]);

#endif
