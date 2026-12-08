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
 * Test for issue 1749: MQTTAsync_disconnect() didn't send DISCONNECT.
 *
 * Since the change that let the library choose whether to send DISCONNECT when it closes a
 * connection, the close at the end of an application's MQTTAsync_disconnect() didn't send it.
 * The broker saw a lost connection and published the client's will after every normal
 * disconnect, and in MQTT 5 the reason code and properties given to MQTTAsync_disconnect()
 * never reached the broker.
 *
 * An application's disconnect now sends DISCONNECT. MQTTAsync_destroy() of a connected client
 * still doesn't, so the will is published, as issue 1188 asks.
 *
 * The test runs its own minimal MQTT server in a thread, which records any DISCONNECT it
 * receives, and when the connection is closed. No broker is needed.
 */

#include "MQTTAsync.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>

#if !defined(_WINDOWS)
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>
#else
#include <windows.h>
#define snprintf _snprintf
#endif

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




#if !defined(_WINDOWS)

/*
 * A minimal MQTT server, enough for this test: it accepts connections one after the other,
 * answers CONNECT and PINGREQ, and records any DISCONNECT it receives, and when the client
 * closes the connection.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile int disconnects;   /* DISCONNECT packets received */
	volatile int reason_code;   /* the reason code of the last DISCONNECT, 0 if it had none */
	volatile int props_len;     /* the property length of the last DISCONNECT, 0 if it had none */
	volatile int closed;        /* the client has closed the connection */
} server = {-1, 0};

/* read one packet, returning its first byte in type and its contents in buf */
int read_packet(int fd, unsigned char* type, unsigned char* buf, int buflen, int* len)
{
	unsigned char b;
	int multiplier = 1, got = 0;

	*len = 0;
	if (recv(fd, type, 1, 0) != 1)
		return -1;
	do
	{
		if (recv(fd, &b, 1, 0) != 1)
			return -1;
		*len += (b & 127) * multiplier;
		multiplier *= 128;
	} while (b & 128);
	if (*len > buflen)
		return -1;
	while (got < *len)
	{
		int n = (int)recv(fd, buf + got, (size_t)(*len - got), 0);
		if (n <= 0)
			return -1;
		got += n;
	}
	return 0;
}

void* server_thread(void* arg)
{
	int fd;

	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char type;
		unsigned char buf[1024];
		int len = 0;
		int version = 4;

		while (read_packet(fd, &type, buf, sizeof(buf), &len) == 0)
		{
			if ((type >> 4) == 1) /* CONNECT: the protocol level follows the protocol name "MQTT" */
			{
				unsigned char connack[] = {0x20, 0x02, 0x00, 0x00, 0x00};

				version = buf[6];
				if (version == 5)
					connack[1] = 0x03; /* with an empty property length */
				send(fd, connack, connack[1] + 2, 0);
			}
			else if ((type >> 4) == 12) /* PINGREQ */
			{
				unsigned char pingresp[] = {0xD0, 0x00};
				send(fd, pingresp, sizeof(pingresp), 0);
			}
			else if ((type >> 4) == 14) /* DISCONNECT: record it, and wait for the client to close */
			{
				server.reason_code = (len > 0) ? buf[0] : 0;
				server.props_len = (len > 1) ? buf[1] : 0; /* short enough for one byte in this test */
				server.disconnects++;
			}
		}
		close(fd);
		server.closed = 1;
	}
	return NULL;
}

int start_server(void)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int on = 1;

	if ((server.listen_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
		return -1;
	setsockopt(server.listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	memset(&addr, '\0', sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;
	if (bind(server.listen_fd, (struct sockaddr*)&addr, sizeof(addr)) != 0 ||
		listen(server.listen_fd, 5) != 0 ||
		getsockname(server.listen_fd, (struct sockaddr*)&addr, &len) != 0)
		return -1;
	server.port = ntohs(addr.sin_port);
	return pthread_create(&server.thread, NULL, server_thread, NULL);
}

void stop_server(void)
{
	if (server.listen_fd >= 0)
	{
		shutdown(server.listen_fd, SHUT_RDWR);
		close(server.listen_fd);
		pthread_join(server.thread, NULL);
		server.listen_fd = -1;
	}
}


volatile int connected = 0;
volatile int disconnected = 0;
volatile int connection_lost = 0;

void connectionLost(void* context, char* cause)
{
	connection_lost++;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	connected = 1;
}

void onConnect5(void* context, MQTTAsync_successData5* response)
{
	connected = 1;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	connected = -1;
}

void onConnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	connected = -1;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	disconnected = 1;
}

void onDisconnect5(void* context, MQTTAsync_successData5* response)
{
	disconnected = 1;
}

void onDisconnectFailure(void* context, MQTTAsync_failureData* response)
{
	disconnected = -1;
}

void onDisconnectFailure5(void* context, MQTTAsync_failureData5* response)
{
	disconnected = -1;
}


#define DISCONNECT_APP 0      /* the application calls MQTTAsync_disconnect() */
#define DESTROY_CONNECTED 1   /* the application calls MQTTAsync_destroy() while connected */

struct test_case
{
	char* description;
	int mqtt_version;
	int how;
	int reason_code;      /* MQTT 5: the reason code to disconnect with */
	int user_property;    /* MQTT 5: add a user property to the disconnect */
	int expect_disconnect;
} test_cases[] =
{
	{NULL},
	{"MQTT 3.1.1 disconnect sends DISCONNECT", MQTTVERSION_3_1_1, DISCONNECT_APP, 0, 0, 1},
	{"MQTT 5 disconnect sends DISCONNECT", MQTTVERSION_5, DISCONNECT_APP, 0, 0, 1},
	{"MQTT 5 disconnect sends the reason code and properties", MQTTVERSION_5, DISCONNECT_APP, 0x04, 1, 1},
	{"MQTT 3.1.1 destroy while connected doesn't send DISCONNECT", MQTTVERSION_3_1_1, DESTROY_CONNECTED, 0, 0, 0},
	{"MQTT 5 destroy while connected doesn't send DISCONNECT", MQTTVERSION_5, DESTROY_CONNECTED, 0, 0, 0},
};

#endif /* !_WINDOWS */


int run_test(int test_no)
{
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping test1749 %d on Windows", test_no);
	return 0;
#else
	struct test_case* t = &test_cases[test_no];
	MQTTAsync c = NULL;
	MQTTAsync_createOptions createOpts = MQTTAsync_createOptions_initializer;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions opts5 = MQTTAsync_connectOptions_initializer5;
	MQTTAsync_connectOptions* connopts = (t->mqtt_version == MQTTVERSION_5) ? &opts5 : &opts;
	MQTTAsync_willOptions will = MQTTAsync_willOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_disconnectOptions dopts5 = MQTTAsync_disconnectOptions_initializer5;
	MQTTProperty property;
	char testname[160];
	char uri[64];
	int rc, count;

	snprintf(testname, sizeof(testname), "test1749-%d - %s", test_no, t->description);
	MyLog(LOGA_INFO, "Starting %s", testname);
	failures = 0;
	connected = disconnected = connection_lost = 0;

	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;
	server.disconnects = server.reason_code = server.props_len = server.closed = 0;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	createOpts.MQTTVersion = t->mqtt_version;
	rc = MQTTAsync_createWithOptions(&c, uri, "issue1749", MQTTCLIENT_PERSISTENCE_NONE, NULL, &createOpts);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);

	will.topicName = "issue1749/will";
	will.message = "will published";
	connopts->will = &will;
	connopts->keepAliveInterval = 20;
	if (t->mqtt_version == MQTTVERSION_5)
	{
		connopts->onSuccess5 = onConnect5;
		connopts->onFailure5 = onConnectFailure5;
	}
	else
	{
		connopts->MQTTVersion = t->mqtt_version;
		connopts->onSuccess = onConnect;
		connopts->onFailure = onConnectFailure;
	}
	rc = MQTTAsync_connect(c, connopts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	count = 0;
	while (connected == 0 && ++count < 100)
		MySleep(100);
	assert("connected", connected == 1, "connected %d\n", connected);
	if (connected != 1)
		goto destroy;

	if (t->how == DISCONNECT_APP)
	{
		if (t->mqtt_version == MQTTVERSION_5)
		{
			dopts5.onSuccess5 = onDisconnect5;
			dopts5.onFailure5 = onDisconnectFailure5;
			dopts5.reasonCode = t->reason_code;
			if (t->user_property)
			{
				property.identifier = MQTTPROPERTY_CODE_USER_PROPERTY;
				property.value.data.data = "test";
				property.value.data.len = (int)strlen(property.value.data.data);
				property.value.value.data = "1749";
				property.value.value.len = (int)strlen(property.value.value.data);
				MQTTProperties_add(&dopts5.properties, &property);
			}
			rc = MQTTAsync_disconnect(c, &dopts5);
		}
		else
		{
			dopts.onSuccess = onDisconnect;
			dopts.onFailure = onDisconnectFailure;
			rc = MQTTAsync_disconnect(c, &dopts);
		}
		assert("good rc from disconnect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
		count = 0;
		while (disconnected == 0 && ++count < 50)
			MySleep(100);
		assert("disconnect completed", disconnected == 1, "disconnected %d\n", disconnected);
		MQTTProperties_free(&dopts5.properties);
	}
	else
	{
		MQTTAsync_destroy(&c);
		c = NULL;
	}

	count = 0;
	while (server.closed == 0 && ++count < 50)
		MySleep(100);
	MyLog(LOGA_INFO, "server: %d DISCONNECTs, reason code %d, property length %d, closed %d",
			server.disconnects, server.reason_code, server.props_len, server.closed);
	assert("connection closed", server.closed == 1, "closed %d\n", server.closed);
	if (t->expect_disconnect)
	{
		assert("DISCONNECT sent", server.disconnects == 1, "%d DISCONNECTs received\n", server.disconnects);
		if (t->mqtt_version == MQTTVERSION_5)
		{
			assert("reason code sent", server.reason_code == t->reason_code,
					"reason code was %d\n", server.reason_code);
			assert("properties sent", (server.props_len > 0) == (t->user_property != 0),
					"property length was %d\n", server.props_len);
		}
	}
	else
		assert("no DISCONNECT sent", server.disconnects == 0, "%d DISCONNECTs received\n", server.disconnects);
	assert("connectionLost not called", connection_lost == 0, "connectionLost called %d times\n", connection_lost);

destroy:
	if (c)
		MQTTAsync_destroy(&c);
stop:
	stop_server();
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
#endif
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 5; /* the number of test cases */
	int i;

	getopts(argc, argv);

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
	return rc;
}
