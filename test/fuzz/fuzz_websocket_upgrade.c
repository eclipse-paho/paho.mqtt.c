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
 * libFuzzer target for the server's response to the WebSocket upgrade request:
 * WebSocket_upgrade, which checks the HTTP status, the Connection header and the
 * Sec-WebSocket-Accept header.
 * Input: the bytes the server sends in response to the upgrade request. They're
 * written to one end of a socket pair, which is then shut down for writing, and
 * the other end is read as a connection whose upgrade request used the example
 * key of RFC 6455, so that a valid response can be in the corpus.
 * The socket layer and the WebSocket state are global, so they're set up for each
 * input and terminated after it, as when the last client is destroyed.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "Heap.h" /* the key is freed by the library, so it's allocated by its malloc */
#include "Socket.h"
#include "SocketBuffer.h"
#include "WebSocket.h"

/* in Socket.c, but not in Socket.h: frees the buffers of an unfinished write */
int Socket_abortWrite(SOCKET socket);

/* the most data used from an input: WebSocket_upgrade reads at most 12 + 1024 bytes */
#define FUZZ_MAX_INPUT 4096
/* the Sec-WebSocket-Key of the example in RFC 6455 section 1.3 */
#define WEBSOCKET_KEY "dGhlIHNhbXBsZSBub25jZQ=="

int LLVMFuzzerInitialize(int* argc, char*** argv)
{
	signal(SIGPIPE, SIG_IGN);
	return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	networkHandles net;
	ssize_t written = 0;
	int sv[2];

	if (size > FUZZ_MAX_INPUT)
		size = FUZZ_MAX_INPUT;
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0)
		return 0;
	fcntl(sv[1], F_SETFL, fcntl(sv[1], F_GETFL) | O_NONBLOCK);
	while ((size_t)written < size)
	{
		ssize_t rc = write(sv[1], data + written, size - written);

		if (rc <= 0)
			break;
		written += rc;
	}
	shutdown(sv[1], SHUT_WR); /* so that reading ends at the end of the data */
	fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);

	Socket_outInitialize();
	memset(&net, '\0', sizeof(net));
	net.socket = sv[0];
	/* as WebSocket_connect leaves it, after sending the upgrade request */
	if ((net.websocket_key = malloc(sizeof(WEBSOCKET_KEY))) != NULL)
	{
		memcpy(net.websocket_key, WEBSOCKET_KEY, sizeof(WEBSOCKET_KEY));
		WebSocket_upgrade(&net);
	}

	/* close the connection as a client does, and clear the global state: WebSocket_close
	   frees the connection's state even when the upgrade failed, and sends a close frame
	   only when it succeeded; WebSocket_terminate also terminates the socket layer */
	WebSocket_close(&net, WebSocket_CLOSE_NORMAL, NULL);
	if (net.websocket_key)
	{
		free(net.websocket_key);
		net.websocket_key = NULL;
	}
	/* as Socket_close does, which can't be used as the socket isn't in the socket list */
	Socket_abortWrite(sv[0]);
	SocketBuffer_cleanup(sv[0]);
	WebSocket_terminate();
	close(sv[0]);
	close(sv[1]);
	return 0;
}
