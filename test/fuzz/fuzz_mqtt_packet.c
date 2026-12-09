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
 * libFuzzer target for the parsers of MQTT packets received from a server.
 *
 * These are the functions MQTTPacket_Factory() calls, through its new_packets
 * table, once it has read a whole packet from the network. The input is:
 *
 *   byte 0     the MQTT version: 3 (3.1), 4 (3.1.1) or 5, taken modulo 3
 *   byte 1     the fixed header byte (packet type and flags)
 *   the rest   the variable header and payload ("remaining length" bytes)
 *
 * The same packet types are accepted as in MQTTPacket_Factory().
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "MQTTPacket.h"
#include "MQTTPacketOut.h"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	static const int versions[] = {MQTTVERSION_3_1, MQTTVERSION_3_1_1, MQTTVERSION_5};
	int MQTTVersion;
	Header header;
	size_t datalen;
	char* buf;
	void* pack = NULL;

	if (size < 2)
		return 0;
	MQTTVersion = versions[data[0] % 3];
	header.byte = data[1];
	datalen = size - 2;

	/* An exactly-sized heap copy, so that any read past the end is reported */
	if ((buf = malloc(datalen ? datalen : 1)) == NULL)
		return 0;
	memcpy(buf, &data[2], datalen);

	switch (header.bits.type)
	{
	case CONNACK:
		if ((pack = MQTTPacket_connack(MQTTVersion, header.byte, buf, datalen)) != NULL)
			MQTTPacket_freeConnack(pack);
		break;
	case PUBLISH:
		if ((pack = MQTTPacket_publish(MQTTVersion, header.byte, buf, datalen)) != NULL)
		{
			Publish* publish = pack;
			/* the payload points into the input buffer: check it is within it */
			if (publish->payloadlen > 0)
			{
				volatile char c = publish->payload[0];
				c = publish->payload[publish->payloadlen - 1];
				(void)c;
			}
			MQTTPacket_freePublish(pack);
		}
		break;
	case PUBACK:
	case PUBREC:
	case PUBREL:
	case PUBCOMP:
		if ((pack = MQTTPacket_ack(MQTTVersion, header.byte, buf, datalen)) != NULL)
			MQTTPacket_freeAck(pack);
		break;
	case SUBACK:
		if ((pack = MQTTPacket_suback(MQTTVersion, header.byte, buf, datalen)) != NULL)
			MQTTPacket_freeSuback(pack);
		break;
	case UNSUBACK:
		if ((pack = MQTTPacket_unsuback(MQTTVersion, header.byte, buf, datalen)) != NULL)
			MQTTPacket_freeUnsuback(pack);
		break;
	case DISCONNECT:
	case AUTH:
		/* only MQTT 5 servers send these */
		if (MQTTVersion >= MQTTVERSION_5 &&
				(pack = MQTTPacket_ack(MQTTVersion, header.byte, buf, datalen)) != NULL)
			MQTTPacket_freeAck(pack);
		break;
	default:
		break;
	}

	free(buf);
	return 0;
}
