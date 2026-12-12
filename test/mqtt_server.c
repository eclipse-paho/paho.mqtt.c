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
 * A minimal MQTT server for tests. See mqtt_server.h.
 */

#include "mqtt_server.h"
#include "test_thread.h"
#include "MQTTClient.h" /* MQTTVERSION_* */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
#define BAD_SOCKET INVALID_SOCKET
#define close_socket closesocket
#define SHUT_RDWR SD_BOTH
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
typedef int sock_t;
#define BAD_SOCKET (-1)
#define close_socket close
#endif

#if !defined(MSG_NOSIGNAL)
#define MSG_NOSIGNAL 0 /* Windows and macOS, where the library ignores SIGPIPE */
#endif

/* the longest packet body read: a longer packet closes the connection */
#define MAX_BODY (1024 * 1024)

struct mqtt_server
{
	mqtt_server_on_packet* on_packet;
	void* context;
	sock_t listen_fd;
	sock_t fd; /* the current connection, or BAD_SOCKET, under lock */
	char uri[32];
	int port;
	int connects;          /* under lock */
	int other_connections; /* under lock */
	int stopping;          /* under lock */
	struct test_thread* thread;
	struct test_mutex* lock;
};

struct mqtt_server_connection
{
	struct mqtt_server* server;
	sock_t fd;
	int number;
	int version;
};

static int read_bytes(sock_t fd, unsigned char* buf, size_t len)
{
	while (len > 0)
	{
		int n = (int)recv(fd, (char*)buf, (int)len, 0);

		if (n <= 0)
			return -1;
		buf += n;
		len -= (size_t)n;
	}
	return 0;
}

/* read the remaining length and body of a packet whose first byte has been read */
static int read_body(sock_t fd, unsigned char** body, size_t* size, size_t* len)
{
	size_t remaining = 0, multiplier = 1;
	unsigned char b;
	int count = 0;

	do
	{
		if (++count > 4 || read_bytes(fd, &b, 1) != 0)
			return -1;
		remaining += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	if (remaining > MAX_BODY)
		return -1;
	if (remaining > *size)
	{
		unsigned char* p = realloc(*body, remaining);

		if (p == NULL)
			return -1;
		*body = p;
		*size = remaining;
	}
	*len = remaining;
	return (remaining == 0) ? 0 : read_bytes(fd, *body, remaining);
}

/* the protocol level of a CONNECT: after the protocol name, "MQTT" or for MQTT 3.1 "MQIsdp" */
static int connect_version(const unsigned char* body, size_t len)
{
	size_t namelen;

	if (len < 2)
		return MQTTVERSION_3_1_1;
	namelen = ((size_t)body[0] << 8) | body[1];
	if (len < 2 + namelen + 1)
		return MQTTVERSION_3_1_1;
	return body[2 + namelen];
}

static enum mqtt_server_action default_action(struct mqtt_server_connection* conn, int header)
{
	static const unsigned char pingresp[] = {0xD0, 0x00};

	switch (header >> 4)
	{
	case 1: /* CONNECT */
		mqtt_server_send_connack(conn, 0, 0);
		break;
	case 12: /* PINGREQ */
		mqtt_server_send(conn, pingresp, sizeof(pingresp));
		break;
	case 14: /* DISCONNECT */
		return MQTT_SERVER_CLOSE;
	}
	return MQTT_SERVER_HANDLED;
}

static void serve(struct mqtt_server* s, sock_t fd)
{
	struct mqtt_server_connection conn;
	unsigned char* body = NULL;
	size_t size = 0, len = 0;
	unsigned char header;

	if (read_bytes(fd, &header, 1) != 0)
		return;
	if ((header >> 4) != 1) /* not a CONNECT */
	{
		test_mutex_lock(s->lock);
		s->other_connections++;
		test_mutex_unlock(s->lock);
		return;
	}
	conn.server = s;
	conn.fd = fd;
	test_mutex_lock(s->lock);
	conn.number = s->connects + 1;
	test_mutex_unlock(s->lock);
	conn.version = MQTTVERSION_3_1_1;
	do
	{
		enum mqtt_server_action action = MQTT_SERVER_DEFAULT;

		if (read_body(fd, &body, &size, &len) != 0)
			break;
		if ((header >> 4) == 1)
		{
			test_mutex_lock(s->lock);
			s->connects++;
			test_mutex_unlock(s->lock);
			conn.version = connect_version(body, len);
		}
		if (s->on_packet)
			action = s->on_packet(&conn, header, body, len, s->context);
		if (action == MQTT_SERVER_DEFAULT)
			action = default_action(&conn, header);
		if (action == MQTT_SERVER_CLOSE)
			break;
	} while (read_bytes(fd, &header, 1) == 0);
	free(body);
}

static void server_thread(void* arg)
{
	struct mqtt_server* s = arg;
	sock_t fd;

	while ((fd = accept(s->listen_fd, NULL, NULL)) != BAD_SOCKET)
	{
		int stopping;

		test_mutex_lock(s->lock);
		if (!(stopping = s->stopping))
			s->fd = fd;
		test_mutex_unlock(s->lock);
		if (stopping) /* the connection from mqtt_server_stop */
		{
			close_socket(fd);
			break;
		}
		serve(s, fd);
		test_mutex_lock(s->lock);
		s->fd = BAD_SOCKET;
		test_mutex_unlock(s->lock);
		close_socket(fd);
	}
}

struct mqtt_server* mqtt_server_start(mqtt_server_on_packet* on_packet, void* context)
{
	struct mqtt_server* s = calloc(1, sizeof(*s));
	struct sockaddr_in addr;
	socklen_t addrlen = sizeof(addr);
	int on = 1;

	if (s == NULL)
		return NULL;
	s->on_packet = on_packet;
	s->context = context;
	s->fd = s->listen_fd = BAD_SOCKET;
	if ((s->lock = test_mutex_create()) == NULL ||
			(s->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) == BAD_SOCKET)
		goto error;
	setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, (char*)&on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0; /* a free port */
	if (bind(s->listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
			listen(s->listen_fd, 5) != 0 ||
			getsockname(s->listen_fd, (struct sockaddr*)&addr, &addrlen) != 0)
		goto error;
	s->port = ntohs(addr.sin_port);
	snprintf(s->uri, sizeof(s->uri), "tcp://127.0.0.1:%d", s->port);
	if ((s->thread = test_thread_start(server_thread, s)) == NULL)
		goto error;
	return s;

error:
	if (s->listen_fd != BAD_SOCKET)
		close_socket(s->listen_fd);
	test_mutex_destroy(s->lock);
	free(s);
	return NULL;
}

void mqtt_server_stop(struct mqtt_server* s)
{
	sock_t fd;

	if (s == NULL)
		return;
	/* End the reads of a connection, and the accept the thread then waits in by connecting to the
	 * server. Closing or shutting down the listening socket doesn't end an accept on macOS, and the
	 * close can wait for the accept */
	test_mutex_lock(s->lock);
	s->stopping = 1;
	if (s->fd != BAD_SOCKET)
		shutdown(s->fd, SHUT_RDWR);
	test_mutex_unlock(s->lock);
	if ((fd = socket(AF_INET, SOCK_STREAM, 0)) != BAD_SOCKET)
	{
		struct sockaddr_in addr;

		memset(&addr, '\0', sizeof(addr));
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = htons((unsigned short)s->port);
		connect(fd, (struct sockaddr*)&addr, sizeof(addr));
	}
	test_thread_join(s->thread);
	if (fd != BAD_SOCKET)
		close_socket(fd);
	close_socket(s->listen_fd);
	test_mutex_destroy(s->lock);
	free(s);
}

const char* mqtt_server_uri(const struct mqtt_server* s)
{
	return s->uri;
}

int mqtt_server_port(const struct mqtt_server* s)
{
	return s->port;
}

int mqtt_server_connects(const struct mqtt_server* s)
{
	int count;

	test_mutex_lock(s->lock);
	count = s->connects;
	test_mutex_unlock(s->lock);
	return count;
}

int mqtt_server_other_connections(const struct mqtt_server* s)
{
	int count;

	test_mutex_lock(s->lock);
	count = s->other_connections;
	test_mutex_unlock(s->lock);
	return count;
}

int mqtt_server_connection_number(const struct mqtt_server_connection* conn)
{
	return conn->number;
}

int mqtt_server_version(const struct mqtt_server_connection* conn)
{
	return conn->version;
}

int mqtt_server_send(struct mqtt_server_connection* conn, const void* data, size_t len)
{
	const char* p = data;

	while (len > 0)
	{
		int n = (int)send(conn->fd, p, (int)len, MSG_NOSIGNAL);

		if (n <= 0)
			return -1;
		p += n;
		len -= (size_t)n;
	}
	return 0;
}

size_t mqtt_server_write_packet(unsigned char* buf, size_t size, int header, const void* body, size_t len)
{
	unsigned char vbi[4];
	size_t remaining = len, count = 0;

	do
	{
		unsigned char b = (unsigned char)(remaining % 128);

		remaining /= 128;
		if (remaining > 0)
			b |= 128;
		if (count == sizeof(vbi))
			return 0;
		vbi[count++] = b;
	} while (remaining > 0);
	if (1 + count + len > size)
		return 0;
	buf[0] = (unsigned char)header;
	memcpy(&buf[1], vbi, count);
	if (len > 0)
		memcpy(&buf[1 + count], body, len);
	return 1 + count + len;
}

int mqtt_server_send_packet(struct mqtt_server_connection* conn, int header, const void* body, size_t len)
{
	size_t size = len + 5;
	unsigned char* buf = malloc(size);
	int rc = -1;

	if (buf)
	{
		size_t n = mqtt_server_write_packet(buf, size, header, body, len);

		if (n > 0)
			rc = mqtt_server_send(conn, buf, n);
		free(buf);
	}
	return rc;
}

int mqtt_server_send_connack(struct mqtt_server_connection* conn, int session_present, int rc)
{
	unsigned char body[] = {(unsigned char)(session_present ? 1 : 0), (unsigned char)rc, 0x00};

	return mqtt_server_send_packet(conn, 0x20, body, (conn->version >= MQTTVERSION_5) ? 3 : 2);
}

int mqtt_server_send_ack(struct mqtt_server_connection* conn, int header, int msgid, int reason_code)
{
	unsigned char body[] = {(unsigned char)(msgid >> 8), (unsigned char)msgid, (unsigned char)reason_code, 0x00};

	if (conn->version < MQTTVERSION_5)
		return mqtt_server_send_packet(conn, header, body, 2);
	if ((header >> 4) == 11) /* UNSUBACK: the properties come before the reason codes */
	{
		body[2] = 0x00;
		body[3] = (unsigned char)reason_code;
	}
	return mqtt_server_send_packet(conn, header, body, 4);
}

int mqtt_server_send_suback(struct mqtt_server_connection* conn, int msgid, int rc)
{
	unsigned char body[] = {(unsigned char)(msgid >> 8), (unsigned char)msgid, 0x00, (unsigned char)rc};

	if (conn->version >= MQTTVERSION_5)
		return mqtt_server_send_packet(conn, 0x90, body, 4);
	body[2] = (unsigned char)rc;
	return mqtt_server_send_packet(conn, 0x90, body, 3);
}

size_t mqtt_server_write_publish(unsigned char* buf, size_t size, int version, int header, int msgid,
		const char* topic, const void* payload, size_t payloadlen)
{
	size_t topiclen = strlen(topic);
	size_t len = 2 + topiclen + (((header >> 1) & 3) ? 2 : 0) + ((version >= MQTTVERSION_5) ? 1 : 0) + payloadlen;
	unsigned char* body = malloc(len);
	size_t pos = 0, n = 0;

	if (body == NULL)
		return 0;
	body[pos++] = (unsigned char)(topiclen >> 8);
	body[pos++] = (unsigned char)topiclen;
	memcpy(&body[pos], topic, topiclen);
	pos += topiclen;
	if ((header >> 1) & 3) /* QoS 1 or 2 */
	{
		body[pos++] = (unsigned char)(msgid >> 8);
		body[pos++] = (unsigned char)msgid;
	}
	if (version >= MQTTVERSION_5)
		body[pos++] = 0x00; /* no properties */
	if (payloadlen > 0)
		memcpy(&body[pos], payload, payloadlen);
	n = mqtt_server_write_packet(buf, size, header, body, len);
	free(body);
	return n;
}

int mqtt_server_msgid(const unsigned char* body, size_t len)
{
	return (len < 2) ? -1 : (body[0] << 8) | body[1];
}
