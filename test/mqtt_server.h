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

#if !defined(MQTT_SERVER_H)
#define MQTT_SERVER_H

#include <stddef.h>

/**
 * @file
 * A minimal MQTT server for tests, so that they need no broker. It listens on a free
 * loopback port, and in a thread of its own accepts connections one after the other,
 * reads whole packets and passes each to a callback of the test, which answers it
 * with the send functions here, or leaves it to the default handling.
 *
 * The default handling answers CONNECT with a successful CONNACK of the MQTT version
 * of the CONNECT, PINGREQ with PINGRESP, and closes the connection on DISCONNECT. A
 * connection which doesn't start with a CONNECT, such as a WebSocket upgrade request,
 * is counted and closed, without calling the callback.
 *
 * On Windows, the test calls WSAStartup before starting a server.
 */

/** A connection to the server, valid during a callback. */
struct mqtt_server_connection;

/** A server. */
struct mqtt_server;

/** What a callback asks the server to do after it returns. */
enum mqtt_server_action
{
	MQTT_SERVER_DEFAULT = 0, /**< handle the packet as described above, if it's one which is handled */
	MQTT_SERVER_HANDLED,     /**< nothing more: the callback has handled the packet */
	MQTT_SERVER_CLOSE        /**< close the connection, and wait for the next one */
};

/**
 * Called on the server thread for each packet received.
 * @param conn the connection the packet came on
 * @param header the first byte of the packet: its type in the high 4 bits, and its flags
 * @param body the rest of the packet, after the remaining length
 * @param len the length of body
 * @param context the context given to mqtt_server_start
 * @return what the server is to do next
 */
typedef enum mqtt_server_action mqtt_server_on_packet(struct mqtt_server_connection* conn,
		int header, const unsigned char* body, size_t len, void* context);

/**
 * Start a server.
 * @param on_packet the callback for each packet, or NULL for only the default handling
 * @param context passed to the callback
 * @return the server, or NULL if it couldn't be started
 */
struct mqtt_server* mqtt_server_start(mqtt_server_on_packet* on_packet, void* context);

/**
 * Stop a server: close its connection, if it has one, end its thread and free it.
 * @param server the server, or NULL
 */
void mqtt_server_stop(struct mqtt_server* server);

/** @return the URI of the server, tcp://127.0.0.1:port */
const char* mqtt_server_uri(const struct mqtt_server* server);

/** @return the port the server listens on */
int mqtt_server_port(const struct mqtt_server* server);

/** @return the number of CONNECT packets received */
int mqtt_server_connects(const struct mqtt_server* server);

/** @return the number of connections which didn't start with a CONNECT */
int mqtt_server_other_connections(const struct mqtt_server* server);

/** @return the number of the connection, starting at 1, counting only those which started with a CONNECT */
int mqtt_server_connection_number(const struct mqtt_server_connection* conn);

/**
 * @return the MQTT version of the CONNECT of the connection: MQTTVERSION_3_1, MQTTVERSION_3_1_1
 * or MQTTVERSION_5
 */
int mqtt_server_version(const struct mqtt_server_connection* conn);

/**
 * Send bytes, which may be several packets, in one write.
 * @return 0, or -1 if they couldn't all be sent
 */
int mqtt_server_send(struct mqtt_server_connection* conn, const void* data, size_t len);

/**
 * Send a packet with the given first byte and body, encoding its remaining length.
 * @return 0, or -1 if it couldn't be sent
 */
int mqtt_server_send_packet(struct mqtt_server_connection* conn, int header, const void* body, size_t len);

/**
 * Write a packet into a buffer, so that several can be sent in one write.
 * @param buf the buffer
 * @param size the size of buf
 * @param header the first byte of the packet
 * @param body the rest of the packet, after the remaining length
 * @param len the length of body
 * @return the length of the packet written, or 0 if it doesn't fit
 */
size_t mqtt_server_write_packet(unsigned char* buf, size_t size, int header, const void* body, size_t len);

/**
 * Send a CONNACK of the MQTT version of the connection, for MQTT 5 with no properties.
 * @param session_present the session present flag
 * @param rc the return code, or for MQTT 5 the reason code
 * @return 0, or -1 if it couldn't be sent
 */
int mqtt_server_send_connack(struct mqtt_server_connection* conn, int session_present, int rc);

/**
 * Send an acknowledgement with a packet identifier: PUBACK, PUBREC, PUBREL, PUBCOMP or
 * UNSUBACK. For MQTT 5, a reason code with no properties follows the packet identifier,
 * and for UNSUBACK the reason code is for the one topic filter.
 * @param header the first byte of the packet, such as 0x40 for PUBACK or 0x62 for PUBREL
 * @param msgid the packet identifier
 * @param reason_code the reason code, for MQTT 5
 * @return 0, or -1 if it couldn't be sent
 */
int mqtt_server_send_ack(struct mqtt_server_connection* conn, int header, int msgid, int reason_code);

/**
 * Send a SUBACK for one topic filter, for MQTT 5 with no properties.
 * @param msgid the packet identifier of the SUBSCRIBE
 * @param rc the granted QoS or failure return code, or for MQTT 5 the reason code
 * @return 0, or -1 if it couldn't be sent
 */
int mqtt_server_send_suback(struct mqtt_server_connection* conn, int msgid, int rc);

/**
 * Write a PUBLISH into a buffer, for MQTT 5 with no properties.
 * @param buf the buffer
 * @param size the size of buf
 * @param version the MQTT version
 * @param header the first byte of the packet, with the QoS, DUP and RETAIN flags, such as 0x30
 * @param msgid the packet identifier, not written for QoS 0
 * @param topic the topic name
 * @param payload the payload
 * @param payloadlen the length of payload
 * @return the length of the packet written, or 0 if it doesn't fit
 */
size_t mqtt_server_write_publish(unsigned char* buf, size_t size, int version, int header, int msgid,
		const char* topic, const void* payload, size_t payloadlen);

/**
 * @return the packet identifier at the start of body, as in a SUBSCRIBE, UNSUBSCRIBE or
 * acknowledgement, or -1 if body is too short
 */
int mqtt_server_msgid(const unsigned char* body, size_t len);

#endif
