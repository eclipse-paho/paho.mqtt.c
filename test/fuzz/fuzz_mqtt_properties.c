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
 * libFuzzer target for MQTT 5 property lists, and the UTF-8 validator.
 *
 * The input is a serialized property list (a variable byte integer length followed
 * by the properties). A list that MQTTProperties_read() accepts is serialized again
 * with MQTTProperties_write() into a buffer of MQTTProperties_len() bytes, and copied
 * with MQTTProperties_copy(), to check that the three agree.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "MQTTProperties.h"
#include "utf-8.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	MQTTProperties props = MQTTProperties_initializer;
	char* buf;
	char* ptr;

	/* An exactly-sized heap copy, so that any read past the end is reported */
	if ((buf = malloc(size ? size : 1)) == NULL)
		return 0;
	memcpy(buf, data, size);

	UTF8_validate((int)size, buf);

	ptr = buf;
	if (MQTTProperties_read(&props, &ptr, buf + size) == 1)
	{
		int len = MQTTProperties_len(&props);
		char* out = malloc(len);

		if (out != NULL)
		{
			MQTTProperties copy;
			char* outptr = out;

			MQTTProperties_write(&outptr, &props);
			free(out);

			copy = MQTTProperties_copy(&props);
			MQTTProperties_free(&copy);
		}
		MQTTProperties_free(&props);
	}

	free(buf);
	return 0;
}
