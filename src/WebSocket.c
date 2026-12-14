/*******************************************************************************
 * Copyright (c) 2018, 2026 Wind River Systems, Inc., Ian Craggs and others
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
 *    Keith Holman - initial implementation and documentation
 *    Ian Craggs - use memory tracking
 *    Ian Craggs - fix for one MQTT packet spread over >1 ws frame
 *    Sven Gambel - move WebSocket proxy support to generic proxy support
 *    Ian Craggs - free the HTTP headers buffer when the handshake buffer can't be allocated - issue #1683
 *    Ian Craggs - handle received control frames on their own, and keep the received frames of each
 *                 connection apart
 *    Ian Craggs - refuse websocket frames and messages longer than the largest MQTT packet
 *******************************************************************************/

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "WebSocket.h"

#include "Base64.h"
#include "Log.h"
#if defined(OPENSSL) && OPENSSL_VERSION_NUMBER >= 0x030000000
#include "openssl/evp.h"
#else
#include "SHA1.h"
#endif
#include "LinkedList.h"
#include "MQTTProtocolOut.h"
#include "SocketBuffer.h"
#include "StackTrace.h"

#if defined(__linux__)
#  include <endian.h>
#elif defined(__APPLE__)
#  include <libkern/OSByteOrder.h>
#  define htobe16(x) OSSwapHostToBigInt16(x)
#  define htobe32(x) OSSwapHostToBigInt32(x)
#  define htobe64(x) OSSwapHostToBigInt64(x)
#  define be16toh(x) OSSwapBigToHostInt16(x)
#  define be32toh(x) OSSwapBigToHostInt32(x)
#  define be64toh(x) OSSwapBigToHostInt64(x)
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
#  include <sys/endian.h>
#elif defined(_WIN32)
#  pragma comment(lib, "rpcrt4.lib")
#  include <rpc.h>
#  if !(defined(__MINGW32__))
#    define strncasecmp(s1,s2,c) _strnicmp(s1,s2,c)
#  endif
#  if defined(__MINGW32__)
#    define htonll __builtin_bswap64
#    define ntohll __builtin_bswap64
#  else
#    define htonll(x) _byteswap_uint64(x)
#    define ntohll(x) _byteswap_uint64(x)
#  endif

#  if BYTE_ORDER == LITTLE_ENDIAN
#    define htobe16(x)   htons(x)
#    define htobe32(x)   htonl(x)
#    define htobe64(x)   htonll(x)
#    define be16toh(x)   ntohs(x)
#    define be32toh(x)   ntohl(x)
#    define be64toh(x)   ntohll(x)
#  elif BYTE_ORDER == BIG_ENDIAN
#    define htobe16(x)   (x)
#    define htobe32(x)   (x)
#    define htobe64(x)   (x)
#    define be16toh(x)   (x)
#    define be32toh(x)   (x)
#    define be64toh(x)   (x)
#  else
#    error "unknown endian"
#  endif
   /* For Microsoft Visual Studio < 2015 */
#  if defined(_MSC_VER) && _MSC_VER < 1900
#    define snprintf _snprintf
#  endif
#endif

#if defined(OPENSSL)
#include "SSLSocket.h"
#include <openssl/rand.h>
#endif /* defined(OPENSSL) */
#include "Socket.h"

#define HTTP_PROTOCOL(x) x ? "https" : "http"

#if !(defined(_WIN32))
#if defined(USE_LIBUUID)
#include <uuid/uuid.h>
#else /* if defined(USE_LIBUUID) */
#include <limits.h>
#include <stdlib.h>
#include <time.h>

/** @brief raw uuid type */
typedef unsigned char uuid_t[16];

/**
 * @brief generates a uuid, compatible with RFC 4122, version 4 (random)
 * @note Uses a very insecure algorithm but no external dependencies
 */
static void uuid_generate( uuid_t out )
{
#if defined(OPENSSL)
	int rc = RAND_bytes( out, sizeof(uuid_t));
	if ( !rc )
#endif /* defined (OPENSSL) */
	{
		/* very insecure, but generates a random uuid */
		int i;
		srand(time(NULL));
		for ( i = 0; i < 16; ++i )
			out[i] = (unsigned char)(rand() % UCHAR_MAX);
		out[6] = (out[6] & 0x0f) | 0x40;
		out[8] = (out[8] & 0x3F) | 0x80;
	}
}

/** @brief converts a uuid to a string */
#if 0
static void uuid_unparse( uuid_t uu, char *out )
{
	int i;
	for ( i = 0; i < 16; ++i )
	{
		if ( i == 4 || i == 6 || i == 8 || i == 10 )
		{
			*out = '-';
			++out;
		}
		out += sprintf( out, "%02x", uu[i] );
	}
	*out = '\0';
}
#endif
#endif /* else if defined(USE_LIBUUID) */
#endif /* if !(defined(_WIN32)) */

#include "Heap.h"

/** raw websocket frame data */
struct ws_frame
{
	size_t len; /**< length of frame */
	size_t pos; /**< current position within the buffer */
};

/**
 * The websocket data received on one connection, and not yet processed.  Each connection
 * has its own, so that data received from one server can never be read on, or sent to,
 * another connection.
 */
struct ws_receive_state
{
	List* in_frames; /**< the data of the websocket messages received, to be processed */
	struct ws_frame* last_frame; /**< the frame whose data WebSocket_getdata last returned */
	char* frame_buffer; /**< the raw data of the websocket frame being read */
	size_t frame_buffer_len; /**< the size of frame_buffer */
	size_t frame_buffer_index; /**< the position in frame_buffer of the next data to return */
	size_t frame_buffer_data_len; /**< the amount of data in frame_buffer */
};

/** The largest payload of a control frame (RFC 6455 section 5.5) */
#define WS_CONTROL_FRAME_MAX 125u

/**
 * The largest websocket frame, or message not yet processed, which is accepted: the largest
 * MQTT packet, of 1 byte of fixed header, 4 bytes of remaining length and 268,435,455 bytes.
 * The whole frame is read into memory, so a longer length is refused, before any memory is
 * allocated for it.
 */
#define WS_MAX_DATA_LENGTH 268435460u

/** Largest HTTP upgrade response header block accepted from the server */
#define WS_HTTP_RESPONSE_MAX 8192u

/* static function declarations */
static const char *WebSocket_strcasefind(
	const char *buf, const char *str, size_t len);

static char *WebSocket_getRawSocketData(
	networkHandles *net, size_t bytes, size_t* actual_len, int* rc);

static void WebSocket_rewindData(networkHandles *net);

static void WebSocket_pong(
	networkHandles *net, char *app_data, size_t app_data_len);

static int WebSocket_receiveFrame(networkHandles *net, size_t *actual_len);

static struct ws_receive_state* WebSocket_getState(networkHandles *net);

static struct ws_frame* WebSocket_firstFrame(networkHandles *net);


/**
 * Gets the receive state of a connection, creating it if it doesn't exist yet
 * @param net the network connection
 * @return the receive state, or NULL if it couldn't be allocated
 */
static struct ws_receive_state* WebSocket_getState(networkHandles *net)
{
	if (net->ws_state == NULL)
	{
		struct ws_receive_state* state = NULL;

		if ((state = malloc(sizeof(struct ws_receive_state))) == NULL)
			return NULL;
		memset(state, '\0', sizeof(struct ws_receive_state));
		if ((state->in_frames = ListInitialize()) == NULL)
		{
			free(state);
			return NULL;
		}
		net->ws_state = state;
	}
	return net->ws_state;
}


/**
 * Gets the first websocket frame received on a connection and not yet processed
 * @param net the network connection
 * @return the frame, or NULL if there is none
 */
static struct ws_frame* WebSocket_firstFrame(networkHandles *net)
{
	struct ws_frame* frame = NULL;

	if (net->ws_state && net->ws_state->in_frames->first)
		frame = net->ws_state->in_frames->first->content;
	return frame;
}


/**
 * Frees the websocket data received on a connection and not yet processed
 * @param net the network connection
 */
void WebSocket_freeState(networkHandles *net)
{
	struct ws_receive_state* state = net->ws_state;

	FUNC_ENTRY;
	if (state)
	{
		struct ws_frame* f = NULL;

		while ((f = ListDetachHead(state->in_frames)) != NULL)
			free(f);
		ListFree(state->in_frames);
		if (state->last_frame)
			free(state->last_frame);
		if (state->frame_buffer)
			free(state->frame_buffer);
		free(state);
		net->ws_state = NULL;
	}
	FUNC_EXIT;
}


/**
 * calculates the amount of data required for the websocket header
 *
 * this function is used to calculate how much offset is required before calling
 * @p WebSocket_putdatas, as that function will write data before the passed in
 * buffer
 *
 * @param[in,out]  net                 network connection
 * @param[in]      mask_data           whether to mask the data
 * @param[in]      data_len            amount of data in the payload
 *
 * @return the size in bytes of the websocket header required
 *
 * @see WebSocket_putdatas
 */
size_t WebSocket_calculateFrameHeaderSize(networkHandles *net, int mask_data, size_t data_len)
{
	int ret = 0;
	if ( net && net->websocket )
	{
		if ( data_len < 126u)
			ret = 2; /* header 2 bytes */
		else if ( data_len < 65536u )
			ret = 4; /* for extra 2-bytes for payload length */
		else if ( data_len < 0xFFFFFFFFFFFFFFFF )
			ret = 10; /* for extra 8-bytes for payload length */
		if ( mask_data & 0x1 )
			ret += sizeof(uint32_t); /* for mask */
	}
	return ret;
}


/**
 * @brief builds a websocket frame for data transmission
 *
 * writes a websocket header followed by a copy of the data in the passed in
 * buffers, masked if required, into a newly allocated buffer.  The passed in
 * buffers are not changed, so they can be sent again, or persisted, after an
 * incomplete write (#1592).
 *
 * @param[in]      net                 network connection
 * @param[in]      opcode              websocket opcode for the packet
 * @param[in]      mask_data           whether to mask the data
 * @param[in]      buf0                first buffer, may be NULL
 * @param[in]      buf0len             size of first buffer
 * @param[in]      bufs                the rest of the buffers
 *
 * @return the frame, which the caller must free, or NULL wsbuf0 if out of memory
 */
struct frameData {
	char* wsbuf0;
	size_t wsbuf0len;
};

static struct frameData WebSocket_buildFrame(networkHandles* net, int opcode, int mask_data,
	char* buf0, size_t buf0len, PacketBuffers* bufs)
{
	int buf_len = 0u;
	struct frameData rc;

	FUNC_ENTRY;
	memset(&rc, '\0', sizeof(rc));
	if ( net->websocket )
	{
		size_t ws_header_size = 0u;
		size_t data_len = 0L;
		size_t pos = 0u;
		uint8_t mask[4] = {0u, 0u, 0u, 0u};
		int i;

		/* Calculate total length of MQTT buffers */
		data_len = buf0len;
		for (i = 0; i < bufs->count; ++i)
			data_len += bufs->buflens[i];

		/* add space for websocket frame header */
		ws_header_size = WebSocket_calculateFrameHeaderSize(net, mask_data, data_len);
		rc.wsbuf0len = ws_header_size + data_len;
		rc.wsbuf0 = malloc(rc.wsbuf0len);
		if (rc.wsbuf0 == NULL)
		{
			rc.wsbuf0len = 0;
			goto exit;
		}

		/* 1st byte */
		rc.wsbuf0[buf_len] = (char)(1 << 7); /* final flag */
		/* 3 bits reserved for negotiation of protocol */
		rc.wsbuf0[buf_len] |= (char)(opcode & 0x0F); /* op code */
		++buf_len;

		/* 2nd byte */
		rc.wsbuf0[buf_len] = (char)((mask_data & 0x1) << 7); /* masking bit */

		/* payload length */
		if ( data_len < 126u )
			rc.wsbuf0[buf_len++] |= data_len & 0x7F;

		/* 3rd byte & 4th bytes - extended payload length */
		else if ( data_len < 65536u )
		{
			uint16_t len = htobe16((uint16_t)data_len);
			rc.wsbuf0[buf_len++] |= (126u & 0x7F);
			memcpy( &rc.wsbuf0[buf_len], &len, 2u );
			buf_len += 2;
		}
		else
		{
			uint64_t len = htobe64((uint64_t)data_len);
			rc.wsbuf0[buf_len++] |= (127u & 0x7F);
			memcpy( &rc.wsbuf0[buf_len], &len, 8 );
			buf_len += 8;
		}

		if (mask_data)
		{
			/* generate mask, since we are a client */
#if defined(OPENSSL)
			RAND_bytes(&mask[0], sizeof(mask));
#else /* if defined(OPENSSL) */
			mask[0] = (rand() % UINT8_MAX);
			mask[1] = (rand() % UINT8_MAX);
			mask[2] = (rand() % UINT8_MAX);
			mask[3] = (rand() % UINT8_MAX);
#endif /* else if defined(OPENSSL) */

			/* copy masking key into ws header */
			memcpy( &rc.wsbuf0[buf_len], &mask, sizeof(uint32_t));
			buf_len += sizeof(uint32_t);
		}

		/* copy the data after the header */
		pos = ws_header_size;
		if (buf0 && buf0len > 0)
		{
			memcpy(&rc.wsbuf0[pos], buf0, buf0len);
			pos += buf0len;
		}
		for (i = 0; i < bufs->count; ++i)
		{
			if (bufs->buffers[i] && bufs->buflens[i] > 0)
			{
				memcpy(&rc.wsbuf0[pos], bufs->buffers[i], bufs->buflens[i]);
				pos += bufs->buflens[i];
			}
		}

		/* mask the copied data */
		if (mask_data)
		{
			for (pos = 0u; pos < data_len; ++pos)
				rc.wsbuf0[ws_header_size + pos] ^= mask[pos % 4];
		}
	}
exit:
	FUNC_EXIT_RC(buf_len);
	return rc;
}


/**
 * sends out a websocket request on the given uri
 *
 * @param[in]      net                 network connection
 * @param[in]      ssl                 ssl flag
 * @param[in]      uri                 uri to connect to
 *
 * @retval SOCKET_ERROR                on failure
 * @retval 1                           on success
 *
 * @see WebSocket_upgrade
 */
int WebSocket_connect( networkHandles *net, int ssl, const char *uri)
{
	int rc;
	char *buf = NULL;
	char *headers_buf = NULL;
	const MQTTClient_nameValue *headers = net->httpHeaders;
	int i, buf_len = 0;
	int headers_buf_len = 0;
	size_t hostname_len;
	int port = 80;
	const int default_port = ssl ? WSS_DEFAULT_PORT : WS_DEFAULT_PORT;
	char port_buf[16] = ""; /* ":" and the port, or empty for the default port */
	const char *topic = NULL;
#if defined(_WIN32)
	UUID uuid;
#else /* if defined(_WIN32) */
	uuid_t uuid;
#endif /* else if defined(_WIN32) */

	FUNC_ENTRY;
	/* Generate UUID */
	if (net->websocket_key == NULL)
		net->websocket_key = malloc(25u);
	else
	{
		void* newPtr = realloc(net->websocket_key, 25u);
		if (newPtr == NULL)
		{
			free(net->websocket_key);
			net->websocket_key = NULL;
		}
		else
		{
			net->websocket_key = newPtr;
		}
	}
	if (net->websocket_key == NULL)
	{
		rc = PAHO_MEMORY_ERROR;
		goto exit;
	}
#if defined(_WIN32)
	ZeroMemory( &uuid, sizeof(UUID) );
	UuidCreate( &uuid );
	Base64_encode( net->websocket_key, 25u, (const b64_data_t*)&uuid, sizeof(UUID) );
#else /* if defined(_WIN32) */
	uuid_generate( uuid );
	Base64_encode( net->websocket_key, 25u, uuid, sizeof(uuid_t) );
#endif /* else if defined(_WIN32) */

	hostname_len = MQTTProtocol_addressPort(uri, &port, &topic, default_port);

	/* MQTTProtocol_addressPort leaves out the closing bracket of an IPv6 address, which the Host header needs */
	if (uri[0] == '[' && uri[hostname_len] == ']')
		++hostname_len;

	/* RFC 7230 section 2.7.1: the port is omitted from the Host header if it's the default */
	if (port != default_port)
		snprintf(port_buf, sizeof(port_buf), ":%d", port);

	/* if no topic, use default */
	if ( !topic )
		topic = "/mqtt";

	if ( headers )
	{
		char *headers_buf_cur = NULL;
		while ( headers->name != NULL && headers->value != NULL )
		{
			headers_buf_len += (int)(strlen(headers->name) + strlen(headers->value) + 4);
			headers++;
		}
		headers_buf_len++;

		if ((headers_buf = malloc(headers_buf_len)) == NULL)
		{
			rc = PAHO_MEMORY_ERROR;
			goto exit;
		}
		headers = net->httpHeaders;
		headers_buf_cur = headers_buf;

		while ( headers->name != NULL && headers->value != NULL )
		{
			headers_buf_cur += snprintf(headers_buf_cur, headers_buf_len - (headers_buf_cur - headers_buf),
					"%s: %s\r\n", headers->name, headers->value);
			headers++;
		}
		*headers_buf_cur = '\0';
	}

	for ( i = 0; i < 2; ++i )
	{
		buf_len = snprintf( buf, (size_t)buf_len,
			"GET %s HTTP/1.1\r\n"
			"Host: %.*s%s\r\n"
			"Upgrade: websocket\r\n"
			"Connection: Upgrade\r\n"
			"Origin: %s://%.*s%s\r\n"
			"Sec-WebSocket-Key: %s\r\n"
			"Sec-WebSocket-Version: 13\r\n"
			"Sec-WebSocket-Protocol: mqtt\r\n"
			"%s"
			"\r\n", topic,
			(int)hostname_len, uri, port_buf,
#if defined(OPENSSL)
			HTTP_PROTOCOL(net->ssl),
#else
			HTTP_PROTOCOL(0),
#endif
			
			(int)hostname_len, uri, port_buf,
			net->websocket_key,
			headers_buf ? headers_buf : "");

		if ( i == 0 && buf_len > 0 )
		{
			++buf_len; /* need 1 extra byte for ending '\0' */
			if ((buf = malloc( buf_len )) == NULL)
			{
				rc = PAHO_MEMORY_ERROR;
				goto exit;
			}
		}
	}

	if ( buf )
	{
		PacketBuffers nulbufs = {0, NULL, NULL, NULL};

#if defined(OPENSSL)
		if (net->ssl)
			SSLSocket_putdatas(net->ssl, net->socket, buf, buf_len, nulbufs);
		else
#endif
			Socket_putdatas(net->socket, buf, buf_len, nulbufs);
		free( buf );
		rc = 1;
	}
	else
	{
		free(net->websocket_key);
		net->websocket_key = NULL;
		rc = SOCKET_ERROR;
	}
exit:
	if (headers_buf)
		free(headers_buf);
	FUNC_EXIT_RC(rc);
	return rc;
}

/**
 * closes a websocket connection
 *
 * @param[in,out]  net                 structure containing network connection
 * @param[in]      status_code         websocket close status code
 * @param[in]      reason              reason for closing connection (optional)
 */
void WebSocket_close(networkHandles *net, int status_code, const char *reason)
{
	struct frameData fd;
	PacketBuffers nulbufs = {0, NULL, NULL, NULL};

	FUNC_ENTRY;
	if ( net->websocket )
	{
		char *buf0;
		size_t buf0len = sizeof(uint16_t);
		uint16_t status_code_be;
		const int mask_data = 1; /* all frames from client must be masked */

		if ( status_code < WebSocket_CLOSE_NORMAL ||
			status_code > WebSocket_CLOSE_TLS_FAIL )
			status_code = WebSocket_CLOSE_GOING_AWAY;

		if ( reason )
			buf0len += strlen(reason);

		buf0 = malloc(buf0len);
		if ( !buf0 )
			goto exit;

		/* encode status code */
		status_code_be = htobe16((uint16_t)status_code);
		memcpy(buf0, &status_code_be, sizeof(uint16_t));

		/* encode reason, if provided */
		if ( reason )
			strcpy( &buf0[sizeof(uint16_t)], reason );

		fd = WebSocket_buildFrame( net, WebSocket_OP_CLOSE, mask_data, buf0, buf0len, &nulbufs);

		if (fd.wsbuf0)
		{
			int rc;

#if defined(OPENSSL)
			if (net->ssl)
				rc = SSLSocket_putdatas(net->ssl, net->socket, fd.wsbuf0, fd.wsbuf0len, nulbufs);
			else
#endif
				rc = Socket_putdatas(net->socket, fd.wsbuf0, fd.wsbuf0len, nulbufs);

			if (rc != TCPSOCKET_INTERRUPTED)
				free(fd.wsbuf0); /* otherwise freed when the write is complete */
		}

		/* websocket connection is now closed */
		net->websocket = 0;
		free( buf0 );
	}
	if ( net->websocket_key )
	{
		free( net->websocket_key );
		net->websocket_key = NULL;
	}
exit:
	/* the data received on this connection is of no use to the next one */
	WebSocket_freeState(net);
	FUNC_EXIT;
}

/**
 * @brief receives 1 byte from a socket
 *
 * @param[in,out]  net                 network connection
 * @param[out]     c                   byte that was read
 *
 * @retval SOCKET_ERROR                on error
 * @retval TCPSOCKET_INTERRUPTED       no data available
 * @retval TCPSOCKET_COMPLETE          on success
 *
 * @see WebSocket_getdata
 */
int WebSocket_getch(networkHandles *net, char* c)
{
	int rc = SOCKET_ERROR;

	FUNC_ENTRY;
	if ( net->websocket )
	{
		struct ws_frame *frame = WebSocket_firstFrame(net);

		if ( !frame  || frame->len == frame->pos )
		{
			size_t actual_len = 0u;
			rc = WebSocket_receiveFrame( net, &actual_len);
			if ( rc != TCPSOCKET_COMPLETE )
				goto exit;

			/* we got a frame, let take off the top of queue */
			frame = WebSocket_firstFrame(net);
		}

		/* set current working frame */
		if (frame && frame->len > frame->pos)
		{
			unsigned char *buf =
				(unsigned char *)frame + sizeof(struct ws_frame);
			*c = buf[frame->pos++];
			rc = TCPSOCKET_COMPLETE;
		}
		else
			rc = TCPSOCKET_INTERRUPTED; /* a message with no data: no byte yet */
	}
#if defined(OPENSSL)
	else if ( net->ssl )
		rc = SSLSocket_getch(net->ssl, net->socket, c);
#endif
	else
		rc = Socket_getch(net->socket, c);

exit:
	FUNC_EXIT_RC(rc);
	return rc;
}

/**
 * Gets the read position in the websocket data received on a connection
 * @param net the network connection
 * @return the position, to be restored by WebSocket_framePosSeekTo
 */
size_t WebSocket_framePos(networkHandles *net)
{
	struct ws_frame *frame = WebSocket_firstFrame(net);

	return frame ? frame->pos : 0;
}

/**
 * Sets the read position in the websocket data received on a connection
 * @param net the network connection
 * @param pos the position, from WebSocket_framePos
 */
void WebSocket_framePosSeekTo(networkHandles *net, size_t pos)
{
	struct ws_frame *frame = WebSocket_firstFrame(net);

	if (frame)
		frame->pos = pos;
}

/**
 * @brief receives data from a socket.
 * It should receive all data from the socket that is immediately available.
 * Because it is encapsulated in websocket frames which cannot be
 *
 * @param[in,out]  net                 network connection
 * @param[in]      bytes               amount of data to get (0 if last packet)
 * @param[out]     actual_len          amount of data read
 *
 * @return a pointer to the read data
 *
 * @see WebSocket_getch
 */
char *WebSocket_getdata(networkHandles *net, size_t bytes, size_t* actual_len)
{
	char *rv = NULL;
	int rc;

	FUNC_ENTRY;
	if ( net->websocket )
	{
		struct ws_frame *frame = WebSocket_firstFrame(net);

		if ( bytes == 0u )
		{
			/* done with current frame, move it to last frame */
			/* return the data from the next frame, if we have one */
			if ( frame  && frame->pos == frame->len )
			{
				rv = (char *)frame +
					sizeof(struct ws_frame) + frame->pos;
				*actual_len = frame->len - frame->pos;

				if ( net->ws_state->last_frame )
					free( net->ws_state->last_frame );
				net->ws_state->last_frame = ListDetachHead(net->ws_state->in_frames);
			}
			goto exit;
		}

		/* no current frame, so let's go receive one for the network */
		if ( !frame )
		{
			rc = WebSocket_receiveFrame( net, actual_len );

			if ( rc == TCPSOCKET_COMPLETE )
				frame = WebSocket_firstFrame(net);
		}

		if ( frame )
		{
			rv = (char *)frame + sizeof(struct ws_frame) + frame->pos;
			*actual_len = frame->len - frame->pos; /* use the rest of the frame */


			while (*actual_len < bytes)
			{
				rc = WebSocket_receiveFrame(net, actual_len);

				/* refresh pointers: the frame can have been moved by realloc, or freed with
				 * the connection's state when the server closed the websocket connection */
				if ((frame = WebSocket_firstFrame(net)) == NULL)
				{
					rv = NULL;
					*actual_len = 0;
					goto exit;
				}
				rv = (char *)frame + sizeof(struct ws_frame) + frame->pos;
				*actual_len = frame->len - frame->pos; /* use the rest of the frame */

				if (rc != TCPSOCKET_COMPLETE && *actual_len < bytes)
					goto exit;
			} /* end while */

			if (*actual_len > bytes)
			{
				frame->pos += bytes;
			}
			else if (*actual_len == bytes)
			{
				if ( net->ws_state->last_frame )
					free( net->ws_state->last_frame );
				net->ws_state->last_frame = ListDetachHead(net->ws_state->in_frames);
			}
		}
	}
#if defined(OPENSSL)
	else if ( net->ssl )
		rv = SSLSocket_getdata(net->ssl, net->socket, bytes, actual_len, &rc);
#endif
	else
		rv = Socket_getdata(net->socket, bytes, actual_len, &rc);

exit:
	FUNC_EXIT_RC(rv);
	return rv;
}

void WebSocket_rewindData(networkHandles *net)
{
	if (net->ws_state)
		net->ws_state->frame_buffer_index = 0;
}

/**
 * reads raw socket data for underlying layers
 *
 * The data is kept in the frame buffer of the connection until the frame
 * it belongs to has been read completely, so that the frame can be read
 * again from its start when it arrives in more than one piece.
 *
 * @param[in]      net                 network connection
 * @param[in]      bytes               number of bytes to read, 0 to complete packet
 * @param[in]      actual_len          amount of data read
 *
 * @return a buffer containing raw data
 */
char *WebSocket_getRawSocketData(networkHandles *net, size_t bytes, size_t* actual_len, int* rc)
{
	char *rv = NULL;
	struct ws_receive_state* state = NULL;

	size_t bytes_requested = bytes;

	FUNC_ENTRY;
	*actual_len = 0;
	if ((state = WebSocket_getState(net)) == NULL)
	{
		*rc = PAHO_MEMORY_ERROR;
		goto exit;
	}

	if (bytes > 0)
	{
		if (state->frame_buffer_data_len - state->frame_buffer_index >= bytes)
		{
			*actual_len = bytes;
			rv = state->frame_buffer + state->frame_buffer_index;
			state->frame_buffer_index += bytes;
			*rc = (int)bytes;
			goto exit;
		}
		else
		{
			bytes = bytes - (state->frame_buffer_data_len - state->frame_buffer_index);
		}
	}

	// not enough data in the buffer, get data from socket
#if defined(OPENSSL)
	if ( net->ssl )
		rv = SSLSocket_getdata(net->ssl, net->socket, bytes, actual_len, rc);
	else
#endif
		rv = Socket_getdata(net->socket, bytes, actual_len, rc);

	/* with 0 bytes, the socket layer doesn't set rc */
	if (bytes > 0 && *rc == 0)
	{
		*rc = SOCKET_ERROR;
		goto exit;
	}

	// clear buffer
	if (bytes == 0)
	{
		state->frame_buffer_index = 0;
		state->frame_buffer_data_len = 0;
		state->frame_buffer_len = 0;

		if (state->frame_buffer)
		{
			free (state->frame_buffer);
			state->frame_buffer = NULL;
		}
	}
	// append data to the buffer
	else if (rv != NULL && *actual_len != 0U)
	{
		// no buffer allocated
		if (!state->frame_buffer)
		{
			if ((state->frame_buffer = (char *)malloc(*actual_len)) == NULL)
			{
				rv = NULL;
				goto exit;
			}
			memcpy(state->frame_buffer, rv, *actual_len);

			state->frame_buffer_index = 0;
			state->frame_buffer_data_len = *actual_len;
			state->frame_buffer_len = *actual_len;
		}
		// buffer size is big enough
		else if (state->frame_buffer_data_len + *actual_len < state->frame_buffer_len)
		{
			memcpy(state->frame_buffer + state->frame_buffer_data_len, rv, *actual_len);
			state->frame_buffer_data_len += *actual_len;
		}
		// resize buffer
		else
		{
			void* newPtr = realloc(state->frame_buffer, state->frame_buffer_data_len + *actual_len);
			if (newPtr == NULL)
			{
				free(state->frame_buffer);
				state->frame_buffer = NULL;
				state->frame_buffer_index = 0;
				state->frame_buffer_data_len = 0;
				state->frame_buffer_len = 0;

				rv = NULL;
				goto exit;
			}
			else
			{
				state->frame_buffer = newPtr;
			}
			state->frame_buffer_len = state->frame_buffer_data_len + *actual_len;

			memcpy(state->frame_buffer + state->frame_buffer_data_len, rv, *actual_len);
			state->frame_buffer_data_len += *actual_len;
		}

		SocketBuffer_complete(net->socket);
	}
	else 
		goto exit;

	bytes = bytes_requested;

	// if possible, return data from the buffer
	if (bytes > 0)
	{
		if (state->frame_buffer_data_len - state->frame_buffer_index >= bytes)
		{
			*actual_len = bytes;
			rv = state->frame_buffer + state->frame_buffer_index;
			state->frame_buffer_index += bytes;
		}
		else
		{
			*actual_len = state->frame_buffer_data_len - state->frame_buffer_index;
			rv = state->frame_buffer + state->frame_buffer_index;
			state->frame_buffer_index += *actual_len;
		}
	}

exit:
	FUNC_EXIT;
	return rv;
}

/**
 * sends a "websocket pong" message
 *
 * @param[in]      net                 network connection
 * @param[in]      app_data            application data to put in payload
 * @param[in]      app_data_len        application data length
 */
void WebSocket_pong(networkHandles *net, char *app_data, size_t app_data_len)
{
	FUNC_ENTRY;
	if ( net->websocket )
	{
		char *buf0 = NULL;
		size_t buf0len = 0;
		int freeData = 0;
		struct frameData fd;
		const int mask_data = 1; /* all frames from client must be masked */
		PacketBuffers appbuf = {1, &app_data, &app_data_len, &freeData};
		PacketBuffers nulbufs = {0, NULL, NULL, NULL};

		fd = WebSocket_buildFrame( net, WebSocket_OP_PONG, mask_data, buf0, buf0len, &appbuf);

		Log(TRACE_PROTOCOL, 1, "Sending WebSocket PONG" );

		if (fd.wsbuf0)
		{
			int rc;

#if defined(OPENSSL)
			if (net->ssl)
				rc = SSLSocket_putdatas(net->ssl, net->socket, fd.wsbuf0, fd.wsbuf0len, nulbufs);
			else
#endif
				rc = Socket_putdatas(net->socket, fd.wsbuf0, fd.wsbuf0len, nulbufs);

			if (rc != TCPSOCKET_INTERRUPTED)
				free(fd.wsbuf0); /* otherwise freed when the write is complete */
		}
	}
	FUNC_EXIT;
}

/**
 * writes data to a socket (websocket header will be prepended if required)
 *
 * With websockets, the data is copied into a websocket frame and masked there,
 * so the buffers are not changed.  If the write is incomplete, the frame is
 * kept until it is finished, and @p buf0 and the buffers marked to be freed
 * are freed here, as they would be without websockets.
 *
 * @param[in]      net                 network connection
 * @param[in,out]  buf0                first buffer
 * @param[in]      buf0len             size of first buffer
 * @param[in,out]  bufs                the rest of the buffers
 * @param[in]      freeData            array indicating to free payload buffers
 *
 * @return amount of data wrote to socket
 *
 * @see WebSocket_calculateFrameHeaderSize
 */
int WebSocket_putdatas(networkHandles* net, char** buf0, size_t* buf0len, PacketBuffers* bufs)
{
	const int mask_data = 1; /* must mask websocket data from client */
	int rc;

	FUNC_ENTRY;
	if (net->websocket)
	{
		struct frameData wsdata;
		PacketBuffers nulbufs = {0, NULL, NULL, NULL};

		wsdata = WebSocket_buildFrame(net, WebSocket_OP_BINARY, mask_data, *buf0, *buf0len, bufs);
		if (wsdata.wsbuf0 == NULL)
		{
			rc = PAHO_MEMORY_ERROR;
			goto exit;
		}

#if defined(OPENSSL)
		if (net->ssl)
			rc = SSLSocket_putdatas(net->ssl, net->socket, wsdata.wsbuf0, wsdata.wsbuf0len, nulbufs);
		else
#endif
			rc = Socket_putdatas(net->socket, wsdata.wsbuf0, wsdata.wsbuf0len, nulbufs);

		if (rc != TCPSOCKET_INTERRUPTED)
			free(wsdata.wsbuf0);
		else
		{
			int i;

			/* The frame holds a copy of the data and is freed when the write is complete.
			 * Free the buffers that the caller expects to be freed then, as without websockets */
			free(*buf0);
			*buf0 = NULL;
			for (i = 0; i < bufs->count; ++i)
			{
				if (bufs->frees[i])
				{
					free(bufs->buffers[i]);
					bufs->buffers[i] = NULL;
				}
			}
		}
	}
	else
	{
#if defined(OPENSSL)
		if (net->ssl)
			rc = SSLSocket_putdatas(net->ssl, net->socket, *buf0, *buf0len, *bufs);
		else
#endif
			rc = Socket_putdatas(net->socket, *buf0, *buf0len, *bufs);
	}

exit:
	FUNC_EXIT_RC(rc);
	return rc;
}

/**
 * receives incoming socket data and parses websocket frames
 * Copes with socket reads returning partial websocket frames by using the
 * SocketBuffer mechanism.
 *
 * The payloads of data frames are added to the data of the connection which
 * hasn't been processed yet.  Control frames (ping, pong and close) can come
 * between the frames of a message, and are handled on their own: their
 * payloads are never added to, and they never free, that data.
 *
 * @param[in]      net                 network connection
 * @param[out]     actual_len          amount of data actually read
 *
 * @retval TCPSOCKET_COMPLETE          packet received
 * @retval TCPSOCKET_INTERRUPTED       incomplete packet received
 * @retval SOCKET_ERROR                an error was encountered
 */
int WebSocket_receiveFrame(networkHandles *net, size_t *actual_len)
{
	static char no_data[1] = {0}; /* the payload of a frame which has none */
	struct ws_receive_state *state = NULL;
	struct ws_frame *res = NULL;
	int rc = TCPSOCKET_COMPLETE;
	int is_final = 0;

	FUNC_ENTRY;
	if ((state = WebSocket_getState(net)) == NULL)
	{
		rc = PAHO_MEMORY_ERROR;
		goto exit;
	}

	/* see if there is frame currently on queue: the data received is added to it */
	res = WebSocket_firstFrame(net);

	/* obtain all frames of a message, and any control frames between them */
	while (is_final == 0)
	{
		char *b;
		size_t len = 0u;
		int opcode;
		int is_control;
		int has_mask;
		uint8_t mask[4] = {0u, 0u, 0u, 0u};
		size_t payload_len;
		int rcs; /* socket return code */

		b = WebSocket_getRawSocketData(net, 2u, &len, &rcs);
		if (rcs == SOCKET_ERROR)
		{
			rc = rcs;
			goto exit;
		}
		if (!b)
		{
			rc = TCPSOCKET_INTERRUPTED;
			goto exit;
		} else if (len < 2u)
		{
			rc = TCPSOCKET_INTERRUPTED;
			goto exit;
		}

		/* 1st byte */
		is_final = (b[0] & 0xFF) >> 7;
		opcode = (b[0] & 0x0F);

		/* invalid websocket packet must return error */
		if (opcode > WebSocket_OP_PONG ||
		    (opcode > WebSocket_OP_BINARY &&
		     opcode < WebSocket_OP_CLOSE))
		{
			rc = SOCKET_ERROR;
			goto exit;
		}
		is_control = (opcode >= WebSocket_OP_CLOSE);

		/* 2nd byte */
		has_mask = (b[1] & 0xFF) >> 7;
		payload_len = (b[1] & 0x7F);

		/* control frames must not be fragmented, and have at most 125 bytes of payload */
		if (is_control && (!is_final || payload_len > WS_CONTROL_FRAME_MAX))
		{
			rc = SOCKET_ERROR;
			goto exit;
		}

		/* determine payload length */
		if (payload_len == 126)
		{
			/* If 126, the following 2 bytes interpreted as a
				  16-bit unsigned integer are the payload length. */
			b = WebSocket_getRawSocketData(net, 2u, &len, &rcs);
			if (rcs == SOCKET_ERROR)
			{
				rc = rcs;
				goto exit;
			}
			if (!b)
			{
				rc = SOCKET_ERROR;
				goto exit;
			} else if (len < 2u)
			{
				rc = TCPSOCKET_INTERRUPTED;
				goto exit;
			}
			/* convert from big endian 16 to host: b isn't aligned, so copy it */
			{
				uint16_t len16;

				memcpy(&len16, b, sizeof(len16));
				payload_len = be16toh(len16);
			}
		} else if (payload_len == 127)
		{
			/* If 127, the following 8 bytes interpreted as a 64-bit unsigned integer (the
				 most significant bit MUST be 0) are the payload length */
			b = WebSocket_getRawSocketData(net, 8u, &len, &rcs);
			if (rcs == SOCKET_ERROR)
			{
				rc = rcs;
				goto exit;
			}
			if (!b)
			{
				rc = SOCKET_ERROR;
				goto exit;
			} else if (len < 8u)
			{
				rc = TCPSOCKET_INTERRUPTED;
				goto exit;
			}
			/* convert from big-endian 64 to host: b isn't aligned, so copy it */
			{
				uint64_t len64;

				memcpy(&len64, b, sizeof(len64));
				len64 = be64toh(len64);
				/* check before converting to size_t, which can be 32 bits.  This also refuses
				 * a length with the most significant bit set */
				if (len64 > WS_MAX_DATA_LENGTH)
				{
					Log(LOG_ERROR, -1, "WebSocket frame of %" PRIu64 " bytes is too long", len64);
					rc = SOCKET_ERROR;
					goto exit;
				}
				payload_len = (size_t)len64;
			}
		}

		/* the data of a message, with any not yet processed, must not be longer than the limit either */
		if (!is_control && res && (res->len - res->pos) > WS_MAX_DATA_LENGTH - payload_len)
		{
			Log(LOG_ERROR, -1, "WebSocket message of more than %u bytes is too long", WS_MAX_DATA_LENGTH);
			rc = SOCKET_ERROR;
			goto exit;
		}

		if (has_mask)
		{
			b = WebSocket_getRawSocketData(net, 4u, &len, &rcs);
			if (rcs == SOCKET_ERROR)
			{
				rc = rcs;
				goto exit;
			}
			if (!b)
			{
				rc = SOCKET_ERROR;
				goto exit;
			}
			if (len < 4u)
			{
				rc = TCPSOCKET_INTERRUPTED;
				goto exit;
			}
			memcpy(&mask[0], b, sizeof(uint32_t));
		}

		/* use the socket buffer to read in the whole websocket frame */
		if (payload_len == 0u)
		{
			b = no_data;
			len = 0u;
		}
		else
		{
			b = WebSocket_getRawSocketData(net, payload_len, &len, &rcs);
			if (rcs == SOCKET_ERROR)
			{
				rc = rcs;
				goto exit;
			}
			if (!b)
			{
				rc = SOCKET_ERROR;
				goto exit;
			}
			if (len < payload_len)
			{
				rc = TCPSOCKET_INTERRUPTED;
				goto exit;
			}
		}

		/* unmask data */
		if (has_mask)
		{
			size_t i;
			for (i = 0u; i < payload_len; ++i)
				b[i] ^= mask[i % 4];
		}

		if (is_control)
		{
			if (opcode == WebSocket_OP_CLOSE)
			{
				/* server end closed websocket connection.  This frees the
				 * connection's state, so nothing in it can be used after this */
				WebSocket_close(net, WebSocket_CLOSE_GOING_AWAY, NULL);
				rc = SOCKET_ERROR; /* closes socket */
				goto exit;
			}
			/* respond to a "ping" with a "pong", with the ping's payload only */
			if (opcode == WebSocket_OP_PING)
				WebSocket_pong(net, b, len);
			is_final = 0; /* the frames of the message can follow */
		}
		else
		{
			size_t cur_len = 0u;

			if (res == NULL)
			{
				/* queue the frame now, so that it isn't lost if the next frame is incomplete */
				if ((res = malloc(sizeof(struct ws_frame) + len)) == NULL)
				{
					rc = PAHO_MEMORY_ERROR;
					goto exit;
				}
				res->pos = 0u;
				res->len = 0u;
				if (ListAppend(state->in_frames, res, sizeof(struct ws_frame) + len) == NULL)
				{
					free(res);
					res = NULL;
					rc = PAHO_MEMORY_ERROR;
					goto exit;
				}
			} else
			{
				void *newPtr = NULL;

				cur_len = res->len;
				/* if realloc fails, res is unchanged and still on the queue */
				if (cur_len > SIZE_MAX - sizeof(struct ws_frame) - len ||
						(newPtr = realloc(res, sizeof(struct ws_frame) + cur_len + len)) == NULL)
				{
					rc = PAHO_MEMORY_ERROR;
					goto exit;
				}
				res = newPtr;
				state->in_frames->first->content = res; /* realloc moves the data */
			}
			if (len > 0u)
				memcpy((unsigned char *)res + sizeof(struct ws_frame) + cur_len, b, len);
			res->len = cur_len + len;
		}

		WebSocket_getRawSocketData(net, 0u, &len, &rcs);
		if (rcs == SOCKET_ERROR)
		{
			rc = rcs;
			goto exit;
		}
	}

	*actual_len = res->len - res->pos;

exit:
	if (rc == TCPSOCKET_INTERRUPTED)
	{
		WebSocket_rewindData(net);
	}

	FUNC_EXIT_RC(rc);
	return rc;
}

/**
 * case-insensitive string search
 *
 * similar to @p strcase, but takes a maximum length
 *
 * @param[in]      buf                 buffer to search
 * @param[in]      str                 string to find
 * @param[in]       len                length of the buffer
 *
 * @retval !NULL                       location of string found
 * @retval NULL                        string not found
 */
const char *WebSocket_strcasefind(const char *buf, const char *str, size_t len)
{
	const char *res = NULL;
	if ( buf && len > 0u && str )
	{
		const size_t str_len = strlen( str );
		while ( len >= str_len && !res )
		{
			if ( strncasecmp( buf, str, str_len ) == 0 )
				res = buf;
			++buf;
			--len;
		}
	}
	return res;
}

/**
 * releases resources used by the websocket sub-system
 */
void WebSocket_terminate( void )
{
	FUNC_ENTRY;
	/* the websocket data received is freed with each connection, by WebSocket_close */
	Socket_outTerminate();
#if defined(OPENSSL)
	SSLSocket_terminate();
#endif
	FUNC_EXIT;
}

/**
 * handles the websocket upgrade response
 *
 * @param[in,out]  net                 network connection to upgrade
 *
 * @retval SOCKET_ERROR                failed to upgrade network connection
 * @retval TCPSOCKET_INTERRUPTED       upgrade not complete, but not failed.  Try again
 * @retval 1                           socket upgraded to use websockets
 *
 * @see WebSocket_connect
 */
int WebSocket_upgrade( networkHandles *net )
{
	static const char *const ws_guid =
		"258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
	int rc = SOCKET_ERROR;

	FUNC_ENTRY;
	if ( net->websocket_key )
	{
		char ws_key[62u] = {0};
		size_t rcv = 0u;
		char *read_buf;
#if defined(OPENSSL) && OPENSSL_VERSION_NUMBER >= 0x030000000
		EVP_MD_CTX *sha1_ctx = NULL;
		unsigned char sha_hash[EVP_MAX_MD_SIZE];
		unsigned int sha_len = 0;
#else
		SHA_CTX ctx;
		unsigned char sha_hash[SHA1_DIGEST_LENGTH];
#endif

		/* calculate the expected websocket key, expected from server */
		snprintf(ws_key, sizeof(ws_key), "%s%s", net->websocket_key, ws_guid);
#if defined(OPENSSL) && OPENSSL_VERSION_NUMBER >= 0x030000000
		sha1_ctx = EVP_MD_CTX_new();
		if (sha1_ctx) {
			rc = EVP_DigestInit(sha1_ctx, EVP_sha1());
			if (rc == 0)
				Log(LOG_ERROR, 1, "EVP_DigestInit failed");
			else
				rc = EVP_DigestUpdate(sha1_ctx, ws_key, strlen(ws_key));
			if (rc == 0)
				Log(LOG_ERROR, 1, "EVP_DigestUpdate failed");
			else
				rc = EVP_DigestFinal(sha1_ctx, sha_hash, &sha_len);
			if (rc == 0)
				Log(LOG_ERROR, 1, "EVP_DigestFinal failed");
			EVP_MD_CTX_free(sha1_ctx);
			if (rc == 0)
			{
				rc = SOCKET_ERROR;
				goto exit;
			}
		} else
		{
			Log(LOG_ERROR, 1, "EVP_MD_CTX_new failed");
			rc = SOCKET_ERROR;
			goto exit;
		}
		Base64_encode( ws_key, sizeof(ws_key), sha_hash, sha_len);
#else
		SHA1_Init( &ctx );
		SHA1_Update( &ctx, ws_key, strlen(ws_key));
		SHA1_Final( sha_hash, &ctx );
		Base64_encode( ws_key, sizeof(ws_key), sha_hash, SHA1_DIGEST_LENGTH );
#endif

		read_buf = WebSocket_getRawSocketData( net, 12u, &rcv, &rc);
		/* A NULL buffer means the read failed: the connection was closed or
		 * reset, or a TLS alert arrived (for instance the server rejecting a
		 * missing client certificate).  Report that as an error rather than
		 * waiting for more data that will never come. */
		if (rc == SOCKET_ERROR || read_buf == NULL)
		{
			Log(TRACE_PROTOCOL, -1, "WebSocket upgrade read failed, rc %d", rc);
			if (rc != SSL_FATAL)
				rc = SOCKET_ERROR;
			goto exit;
		}

		if ((read_buf == NULL) || rcv < 12u)
		{
			Log(TRACE_PROTOCOL, 1, "WebSocket upgrade read not complete %lu", rcv );
			rc = TCPSOCKET_INTERRUPTED;
			goto exit;
		}

		if (strncmp( read_buf, "HTTP/1.1", 8u ) == 0)
		{
			if (strncmp( &read_buf[9], "101", 3u ) != 0)
			{
				Log(TRACE_PROTOCOL, 1, "WebSocket HTTP rc %.3s", &read_buf[9]);
				rc = SOCKET_ERROR;
				goto exit;
			}
		}

		if (strncmp( read_buf, "HTTP/1.1 101", 12u ) == 0)
		{
			const char *p;
			const char *hdr_end;

			/* The rest of the response can be split over several reads and
			 * has no fixed length, so read whatever has arrived and look for
			 * the blank line that terminates the headers. */
			read_buf = WebSocket_getRawSocketData(net, WS_HTTP_RESPONSE_MAX, &rcv, &rc);
			if (rc == SOCKET_ERROR || read_buf == NULL)
			{
				Log(TRACE_PROTOCOL, -1, "WebSocket upgrade response read failed, rc %d", rc);
				if (rc != SSL_FATAL)
					rc = SOCKET_ERROR;
				goto exit;
			}

			/* Did we read the whole response? */
			hdr_end = WebSocket_strcasefind(read_buf, "\r\n\r\n", rcv);
			if (hdr_end == NULL)
			{
				Log(TRACE_PROTOCOL, -1, "WebSocket HTTP upgrade response read not complete %lu", rcv);
				/* an oversized response is a failure, anything else is just
				 * data that has not arrived yet */
				rc = (rcv >= WS_HTTP_RESPONSE_MAX) ? SOCKET_ERROR : TCPSOCKET_INTERRUPTED;
				goto exit;
			}
			rcv = (size_t)(hdr_end - read_buf) + 4u;

			/* check for upgrade */
			p = WebSocket_strcasefind(
				read_buf, "Connection", rcv );
			if ( p )
			{
				const char *eol;
				eol = memchr( p, '\n', rcv-(size_t)(p-read_buf) );
				if ( eol )
					p = WebSocket_strcasefind(
						p, "Upgrade", eol - p);
				else
					p = NULL;
			}

			/* check key hash */
			if ( p )
				p = WebSocket_strcasefind( read_buf,
					"sec-websocket-accept", rcv );
			if ( p )
			{
				const char *eol;
				eol = memchr( p, '\n', rcv-(size_t)(p-read_buf) );
				if ( eol )
				{
					p = memchr( p, ':', eol-p );
					if ( p )
					{
						size_t hash_len = eol-p-1;
						while ( *p == ':' || *p == ' ' )
						{
							++p;
							--hash_len;
						}

						if ( strncmp( p, ws_key, hash_len ) != 0 )
							p = NULL;
					}
				}
				else
					p = NULL;
			}

			if ( p )
			{
				net->websocket = 1;
				Log(TRACE_PROTOCOL, 1, "WebSocket connection upgraded" );
				rc = 1;
			}
			else
			{
				Log(TRACE_PROTOCOL, 1, "WebSocket failed to upgrade connection" );
				rc = SOCKET_ERROR;
			}

			if ( net->websocket_key )
			{
				free(net->websocket_key);
				net->websocket_key = NULL;
			}

			/* indicate that we done with the packet */
			WebSocket_getRawSocketData( net, 0u, &rcv, &rc);
		}
	}

exit:
	/* a partially received response stays in the frame buffer; rewind so that
	 * the next call re-reads it from the beginning */
	if (rc == TCPSOCKET_INTERRUPTED)
		WebSocket_rewindData(net);
	FUNC_EXIT_RC(rc);
	return rc;
}
