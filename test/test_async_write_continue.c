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
 * Test that the asynchronous client finds the client for a continued write safely
 * (Eclipse security report #1307).
 *
 * When part of a packet was still to be written, the receive thread called
 * MQTTAsync_writeContinue from Socket_getReadySocket without mqttasync_mutex, and it searched
 * MQTTAsync_handles, while other threads could add clients to the list, or remove and free them
 * in MQTTAsync_destroy, holding only mqttasync_mutex.
 *
 * The test runs its own minimal MQTT server in a thread, which reads slowly, so that the large
 * messages client A publishes to it are written in parts. Meanwhile the main thread creates and
 * destroys other clients. Run with AddressSanitizer or ThreadSanitizer to see the race: without
 * them, the test passes unless the library crashes or reports a heap error. No broker is needed.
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
	printf("  --test_no <n>  1: create and destroy clients during partial writes (default all)\n");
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

#define MESSAGE_SIZE (4 * 1024 * 1024)
#define RUN_SECONDS 3
#define MESSAGES 8 /* more than the socket buffers hold, at the slow reading rate, for RUN_SECONDS */

/*
 * A minimal MQTT server, enough for this test: it accepts connections one after the other,
 * answers CONNECT, and then reads everything else slowly and throws it away.
 */
struct
{
	int listen_fd;
	int port;
	pthread_t thread;
	volatile long bytes_read;
	volatile int stopping;
	volatile int fast;          /* read as fast as possible */
} server = {-1, 0};

void* server_thread(void* arg)
{
	int fd;

	while ((fd = accept(server.listen_fd, NULL, NULL)) >= 0)
	{
		unsigned char buf[4096];
		unsigned char connack[] = {0x20, 0x02, 0x00, 0x00};
		int connected = 0;
		ssize_t n;

		while (!server.stopping && (n = recv(fd, buf, sizeof(buf), 0)) > 0)
		{
			if (!connected && (buf[0] >> 4) == 1) /* CONNECT, assumed to arrive in one read */
			{
				send(fd, connack, sizeof(connack), 0);
				connected = 1;
			}
			server.bytes_read += (long)n;
			if (!server.fast)
				usleep(1000L); /* so that the client's writes are partial */
		}
		close(fd);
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
		server.stopping = 1;
		shutdown(server.listen_fd, SHUT_RDWR);
		close(server.listen_fd);
		pthread_join(server.thread, NULL);
		server.listen_fd = -1;
	}
}


struct
{
	volatile int connected;
	volatile int connection_lost;
	volatile int heap_errors;   /* bad frees and leaks reported in the trace by heap tracking */
	volatile int disconnected;
} results;

void trace_callback(enum MQTTASYNC_TRACE_LEVELS level, char* message)
{
	if (strstr(message, "Some memory not freed") || strstr(message, "Failed to remove heap item"))
	{
		MyLog(LOGA_INFO, "Heap error: %s", message);
		results.heap_errors++;
	}
	else if (strstr(message, "Heap element size"))
		MyLog(LOGA_INFO, "%s", message);
}

void connectionLost(void* context, char* cause)
{
	results.connection_lost++;
}

int messageArrived(void* context, char* topicName, int topicLen, MQTTAsync_message* message)
{
	MQTTAsync_freeMessage(&message);
	MQTTAsync_free(topicName);
	return 1;
}

void onConnect(void* context, MQTTAsync_successData* response)
{
	results.connected = 1;
}

void onConnectFailure(void* context, MQTTAsync_failureData* response)
{
	results.connected = -1;
}

void onDisconnect(void* context, MQTTAsync_successData* response)
{
	results.disconnected = 1;
}

#endif /* !_WINDOWS */


int test1(void)
{
#if defined(_WINDOWS)
	MyLog(LOGA_INFO, "Skipping test_async_write_continue on Windows");
	return 0;
#else
	char* testname = "test_async_write_continue-1 - create and destroy clients during partial writes";
	MQTTAsync c = NULL;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_disconnectOptions dopts = MQTTAsync_disconnectOptions_initializer;
	MQTTAsync_message msg = MQTTAsync_message_initializer;
	char uri[64];
	char* payload = NULL;
	time_t end;
	int rc, i, created = 0, published = 0;

	MyLog(LOGA_INFO, "Starting %s", testname);
	tests = failures = 0;
	memset((void*)&results, '\0', sizeof(results));
	server.stopping = server.fast = 0;

	MQTTAsync_setTraceCallback(trace_callback);
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);
	rc = start_server();
	assert("server started", rc == 0, "rc was %d\n", rc);
	if (rc != 0)
		goto exit;

	snprintf(uri, sizeof(uri), "tcp://127.0.0.1:%d", server.port);
	rc = MQTTAsync_create(&c, uri, "async write continue A", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("good rc from create", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;
	MQTTAsync_setCallbacks(c, NULL, connectionLost, messageArrived, NULL);

	opts.MQTTVersion = MQTTVERSION_3_1_1;
	opts.cleansession = 1;
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	rc = MQTTAsync_connect(c, &opts);
	assert("good rc from connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	for (i = 0; i < 500 && results.connected == 0; ++i)
		MySleep(10);
	assert("connected", results.connected == 1, "connected was %d\n", results.connected);
	if (results.connected != 1)
		goto destroy;

	payload = calloc(1, MESSAGE_SIZE);
	msg.payload = payload;
	msg.payloadlen = MESSAGE_SIZE;
	msg.qos = 0;
	for (i = 0; i < MESSAGES; ++i)
	{
		rc = MQTTAsync_sendMessage(c, "async write continue", &msg, NULL);
		if (rc == MQTTASYNC_SUCCESS)
			++published;
	}
	assert("messages published", published == MESSAGES, "%d published\n", published);

	/* other threads add clients to the list of clients, and remove and free them, while the
	 * receive thread continues client A's writes */
	end = time(NULL) + RUN_SECONDS;
	while (time(NULL) < end)
	{
		MQTTAsync d = NULL;

		if (MQTTAsync_create(&d, uri, "async write continue B", MQTTCLIENT_PERSISTENCE_NONE, NULL) == MQTTASYNC_SUCCESS)
		{
			++created;
			MQTTAsync_destroy(&d);
		}
	}
	MyLog(LOGA_INFO, "%d clients created and destroyed, server read %ld bytes", created, server.bytes_read);
	assert("clients created", created > 0, "created was %d\n", created);
	assert("writes still partial after the clients were created and destroyed",
			server.bytes_read < (long)published * MESSAGE_SIZE, "server read %ld bytes\n", server.bytes_read);
	assert("connectionLost not called", results.connection_lost == 0, "connectionLost called %d times\n",
			results.connection_lost);

	/* let the writes finish before disconnecting */
	server.fast = 1;
	for (i = 0; i < 1000 && server.bytes_read < (long)published * MESSAGE_SIZE; ++i)
		MySleep(10);
	MyLog(LOGA_INFO, "server read %ld bytes", server.bytes_read);
	assert("all messages written", server.bytes_read > (long)published * MESSAGE_SIZE,
			"server read %ld bytes\n", server.bytes_read);

	dopts.onSuccess = onDisconnect;
	rc = MQTTAsync_disconnect(c, &dopts);
	for (i = 0; i < 500 && results.disconnected == 0; ++i)
		MySleep(10);

destroy:
	/* the library terminates when the last client is destroyed, and reports any memory not freed */
	MQTTAsync_destroy(&c);
	assert("no bad frees or memory left unfreed", results.heap_errors == 0, "%d heap errors\n", results.heap_errors);
stop:
	stop_server();
exit:
	if (payload)
		free(payload);
	MQTTAsync_setTraceCallback(NULL);
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
#endif
}


int main(int argc, char** argv)
{
	int rc = 0;

	getopts(argc, argv);

	if (options.test_no == 0 || options.test_no == 1)
		rc = test1();
	else
		usage();

	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");
	return rc;
}
