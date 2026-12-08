/*******************************************************************************
 * Copyright (c) 2026 Roy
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
 *    Roy - initial implementation, with the scenario from issue 1749
 *******************************************************************************/

/**
 * @file
 * Test for issue 1749: MQTTAsync_disconnect sends a DISCONNECT packet.
 *
 * An application's MQTTAsync_disconnect must send DISCONNECT before it closes the
 * connection, so that the server discards the will, and with MQTT 5 it must carry the
 * reason code the application asked for. MQTTAsync_destroy of a connected client closes
 * the connection without a DISCONNECT, so that the server publishes the will (issue 1188).
 *
 * The test runs a minimal MQTT server of its own, in a thread, so no broker is needed.
 * It records the DISCONNECT packets it receives and when the connection is closed.
 */

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if defined(_WIN32)
#include <sys/timeb.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
typedef HANDLE thread_t;
#define BAD_SOCKET INVALID_SOCKET
#define close_socket closesocket
#define SHUT_RDWR SD_BOTH
#define snprintf _snprintf
#else
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>
typedef int sock_t;
typedef pthread_t thread_t;
#define BAD_SOCKET (-1)
#define close_socket close
#endif

#include "MQTTAsync.h"

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  run test n (default all)\n");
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
#if defined(_WIN32)
	struct timeb ts;
#else
	struct timeval ts;
#endif
	struct tm *timeinfo;

	if (LOGA_level == LOGA_DEBUG && options.verbose == 0)
	  return;

#if defined(_WIN32)
	ftime(&ts);
	timeinfo = localtime(&ts.time);
#else
	gettimeofday(&ts, NULL);
	timeinfo = localtime(&ts.tv_sec);
#endif
	strftime(msg_buf, 80, "%Y%m%d %H%M%S", timeinfo);
#if defined(_WIN32)
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3hu ", ts.millitm);
#else
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", (unsigned long)(ts.tv_usec / 1000L));
#endif

	va_start(args, format);
	vsnprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), format, args);
	va_end(args);

	printf("%s\n", msg_buf);
	fflush(stdout);
}

void MySleep(long milliseconds)
{
#if defined(_WIN32)
	Sleep(milliseconds);
#else
	usleep(milliseconds*1000);
#endif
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


/*
 * A minimal MQTT server for one connection: it accepts the CONNECT, answers PINGREQ,
 * and records the DISCONNECT packets it receives, and when the connection is closed.
 */
struct server
{
	sock_t listen_fd;
	volatile sock_t fd;        /* the connection, or BAD_SOCKET */
	char uri[64];
	thread_t thread;
	volatile int mqtt_version; /* the protocol level of the CONNECT */
	volatile int disconnects;  /* DISCONNECT packets received */
	volatile int reason_code;  /* the reason code of the last DISCONNECT */
	volatile int closed;       /* the connection has been closed */
} server;

/* read one packet, returning its first byte in type and its contents in buf */
static int read_packet(sock_t fd, unsigned char* type, unsigned char* buf, int buflen, int* len)
{
	unsigned char b;
	int multiplier = 1, got = 0;

	*len = 0;
	if (recv(fd, (char*)type, 1, 0) != 1)
		return -1;
	do
	{
		if (recv(fd, (char*)&b, 1, 0) != 1)
			return -1;
		*len += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	if (*len > buflen)
		return -1;
	while (got < *len)
	{
		int n = (int)recv(fd, (char*)buf + got, *len - got, 0);
		if (n <= 0)
			return -1;
		got += n;
	}
	return 0;
}

#if defined(_WIN32)
static DWORD WINAPI server_thread(LPVOID arg)
#else
static void* server_thread(void* arg)
#endif
{
	struct server* s = (struct server*)arg;
	sock_t fd;

	if ((fd = accept(s->listen_fd, NULL, NULL)) != BAD_SOCKET)
	{
		unsigned char type;
		unsigned char buf[1024];
		int len = 0;

		s->fd = fd;
		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT */
			{
				/* the variable header starts with the protocol name "MQTT", then the level */
				s->mqtt_version = (len > 6) ? buf[6] : 0;
				MyLog(LOGA_DEBUG, "server: CONNECT, protocol level %d", s->mqtt_version);
				if (s->mqtt_version >= MQTTVERSION_5)
				{
					/* flags, reason code success, no properties */
					unsigned char connack[] = {0x20, 0x03, 0x00, 0x00, 0x00};
					send(fd, (char*)connack, sizeof(connack), 0);
				}
				else
				{
					unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};
					send(fd, (char*)connack, sizeof(connack), 0);
				}
			}
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, (char*)pingresp, sizeof(pingresp), 0);
			}
			else if ((type >> 4) == 14) /* DISCONNECT */
			{
				/* with MQTT 5, a DISCONNECT with no reason code means success */
				s->reason_code = (len > 0) ? buf[0] : MQTTREASONCODE_NORMAL_DISCONNECTION;
				s->disconnects++;
				MyLog(LOGA_DEBUG, "server: DISCONNECT, reason code %d", s->reason_code);
			}
		}
		s->fd = BAD_SOCKET;
		close_socket(fd);
		s->closed = 1;
		MyLog(LOGA_DEBUG, "server: connection closed");
	}
#if defined(_WIN32)
	return 0;
#else
	return NULL;
#endif
}

static int start_server(struct server* s)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	s->fd = BAD_SOCKET;
	s->mqtt_version = 0;
	s->disconnects = 0;
	s->reason_code = -1;
	s->closed = 0;
	if ((s->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) == BAD_SOCKET)
		return -1;
	setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, (char*)&on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;
	if (bind(s->listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
		listen(s->listen_fd, 5) != 0 ||
		getsockname(s->listen_fd, (struct sockaddr*)&addr, &len) != 0)
		return -1;
	snprintf(s->uri, sizeof(s->uri), "tcp://127.0.0.1:%d", ntohs(addr.sin_port));
#if defined(_WIN32)
	return ((s->thread = CreateThread(NULL, 0, server_thread, s, 0, NULL)) == NULL) ? -1 : 0;
#else
	return pthread_create(&s->thread, NULL, server_thread, s);
#endif
}

static void stop_server(struct server* s)
{
	if (s->listen_fd != BAD_SOCKET)
	{
		sock_t fd = s->fd;

		if (fd != BAD_SOCKET)
			shutdown(fd, SHUT_RDWR);
		shutdown(s->listen_fd, SHUT_RDWR);
		close_socket(s->listen_fd);
#if defined(_WIN32)
		WaitForSingleObject(s->thread, INFINITE);
		CloseHandle(s->thread);
#else
		pthread_join(s->thread, NULL);
#endif
		s->listen_fd = BAD_SOCKET;
	}
}


struct
{
	volatile int connect_success;
	volatile int connect_failure;
	volatile int disconnect_success;
	volatile int disconnect_failure;
} results;

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	MyLog(LOGA_DEBUG, "In connect onSuccess callback");
	results.connect_success++;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_DEBUG, "In connect onFailure callback, code %d", response ? response->code : 0);
	results.connect_failure++;
}

void onConnect5(void* context, MQTTAsync_successData5* response)
{
	MyLog(LOGA_DEBUG, "In connect onSuccess5 callback");
	results.connect_success++;
}

void onConnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	MyLog(LOGA_DEBUG, "In connect onFailure5 callback, code %d", response ? response->code : 0);
	results.connect_failure++;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	MyLog(LOGA_DEBUG, "In disconnect onSuccess callback");
	results.disconnect_success++;
}

void onDisconnectFailure(void* context, MQTTAsync_failureData* response)
{
	MyLog(LOGA_DEBUG, "In disconnect onFailure callback, code %d", response ? response->code : 0);
	results.disconnect_failure++;
}

/* wait up to timeout milliseconds for *value to reach at least target */
static int wait_for(volatile int* value, int target, long timeout)
{
	long waited = 0;

	while (*value < target && waited < timeout)
	{
		MySleep(50L);
		waited += 50L;
	}
	return *value >= target;
}


enum how_to_close { CLOSE_BY_DISCONNECT, CLOSE_BY_DESTROY };

/*
 * Connect to the test server with a will, using the given MQTT version, and then either
 * disconnect, with the given reason code for MQTT 5, or destroy the client while it is
 * still connected. Check whether the server received a DISCONNECT, and its reason code.
 */
static int disconnect_test(char* testname, int mqtt_version, enum how_to_close how,
		enum MQTTReasonCodes reason_code)
{
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	MQTTAsync_willOptions wopts = MQTTAsync_willOptions_initializer;
	int rc;

	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	memset(&results, '\0', sizeof(results));

	rc = start_server(&server);
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	createOpts.MQTTVersion = mqtt_version;
	rc = MQTTAsync_createWithOptions(&c, server.uri, "issue1749", MQTTCLIENT_PERSISTENCE_NONE,
			NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	MQTTAsync_setCallbacks(c, NULL, NULL, messageArrived, NULL);

	if (mqtt_version >= MQTTVERSION_5)
	{
		/* MQTT 5 uses clean start, not clean session */
		opts = opts5;
		opts.onSuccess5 = onConnect5;
		opts.onFailure5 = onConnectFailure5;
	}
	else
	{
		opts.MQTTVersion = mqtt_version;
		opts.onSuccess = onConnect;
		opts.onFailure = onConnectFailure;
	}
	wopts.topicName = "issue1749/will";
	wopts.message = "will message";
	wopts.qos = 1;
	opts.will = &wopts;
	opts.keepAliveInterval = 20;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto exit;
	wait_for(&results.connect_success, 1, 5000L);
	assert("connected", results.connect_success == 1, "connect success %d, failure %d\n",
			results.connect_success, results.connect_failure);
	assert("server got a CONNECT of the right version", server.mqtt_version == mqtt_version,
			"protocol level was %d\n", server.mqtt_version);
	if (failures)
		goto exit;

	if (how == CLOSE_BY_DISCONNECT)
	{
		/* version 1 of the options, which has the reason code */
		MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer5;

		dopts.timeout = 1000;
		dopts.onSuccess = onDisconnect;
		dopts.onFailure = onDisconnectFailure;
		dopts.reasonCode = reason_code;
		rc = MQTTAsync_disconnect(c, &dopts);
		assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		wait_for(&results.disconnect_success, 1, 5000L);
		assert("disconnected", results.disconnect_success == 1, "disconnect success %d, failure %d\n",
				results.disconnect_success, results.disconnect_failure);
		wait_for(&server.closed, 1, 5000L);
		assert("server saw the connection closed", server.closed, "closed %d\n", server.closed);
		assert("server got one DISCONNECT", server.disconnects == 1,
				"DISCONNECT packets received %d\n", server.disconnects);
		if (mqtt_version >= MQTTVERSION_5)
			assert("DISCONNECT has the reason code asked for", server.reason_code == reason_code,
					"reason code was %d, expected %d\n", server.reason_code, reason_code);
	}
	else
	{
		MQTTAsync_destroy(&c);
		c = NULL;
		wait_for(&server.closed, 1, 5000L);
		assert("server saw the connection closed", server.closed, "closed %d\n", server.closed);
		assert("server got no DISCONNECT, so the will is published", server.disconnects == 0,
				"DISCONNECT packets received %d\n", server.disconnects);
	}

exit:
	if (c)
		MQTTAsync_destroy(&c);
	stop_server(&server);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int run_test(int test_no)
{
	switch (test_no)
	{
	case 1:
		return disconnect_test("test1749-1 - MQTT 3.1.1 MQTTAsync_disconnect sends DISCONNECT",
				MQTTVERSION_3_1_1, CLOSE_BY_DISCONNECT, MQTTREASONCODE_NORMAL_DISCONNECTION);
	case 2:
		return disconnect_test("test1749-2 - MQTT 5 MQTTAsync_disconnect sends DISCONNECT",
				MQTTVERSION_5, CLOSE_BY_DISCONNECT, MQTTREASONCODE_NORMAL_DISCONNECTION);
	case 3:
		return disconnect_test("test1749-3 - MQTT 5 MQTTAsync_disconnect sends the reason code",
				MQTTVERSION_5, CLOSE_BY_DISCONNECT, MQTTREASONCODE_DISCONNECT_WITH_WILL_MESSAGE);
	case 4:
		return disconnect_test("test1749-4 - MQTT 3.1.1 MQTTAsync_destroy sends no DISCONNECT",
				MQTTVERSION_3_1_1, CLOSE_BY_DESTROY, MQTTREASONCODE_NORMAL_DISCONNECTION);
	case 5:
		return disconnect_test("test1749-5 - MQTT 5 MQTTAsync_destroy sends no DISCONNECT",
				MQTTVERSION_5, CLOSE_BY_DESTROY, MQTTREASONCODE_NORMAL_DISCONNECTION);
	}
	return 0;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 5; /* the number of test cases */
	int i;
#if defined(_WIN32)
	WSADATA wsaData;

	WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

	getopts(argc, argv);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);

	if (options.test_no == 0)
	{
		for (i = 1; i <= count; ++i)
			rc += run_test(i);
	}
	else if (options.test_no > 0 && options.test_no <= count)
		rc = run_test(options.test_no);
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");
#if defined(_WIN32)
	WSACleanup();
#endif
	return rc;
}
