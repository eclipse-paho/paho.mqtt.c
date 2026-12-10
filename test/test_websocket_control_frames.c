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
 * Test that WebSocket control frames (ping, pong and close) which the server sends
 * while an MQTT packet is only partly received are handled on their own, and that the
 * WebSocket data received on one connection is kept apart from that of the others.
 * A WebSocket server in a thread of this test follows a script for each test, so no
 * broker is needed.  The reads of the client are separated by short waits, so that
 * each frame is received on its own.
 * Test 1: a ping between the two frames of a CONNACK is answered with its own payload
 * Test 2: a pong between the two frames of a CONNACK is ignored
 * Test 3: a close between the two frames of a CONNACK fails the connect
 * Test 4: a ping between two fragments of a WebSocket message which holds a CONNACK
 * Test 5: two clients: a ping and a PUBLISH received by one client while the other
 *         has part of a PUBLISH queued
 * Run with AddressSanitizer to detect any use of freed memory.
 * The test uses POSIX sockets and threads, so it isn't built on Windows, and
 * OpenSSL for the handshake, so it's only built with PAHO_WITH_SSL.
 */

#include "MQTTClient.h"
#include <openssl/evp.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <errno.h>
#include <strings.h>
#include <time.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#if !defined(MSG_NOSIGNAL)
#define MSG_NOSIGNAL 0 /* macOS: SIGPIPE is ignored in main instead */
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: ping, 2: pong, 3: close, between the frames of a CONNACK;\n");
	printf("                 4: ping between fragments; 5: two clients (default all)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	int verbose;
	int test_no;
} options =
{
	0,
	0,
};

void getopts(int argc, char** argv)
{
	int count = 1;

	while (count < argc)
	{
		if (strcmp(argv[count], "--test_no") == 0)
		{
			if (++count < argc)
				options.test_no = atoi(argv[count]);
			else
				usage();
		}
		else if (strcmp(argv[count], "--verbose") == 0)
			options.verbose = 1;
		else if (strcmp(argv[count], "--help") == 0 || strcmp(argv[count], "-h") == 0)
			usage();
		count++;
	}
}


#define LOGA_DEBUG 0
#define LOGA_INFO 1
void MyLog(int LOGA_level, char* format, ...)
{
	static char msg_buf[256];
	va_list args;
	struct timeval ts;
	struct tm *timeinfo;

	if (LOGA_level == LOGA_DEBUG && options.verbose == 0)
	  return;

	gettimeofday(&ts, NULL);
	timeinfo = localtime(&ts.tv_sec);
	strftime(msg_buf, 80, "%Y%m%d %H%M%S", timeinfo);
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", ts.tv_usec / 1000L);

	va_start(args, format);
	vsnprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), format, args);
	va_end(args);

	printf("%s\n", msg_buf);
	fflush(stdout);
}

#define assert(a, b, c, ...) myassert(__FILE__, __LINE__, a, b, c, __VA_ARGS__)

int tests = 0;
int failures = 0;

void myassert(char* filename, int lineno, char* description, int value,
		char* format, ...)
{
	++tests;
	if (!value)
	{
		va_list args;

		++failures;
		MyLog(LOGA_INFO, "Assertion failed, file %s, line %d, description: %s", filename,
				lineno, description);

		va_start(args, format);
		vprintf(format, args);
		va_end(args);
	}
	else
		MyLog(LOGA_DEBUG, "Assertion succeeded, file %s, line %d, description: %s",
				filename, lineno, description);
}


/* Steps, which the main thread sets to tell a server thread to go on */

static pthread_mutex_t step_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t step_cond = PTHREAD_COND_INITIALIZER;
static int step = 0;

static void set_step(int value)
{
	pthread_mutex_lock(&step_mutex);
	step = value;
	pthread_cond_broadcast(&step_cond);
	pthread_mutex_unlock(&step_mutex);
}

/* wait for the main thread to reach a step, for 10 seconds at most */
static int wait_step(int value)
{
	struct timespec deadline;
	int rc = 0;

	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += 10;
	pthread_mutex_lock(&step_mutex);
	while (step < value && rc == 0)
		rc = pthread_cond_timedwait(&step_cond, &step_mutex, &deadline);
	pthread_mutex_unlock(&step_mutex);
	return (step >= value) ? 0 : -1;
}


/* The WebSocket server */

enum action_type
{
	END,          /* the end of the script */
	READ_FRAME,   /* read a frame from the client and ignore it, such as CONNECT */
	SEND,         /* send data, which must hold whole WebSocket frames */
	PAUSE,        /* wait, so that the client reads what was sent before on its own */
	WAIT_STEP,    /* wait for the main thread to set a step */
	EXPECT_PONG   /* read frames from the client until a pong, and check its payload */
};

struct action
{
	enum action_type type;
	const char* data; /* SEND: the data; EXPECT_PONG: the expected payload */
	size_t len;       /* SEND, EXPECT_PONG: the length of data; PAUSE: milliseconds; WAIT_STEP: the step */
};

#define ACTION_SEND(s) {SEND, s, sizeof(s) - 1}
#define ACTION_EXPECT_PONG(s) {EXPECT_PONG, s, sizeof(s) - 1}

struct server
{
	int listen_fd;
	int port;
	const struct action* script;
	const char* error; /* set if the server failed */
	int pongs; /* the number of pongs which were as expected */
	pthread_t thread;
};

static int read_fully(int fd, unsigned char* buf, size_t len)
{
	size_t done = 0;

	while (done < len)
	{
		ssize_t rc = recv(fd, buf + done, len - done, 0);

		if (rc <= 0)
			return -1;
		done += (size_t)rc;
	}
	return 0;
}

static int send_fully(int fd, const unsigned char* buf, size_t len)
{
	size_t done = 0;

	while (done < len)
	{
		ssize_t rc = send(fd, buf + done, len - done, MSG_NOSIGNAL);

		if (rc <= 0)
			return -1;
		done += (size_t)rc;
	}
	return 0;
}

/* read the HTTP upgrade request, and reply with the Sec-WebSocket-Accept for its key */
static const char* handshake(int fd)
{
	static const char* guid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
	char request[4096];
	char response[256];
	char key[100];
	char key_guid[200];
	char accept[4 * ((EVP_MAX_MD_SIZE + 2) / 3) + 1];
	unsigned char digest[EVP_MAX_MD_SIZE];
	unsigned int digest_len = 0;
	size_t len = 0;
	const char* p;
	const char* eol;

	while (len < sizeof(request) - 1 && (len < 4 || memcmp(&request[len - 4], "\r\n\r\n", 4) != 0))
	{
		ssize_t rc = recv(fd, &request[len], 1, 0);

		if (rc <= 0)
			return "failed to read the upgrade request";
		++len;
	}
	request[len] = '\0';

	for (p = request; *p && strncasecmp(p, "Sec-WebSocket-Key:", 18) != 0; ++p)
		;
	if (*p == '\0')
		return "no Sec-WebSocket-Key in the upgrade request";
	p += 18;
	while (*p == ' ')
		++p;
	if ((eol = strstr(p, "\r\n")) == NULL || (size_t)(eol - p) >= sizeof(key))
		return "bad Sec-WebSocket-Key";
	memcpy(key, p, eol - p);
	key[eol - p] = '\0';

	/* the accept value is the Base64 encoded SHA-1 hash of the key and the GUID */
	snprintf(key_guid, sizeof(key_guid), "%s%s", key, guid);
	if (EVP_Digest(key_guid, strlen(key_guid), digest, &digest_len, EVP_sha1(), NULL) != 1)
		return "failed to calculate the SHA-1 hash";
	EVP_EncodeBlock((unsigned char*)accept, digest, (int)digest_len);

	snprintf(response, sizeof(response), "HTTP/1.1 101 Switching Protocols\r\n"
			"Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", accept);
	if (send_fully(fd, (const unsigned char*)response, strlen(response)) != 0)
		return "failed to send the upgrade response";
	return NULL;
}

/* read a frame from the client, which is masked, and return its opcode and unmasked payload */
static const char* read_frame(int fd, int* opcode, unsigned char* payload, size_t max, size_t* payload_len)
{
	unsigned char header[2];
	unsigned char ext[8];
	unsigned char mask[4];
	unsigned char buf[256];
	uint64_t len;
	size_t done = 0;
	int i;

	if (read_fully(fd, header, sizeof(header)) != 0)
		return "failed to read a frame header";
	*opcode = header[0] & 0x0F;
	len = header[1] & 0x7F;
	if (len == 126 || len == 127)
	{
		size_t ext_len = (len == 126) ? 2 : 8;

		if (read_fully(fd, ext, ext_len) != 0)
			return "failed to read a frame length";
		for (len = 0, i = 0; i < (int)ext_len; ++i)
			len = (len << 8) | ext[i];
	}
	if ((header[1] & 0x80) == 0)
		return "frame from the client isn't masked";
	if (read_fully(fd, mask, sizeof(mask)) != 0)
		return "failed to read a frame mask";
	while (len > 0)
	{
		size_t chunk = (len > sizeof(buf)) ? sizeof(buf) : (size_t)len;
		size_t j;

		if (read_fully(fd, buf, chunk) != 0)
			return "failed to read a frame payload";
		for (j = 0; j < chunk; ++j, ++done)
		{
			if (payload && done < max)
				payload[done] = buf[j] ^ mask[done % 4];
		}
		len -= chunk;
	}
	if (payload_len)
		*payload_len = done;
	return NULL;
}

/* read frames from the client until a pong, and check that its payload is the expected one */
static const char* expect_pong(struct server* s, int fd, const char* expected, size_t expected_len)
{
	unsigned char payload[1024];
	size_t len = 0;
	int opcode = 0;
	const char* error = NULL;

	do
	{
		if ((error = read_frame(fd, &opcode, payload, sizeof(payload), &len)) != NULL)
			return error;
	} while (opcode != 0x0A);

	if (len != expected_len || memcmp(payload, expected, len) != 0)
	{
		MyLog(LOGA_INFO, "Pong payload of %d bytes, expected %d bytes", (int)len, (int)expected_len);
		return "the payload of the pong isn't that of the ping";
	}
	s->pongs++;
	return NULL;
}

static void* server_thread(void* arg)
{
	struct server* s = arg;
	struct pollfd pfd;
	struct timeval timeout = {10, 0};
	const struct action* a;
	unsigned char buf[256];
	int opcode;
	int fd;

	pfd.fd = s->listen_fd;
	pfd.events = POLLIN;
	if (poll(&pfd, 1, 10000) != 1 || (fd = accept(s->listen_fd, NULL, NULL)) < 0)
	{
		s->error = "the client didn't connect";
		return NULL;
	}
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

	s->error = handshake(fd);
	for (a = s->script; s->error == NULL && a->type != END; ++a)
	{
		switch (a->type)
		{
		case READ_FRAME:
			s->error = read_frame(fd, &opcode, NULL, 0, NULL);
			break;
		case SEND:
			if (send_fully(fd, (const unsigned char*)a->data, a->len) != 0)
				s->error = "failed to send";
			break;
		case PAUSE:
			usleep((useconds_t)a->len * 1000);
			break;
		case WAIT_STEP:
			if (wait_step((int)a->len) != 0)
				s->error = "the main thread didn't reach a step";
			break;
		case EXPECT_PONG:
			s->error = expect_pong(s, fd, a->data, a->len);
			break;
		default:
			break;
		}
	}

	/* wait for the client to disconnect */
	while (s->error == NULL && recv(fd, buf, sizeof(buf), 0) > 0)
		;
	close(fd);
	return NULL;
}

static int start_server(struct server* s, const struct action* script)
{
	struct sockaddr_in addr;
	socklen_t addr_len = sizeof(addr);
	int on = 1;

	memset(s, '\0', sizeof(*s));
	s->script = script;
	if ((s->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
		return -1;
	setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0; /* any free port */
	if (bind(s->listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
			listen(s->listen_fd, 1) != 0 ||
			getsockname(s->listen_fd, (struct sockaddr*)&addr, &addr_len) != 0 ||
			pthread_create(&s->thread, NULL, server_thread, s) != 0)
	{
		close(s->listen_fd);
		return -1;
	}
	s->port = ntohs(addr.sin_port);
	return 0;
}

static void stop_server(const struct server* s)
{
	pthread_join(s->thread, NULL);
	close(s->listen_fd);
}

static int create_client(MQTTClient* c, const struct server* s, const char* clientid)
{
	char uri[64];

	snprintf(uri, sizeof(uri), "ws://127.0.0.1:%d", s->port);
	MyLog(LOGA_DEBUG, "Connecting to %s", uri);
	return MQTTClient_create(c, uri, clientid, MQTTCLIENT_PERSISTENCE_NONE, NULL);
}

static int connect_client(MQTTClient c)
{
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 10;
	/* not the default, which tries again with MQTT 3.1 when the connect fails: the server
	 * accepts only one connection */
	opts.MQTTVersion = MQTTVERSION_3_1_1;
	return MQTTClient_connect(c, &opts);
}


/*
 * Tests 1 to 4: one client, and a server which sends a CONNACK in two parts, with a control
 * frame between them
 */

/* the first 3 bytes of a CONNACK, in a frame of their own */
#define CONNACK_PART1 "\x82\x03\x20\x02\x00"
/* the last byte of the CONNACK */
#define CONNACK_PART2 "\x82\x01\x00"

static const struct action script_ping[] =
{
	{READ_FRAME, NULL, 0}, /* CONNECT */
	ACTION_SEND(CONNACK_PART1),
	{PAUSE, NULL, 300},
	ACTION_SEND("\x89\x04ping"),
	ACTION_EXPECT_PONG("ping"),
	{PAUSE, NULL, 300},
	ACTION_SEND(CONNACK_PART2),
	{END, NULL, 0}
};

static const struct action script_pong[] =
{
	{READ_FRAME, NULL, 0}, /* CONNECT */
	ACTION_SEND(CONNACK_PART1),
	{PAUSE, NULL, 300},
	ACTION_SEND("\x8A\x00"),
	{PAUSE, NULL, 300},
	ACTION_SEND(CONNACK_PART2),
	{END, NULL, 0}
};

static const struct action script_close[] =
{
	{READ_FRAME, NULL, 0}, /* CONNECT */
	ACTION_SEND(CONNACK_PART1),
	{PAUSE, NULL, 300},
	ACTION_SEND("\x88\x02\x03\xE8"), /* close, status 1000 */
	{END, NULL, 0}
};

/* a WebSocket message in two fragments, the first not final, with a ping between them */
static const struct action script_fragments[] =
{
	{READ_FRAME, NULL, 0}, /* CONNECT */
	ACTION_SEND("\x02\x02\x20\x02"), /* binary, not final: the first 2 bytes of a CONNACK */
	{PAUSE, NULL, 300},
	ACTION_SEND("\x89\x00"),
	ACTION_EXPECT_PONG(""),
	{PAUSE, NULL, 300},
	ACTION_SEND("\x80\x02\x00\x00"), /* continuation, final: the rest of the CONNACK */
	{END, NULL, 0}
};

static int run_connack_test(const char* testname, const struct action* script, int connect_succeeds,
		int pongs)
{
	MQTTClient c = NULL;
	struct server server;
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;

	rc = start_server(&server, script);
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	rc = create_client(&c, &server, "websocket control frames");
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto stop;

	rc = connect_client(c);
	if (connect_succeeds)
	{
		assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
		if (rc == MQTTCLIENT_SUCCESS)
			MQTTClient_disconnect(c, 0);
	}
	else
		assert("connect fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	MQTTClient_destroy(&c);
stop:
	stop_server(&server);
	assert("server succeeded", server.error == NULL, "server error: %s\n", server.error);
	assert("pongs", server.pongs == pongs, "%d pongs as expected, expected %d\n", server.pongs, pongs);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}

int test1(struct Options options)
{
	return run_connack_test("test_websocket_control_frames-1 - ping between the frames of a packet",
		script_ping, 1, 1);
}

int test2(struct Options options)
{
	return run_connack_test("test_websocket_control_frames-2 - pong between the frames of a packet",
		script_pong, 1, 0);
}

int test3(struct Options options)
{
	return run_connack_test("test_websocket_control_frames-3 - close between the frames of a packet",
		script_close, 0, 0);
}

int test4(struct Options options)
{
	return run_connack_test("test_websocket_control_frames-4 - ping between the fragments of a message",
		script_fragments, 1, 1);
}


/*
 * Test 5: two clients.  Client A has received part of a PUBLISH when client B receives
 * a ping and a PUBLISH.  B's pong must hold only the ping's payload, B must get its own
 * PUBLISH, and A must still get its PUBLISH when the rest of it arrives.
 */

#define CONNACK "\x82\x04\x20\x02\x00\x00"

/* PUBLISH QoS 0, topic "t/a", payload "data for client A": remaining length 2 + 3 + 17 = 22 */
#define PUBLISH_A_PART1 "\x82\x07\x30\x16\x00\x03t/a"
#define PUBLISH_A_PART2 "\x82\x11" "data for client A"

/* PUBLISH QoS 0, topic "t/b", payload "data for client B": remaining length 22, in one frame */
#define PUBLISH_B "\x82\x18\x30\x16\x00\x03t/b" "data for client B"

static const struct action script_client_a[] =
{
	{READ_FRAME, NULL, 0}, /* CONNECT */
	ACTION_SEND(CONNACK),
	{WAIT_STEP, NULL, 1},
	ACTION_SEND(PUBLISH_A_PART1),
	{WAIT_STEP, NULL, 3},
	ACTION_SEND(PUBLISH_A_PART2),
	{END, NULL, 0}
};

static const struct action script_client_b[] =
{
	{READ_FRAME, NULL, 0}, /* CONNECT */
	ACTION_SEND(CONNACK),
	{WAIT_STEP, NULL, 2},
	ACTION_SEND("\x89\x06ping B"),
	ACTION_EXPECT_PONG("ping B"),
	ACTION_SEND(PUBLISH_B),
	{END, NULL, 0}
};

/* receive a message and check its topic and payload */
static void check_receive(MQTTClient c, const char* name, const char* topic, const char* payload)
{
	MQTTClient_message* msg = NULL;
	char* topicName = NULL;
	int topicLen = 0;
	int rc;

	rc = MQTTClient_receive(c, &topicName, &topicLen, &msg, 5000L);
	assert("message received", rc == MQTTCLIENT_SUCCESS && msg != NULL, "client %s: rc was %d, message %p\n",
		name, rc, (void*)msg);
	if (msg)
	{
		assert("topic", strcmp(topicName, topic) == 0, "client %s: topic was %s\n", name, topicName);
		assert("payload", msg->payloadlen == (int)strlen(payload) &&
			memcmp(msg->payload, payload, msg->payloadlen) == 0,
			"client %s: payload was %.*s\n", name, msg->payloadlen, (char*)msg->payload);
		MQTTClient_freeMessage(&msg);
		MQTTClient_free(topicName);
	}
}

int test5(struct Options options)
{
	const char* testname = "test_websocket_control_frames-5 - the data of two connections is kept apart";
	MQTTClient a = NULL;
	MQTTClient b = NULL;
	MQTTClient_message* msg = NULL;
	struct server server_a;
	struct server server_b;
	char* topicName = NULL;
	int topicLen = 0;
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	set_step(0);

	rc = start_server(&server_a, script_client_a);
	assert("server A started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;
	rc = start_server(&server_b, script_client_b);
	assert("server B started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
	{
		set_step(3);
		goto stop_a;
	}

	if ((rc = create_client(&a, &server_a, "websocket client A")) == MQTTCLIENT_SUCCESS)
		rc = create_client(&b, &server_b, "websocket client B");
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTCLIENT_SUCCESS && (rc = connect_client(a)) == MQTTCLIENT_SUCCESS)
		rc = connect_client(b);
	assert("good rc from connect", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
	{
		set_step(3);
		goto destroy;
	}

	/* client A receives part of its PUBLISH: no message yet */
	set_step(1);
	rc = MQTTClient_receive(a, &topicName, &topicLen, &msg, 1000L);
	assert("no message for client A yet", rc == MQTTCLIENT_SUCCESS && msg == NULL, "rc was %d, message %p\n",
		rc, (void*)msg);
	if (msg)
	{
		MQTTClient_freeMessage(&msg);
		MQTTClient_free(topicName);
	}

	/* client B receives a ping and a whole PUBLISH */
	set_step(2);
	check_receive(b, "B", "t/b", "data for client B");

	/* client A receives the rest of its PUBLISH */
	set_step(3);
	check_receive(a, "A", "t/a", "data for client A");

	MQTTClient_disconnect(a, 0);
	MQTTClient_disconnect(b, 0);
destroy:
	MQTTClient_destroy(&a);
	MQTTClient_destroy(&b);
	stop_server(&server_b);
	assert("server B succeeded", server_b.error == NULL, "server B error: %s\n", server_b.error);
	assert("pongs", server_b.pongs == 1, "%d pongs as expected, expected 1\n", server_b.pongs);
stop_a:
	stop_server(&server_a);
	assert("server A succeeded", server_a.error == NULL, "server A error: %s\n", server_a.error);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3, test4, test5};
	int i;

	getopts(argc, argv);
	signal(SIGPIPE, SIG_IGN);

	if (options.test_no == 0)
	{
		for (i = 1; i < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])); ++i)
			rc += test_funcs[i](options);
	}
	else if (options.test_no < (int)(sizeof(test_funcs) / sizeof(test_funcs[0])))
		rc = test_funcs[options.test_no](options);
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
