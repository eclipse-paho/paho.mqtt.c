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
 * An HTTP proxy for tests. See http_proxy.h.
 */

#include "http_proxy.h"
#include "test_thread.h"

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

struct http_proxy
{
	int status;
	sock_t listen_fd;
	sock_t fd; /* the current connection, or BAD_SOCKET, under lock */
	int port;
	char* requests[HTTP_PROXY_MAX_REQUESTS]; /* under lock */
	int request_count;                       /* under lock */
	int mqtt_connects;                       /* under lock */
	int stopping;                            /* under lock */
	struct test_thread* thread;
	struct test_mutex* lock;
};

/* read an HTTP request, after its first byte, up to the empty line which ends its headers */
static int read_request(sock_t fd, char* request, size_t size)
{
	size_t len = 1;

	while (len < 4 || memcmp(&request[len - 4], "\r\n\r\n", 4) != 0)
	{
		if (len == size - 1 || recv(fd, &request[len], 1, 0) != 1)
			return -1;
		++len;
	}
	request[len] = '\0';
	return 0;
}

static const char* reason(int status)
{
	switch (status)
	{
	case 200: return "Connection established";
	case 403: return "Forbidden";
	case 404: return "Not Found";
	case 407: return "Proxy Authentication Required";
	case 502: return "Bad Gateway";
	}
	return "Status";
}

static void serve(struct http_proxy* p, sock_t fd)
{
	char* request = malloc(HTTP_PROXY_REQUEST_SIZE);
	char response[64];
	int len;

	if (request == NULL || recv(fd, request, 1, 0) != 1)
		goto exit;
	if (request[0] == 0x10) /* an MQTT CONNECT packet: not for the proxy */
	{
		test_mutex_lock(p->lock);
		p->mqtt_connects++;
		test_mutex_unlock(p->lock);
		goto exit;
	}
	if (read_request(fd, request, HTTP_PROXY_REQUEST_SIZE) != 0)
		goto exit;
	test_mutex_lock(p->lock);
	if (p->request_count < HTTP_PROXY_MAX_REQUESTS)
	{
		p->requests[p->request_count++] = request;
		request = NULL;
	}
	test_mutex_unlock(p->lock);
	len = snprintf(response, sizeof(response), "HTTP/1.1 %d %s\r\n\r\n", p->status, reason(p->status));
	send(fd, response, len, MSG_NOSIGNAL);
exit:
	free(request);
}

static void proxy_thread(void* arg)
{
	struct http_proxy* p = arg;
	sock_t fd;

	while ((fd = accept(p->listen_fd, NULL, NULL)) != BAD_SOCKET)
	{
		int stopping;

		test_mutex_lock(p->lock);
		if (!(stopping = p->stopping))
			p->fd = fd;
		test_mutex_unlock(p->lock);
		if (stopping) /* the connection from http_proxy_stop */
		{
			close_socket(fd);
			break;
		}
		serve(p, fd);
		test_mutex_lock(p->lock);
		p->fd = BAD_SOCKET;
		test_mutex_unlock(p->lock);
		close_socket(fd);
	}
}

struct http_proxy* http_proxy_start(int status)
{
	struct http_proxy* p = calloc(1, sizeof(*p));
	struct sockaddr_in addr;
	socklen_t addrlen = sizeof(addr);
	int on = 1;

	if (p == NULL)
		return NULL;
	p->status = status;
	p->fd = p->listen_fd = BAD_SOCKET;
	if ((p->lock = test_mutex_create()) == NULL ||
			(p->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) == BAD_SOCKET)
		goto error;
	setsockopt(p->listen_fd, SOL_SOCKET, SO_REUSEADDR, (char*)&on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0; /* a free port */
	if (bind(p->listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
			listen(p->listen_fd, 5) != 0 ||
			getsockname(p->listen_fd, (struct sockaddr*)&addr, &addrlen) != 0)
		goto error;
	p->port = ntohs(addr.sin_port);
	if ((p->thread = test_thread_start(proxy_thread, p)) == NULL)
		goto error;
	return p;

error:
	if (p->listen_fd != BAD_SOCKET)
		close_socket(p->listen_fd);
	test_mutex_destroy(p->lock);
	free(p);
	return NULL;
}

void http_proxy_stop(struct http_proxy* p)
{
	sock_t fd;
	int i;

	if (p == NULL)
		return;
	/* End the reads of a connection, and the accept the thread then waits in by connecting to the
	 * proxy. Closing or shutting down the listening socket doesn't end an accept on macOS, and the
	 * close can wait for the accept */
	test_mutex_lock(p->lock);
	p->stopping = 1;
	if (p->fd != BAD_SOCKET)
		shutdown(p->fd, SHUT_RDWR);
	test_mutex_unlock(p->lock);
	if ((fd = socket(AF_INET, SOCK_STREAM, 0)) != BAD_SOCKET)
	{
		struct sockaddr_in addr;

		memset(&addr, '\0', sizeof(addr));
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = htons((unsigned short)p->port);
		connect(fd, (struct sockaddr*)&addr, sizeof(addr));
	}
	test_thread_join(p->thread);
	if (fd != BAD_SOCKET)
		close_socket(fd);
	close_socket(p->listen_fd);
	test_mutex_destroy(p->lock);
	for (i = 0; i < p->request_count; ++i)
		free(p->requests[i]);
	free(p);
}

int http_proxy_port(const struct http_proxy* p)
{
	return p->port;
}

int http_proxy_requests(const struct http_proxy* p)
{
	int count;

	test_mutex_lock(p->lock);
	count = p->request_count;
	test_mutex_unlock(p->lock);
	return count;
}

const char* http_proxy_request(const struct http_proxy* p, int i)
{
	const char* request = NULL;

	test_mutex_lock(p->lock);
	if (i >= 0 && i < p->request_count)
		request = p->requests[i];
	test_mutex_unlock(p->lock);
	return request;
}

int http_proxy_mqtt_connects(const struct http_proxy* p)
{
	int count;

	test_mutex_lock(p->lock);
	count = p->mqtt_connects;
	test_mutex_unlock(p->lock);
	return count;
}
