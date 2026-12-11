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
 * Test that the synchronous client, used without callbacks, frees a DISCONNECT sent by an
 * MQTT 5 server, and closes the connection (Eclipse security report #1328: MQTTClient_cycle
 * returned the DISCONNECT packet and MQTTClient_receive and MQTTClient_yield ignored it, so
 * it was never freed).
 * Client c connects, then client d connects with the same client id, so the server
 * sends DISCONNECT with reason code 0x8E (session taken over) to client c.
 * Test 1: client c is waiting in MQTTClient_receive (d is a raw socket outside the library)
 * Test 2: client c is calling MQTTClient_yield (d is a raw socket outside the library)
 * Test 3: d is another MQTTClient, so the DISCONNECT is read while d's connect waits for its CONNACK
 * All tests check that client c isn't connected afterwards, and that no memory is left
 * unfreed when the library terminates.
 */

#include "MQTTClient.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netdb.h>
#define SOCKET int
#define INVALID_SOCKET -1
#define closesocket close
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define snprintf _snprintf
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>  1: DISCONNECT read by MQTTClient_receive; 2: by MQTTClient_yield;\n"
	       "                 3: while another client connects (default all)\n");
	printf("  --connection <uri>  broker to connect to (default tcp://localhost:1883)\n");
	printf("  --verbose\n");
	exit(EXIT_FAILURE);
}

struct Options
{
	char* connection;
	int verbose;
	int test_no;
} options =
{
	"tcp://localhost:1883",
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
		else if (strcmp(argv[count], "--connection") == 0)
		{
			if (++count < argc)
				options.connection = argv[count];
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
#include <sys/timeb.h>
void MyLog(int LOGA_level, char* format, ...)
{
	static char msg_buf[256];
	va_list args;
#if defined(_WIN32) || defined(_WINDOWS)
	struct timeb ts;
#else
	struct timeval ts;
#endif
	struct tm *timeinfo;

	if (LOGA_level == LOGA_DEBUG && options.verbose == 0)
	  return;

#if defined(_WIN32) || defined(_WINDOWS)
	ftime(&ts);
	timeinfo = localtime(&ts.time);
#else
	gettimeofday(&ts, NULL);
	timeinfo = localtime(&ts.tv_sec);
#endif
	strftime(msg_buf, 80, "%Y%m%d %H%M%S", timeinfo);

#if defined(_WIN32) || defined(_WINDOWS)
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3hu ", ts.millitm);
#else
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", ts.tv_usec / 1000L);
#endif

	va_start(args, format);
	vsnprintf(&msg_buf[strlen(msg_buf)], sizeof(msg_buf) - strlen(msg_buf), format, args);
	va_end(args);

	printf("%s\n", msg_buf);
	fflush(stdout);
}

void MySleep(long milliseconds)
{
#if defined(_WIN32) || defined(_WINDOWS)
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


int heap_errors = 0;

void traceCallback(enum MQTTCLIENT_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Some memory not freed") || strstr(message, "Failed to remove heap item"))
	{
		MyLog(LOGA_INFO, "Heap error: %s", message);
		++heap_errors;
	}
	else if (strstr(message, "Heap element size"))
		MyLog(LOGA_INFO, "%s", message);
}


/**
 * Connect to the server outside the library, with an MQTT 5 CONNECT for clientid, so that the
 * server takes over the session of the library client with that id.
 * @return the socket, or INVALID_SOCKET
 */
SOCKET raw_connect(char* clientid)
{
	char host[256] = "localhost";
	char* port = "1883";
	char* start = strstr(options.connection, "://");
	char* colon = NULL;
	struct addrinfo hints, *res = NULL, *ai = NULL;
	unsigned char buf[300];
	size_t idlen = strlen(clientid), len = 0;
	SOCKET s = INVALID_SOCKET;
	char portbuf[16];

	start = start ? start + 3 : options.connection;
	if ((colon = strrchr(start, ':')) != NULL && (size_t)(colon - start) < sizeof(host))
	{
		memcpy(host, start, colon - start);
		host[colon - start] = '\0';
		snprintf(portbuf, sizeof(portbuf), "%s", colon + 1);
		port = portbuf;
	}
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host, port, &hints, &res) != 0 || res == NULL)
		return INVALID_SOCKET;
	for (ai = res; ai != NULL && s == INVALID_SOCKET; ai = ai->ai_next)
	{
		s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (s != INVALID_SOCKET && connect(s, ai->ai_addr, (int)ai->ai_addrlen) != 0)
		{
			closesocket(s);
			s = INVALID_SOCKET;
		}
	}
	freeaddrinfo(res);
	if (s == INVALID_SOCKET || idlen > 200)
		return s;

	buf[len++] = 0x10; /* CONNECT */
	buf[len++] = (unsigned char)(13 + idlen); /* remaining length */
	buf[len++] = 0; buf[len++] = 4;
	memcpy(&buf[len], "MQTT", 4); len += 4;
	buf[len++] = 5; /* MQTT 5 */
	buf[len++] = 0x02; /* clean start */
	buf[len++] = 0; buf[len++] = 60; /* keepalive */
	buf[len++] = 0; /* no properties */
	buf[len++] = (unsigned char)(idlen >> 8); buf[len++] = (unsigned char)(idlen & 0xFF);
	memcpy(&buf[len], clientid, idlen); len += idlen;
	if (send(s, (const char*)buf, (int)len, 0) != (int)len)
	{
		closesocket(s);
		return INVALID_SOCKET;
	}
	recv(s, (char*)buf, sizeof(buf), 0); /* the CONNACK */
	return s;
}


void raw_disconnect(SOCKET s)
{
	const char disconnect[] = {(char)0xE0, 0};

	send(s, disconnect, sizeof(disconnect), 0);
	closesocket(s);
}


int run_test(char* testname, int mode)
{
	MQTTClient c = NULL, d = NULL;
	MQTTClient_createOptions createOpts = MQTTClient_createOptions_initializer;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer5;
	MQTTResponse response = MQTTResponse_initializer;
	char* clientid = "sync server disconnect no callbacks";
	int rc = MQTTCLIENT_SUCCESS, i;
	SOCKET raw = INVALID_SOCKET;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = heap_errors = 0;
	MQTTClient_setTraceCallback(traceCallback);
	MQTTClient_setTraceLevel(MQTTCLIENT_TRACE_ERROR);

	createOpts.MQTTVersion = MQTTVERSION_5;
	rc = MQTTClient_createWithOptions(&c, options.connection, clientid, MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create c", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	rc = MQTTClient_createWithOptions(&d, options.connection, clientid, MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create d", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (c == NULL || d == NULL)
		goto destroy;

	opts.cleanstart = 1;
	response = MQTTClient_connect5(c, &opts, NULL, NULL);
	assert("client c connected", response.reasonCode == MQTTREASONCODE_SUCCESS, "reason code was %d\n", response.reasonCode);
	MQTTResponse_free(response);
	if (!MQTTClient_isConnected(c))
		goto destroy;

	/* connecting with the same client id makes the server disconnect client c */
	if (mode == 3)
	{
		response = MQTTClient_connect5(d, &opts, NULL, NULL);
		assert("client d connected", response.reasonCode == MQTTREASONCODE_SUCCESS, "reason code was %d\n", response.reasonCode);
		MQTTResponse_free(response);
	}
	else
	{
		raw = raw_connect(clientid);
		assert("raw client d connected", raw != INVALID_SOCKET, "socket was %d\n", (int)raw);
		MySleep(100); /* for the DISCONNECT to arrive */
	}

	/* client c reads the DISCONNECT, if it hasn't already */
	i = 0;
	do
	{
		if (mode != 2)
		{
			char* topicName = NULL;
			int topicLen = 0;
			MQTTClient_message* message = NULL;

			rc = MQTTClient_receive(c, &topicName, &topicLen, &message, 100);
			if (message)
				MQTTClient_freeMessage(&message);
			if (topicName)
				MQTTClient_free(topicName);
		}
		else
			MQTTClient_yield();
	}
	while (++i < 50 && MQTTClient_isConnected(c));
	MyLog(LOGA_INFO, "client c connected %d after %d calls, last rc %d", MQTTClient_isConnected(c), i, rc);
	assert("client c not connected", MQTTClient_isConnected(c) == 0, "isConnected was %d\n", MQTTClient_isConnected(c));
	if (mode != 2)
		assert("receive reports the connection's loss", rc == MQTTCLIENT_DISCONNECTED, "rc was %d\n", rc);

	if (mode == 3)
		MQTTClient_disconnect5(d, 0, MQTTREASONCODE_SUCCESS, NULL);
	else if (raw != INVALID_SOCKET)
		raw_disconnect(raw);

destroy:
	/* the library terminates when the last client is destroyed, and reports any memory not freed */
	if (c)
		MQTTClient_destroy(&c);
	if (d)
		MQTTClient_destroy(&d);
	assert("no memory left unfreed", heap_errors == 0, "%d heap errors\n", heap_errors);
	MQTTClient_setTraceCallback(NULL);

	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}

int test1(struct Options options)
{
	return run_test("test_sync_server_disconnect-1 - DISCONNECT read by MQTTClient_receive", 1);
}

int test2(struct Options options)
{
	return run_test("test_sync_server_disconnect-2 - DISCONNECT read by MQTTClient_yield", 2);
}

int test3(struct Options options)
{
	return run_test("test_sync_server_disconnect-3 - DISCONNECT read while another client connects", 3);
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1, test2, test3};
	int i;

	getopts(argc, argv);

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
