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
 * Linked into the fuzz targets built with the library's heap tracking, the
 * <target>_heap binaries of .clusterfuzzlite/build.sh: the heap tracking must be
 * initialized before the library's first allocation. Creating a client does that,
 * but the targets which call the library's functions directly don't create one.
 */

#include "Heap.h"

__attribute__((constructor)) static void heap_tracking_initialize(void)
{
	Heap_initialize();
}
