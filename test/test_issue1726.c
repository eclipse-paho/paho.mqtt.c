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
 *    Ian Craggs - initial implementation, with the trigger described in PR 1726
 *******************************************************************************/

/**
 * @file
 * Test for PR 1726: a TLS connect when SSL_CTX_new() fails.
 *
 * SSLSocket_createContext() returned success when SSL_CTX_new() failed, so the SSL
 * context, which was NULL, was then used, and the client crashed. The client must
 * instead report a failed connect, and pass the OpenSSL error text to the
 * ssl_error_cb callback.
 *
 * SSL_CTX_new() fails with OpenSSL 3 when it can fetch no TLS ciphers. The test makes
 * that happen by pointing OPENSSL_CONF at a configuration which activates only the
 * "base" provider, before OpenSSL is initialized. Where that does not make
 * SSL_CTX_new() fail (LibreSSL, OpenSSL before 3), the test is skipped.
 *
 * The client connects to a TCP listener of the test's own, so no broker is needed.
 * The listener records whether any bytes arrive: there should be none, as there is no
 * SSL context to start a TLS handshake with.
 *
 * Built twice: for the asynchronous client, and with ISSUE1726_SYNC defined for the
 * synchronous client.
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

#include <openssl/ssl.h>
#include <openssl/err.h>

#if defined(ISSUE1726_SYNC)
#include "MQTTClient.h"
#define CLIENT_NAME "MQTTClient"
#else
#include "MQTTAsync.h"
#define CLIENT_NAME "MQTTAsync"
#endif

/* the exit code which CTest is told means "skipped" */
#define SKIPPED 77

#define OPENSSL_CONF_FILE "issue1726_openssl.cnf"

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
 * Make SSL_CTX_new() fail, by giving OpenSSL a configuration which activates only the
 * "base" provider, which has no TLS ciphers. This has to be done before OpenSSL is
 * initialized, which is when it reads its configuration.
 * Returns 1 if SSL_CTX_new() then fails, 0 if it does not, so the test can't be run.
 */
static int make_ssl_ctx_new_fail(void)
{
	FILE* f;
	SSL_CTX* ctx;

	if ((f = fopen(OPENSSL_CONF_FILE, "w")) == NULL)
	{
		MyLog(LOGA_INFO, "Could not write %s", OPENSSL_CONF_FILE);
		return 0;
	}
	fprintf(f, "openssl_conf = openssl_init\n"
			"[openssl_init]\n"
			"providers = provider_sect\n"
			"[provider_sect]\n"
			"base = base_sect\n"
			"[base_sect]\n"
			"activate = 1\n");
	fclose(f);
#if defined(_WIN32)
	_putenv_s("OPENSSL_CONF", OPENSSL_CONF_FILE);
#else
	setenv("OPENSSL_CONF", OPENSSL_CONF_FILE, 1);
#endif

#if (OPENSSL_VERSION_NUMBER >= 0x10100000L)
	ctx = SSL_CTX_new(TLS_client_method());
#else
	SSL_library_init();
	ctx = SSL_CTX_new(SSLv23_client_method());
#endif
	ERR_clear_error();
	if (ctx)
	{
		SSL_CTX_free(ctx);
		return 0;
	}
	return 1;
}


/*
 * A TCP listener standing in for a TLS server. It accepts one connection, and counts
 * the bytes received on it until the client closes it.
 */
struct server
{
	sock_t listen_fd;
	volatile sock_t fd;
	int port;
	char uri[64];
	thread_t thread;
	volatile int accepted;
	volatile int bytes_received;
} server;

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
		char buf[1024];
		int n;

		s->fd = fd;
		s->accepted = 1;
		while ((n = (int)recv(fd, buf, sizeof(buf), 0)) > 0)
		{
			s->bytes_received += n;
			MyLog(LOGA_DEBUG, "server: received %d bytes", n);
		}
		s->fd = BAD_SOCKET;
		close_socket(fd);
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
	s->accepted = 0;
	s->bytes_received = 0;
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
	s->port = ntohs(addr.sin_port);
	snprintf(s->uri, sizeof(s->uri), "ssl://127.0.0.1:%d", s->port);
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
	volatile int ssl_errors;     /* calls of the ssl_error_cb callback */
	char ssl_error[256];         /* the first error text it was given */
} results;

/* the ssl_error_cb callback, which OpenSSL's ERR_print_errors_cb() calls once for each error */
int ssl_error_cb(const char* str, size_t len, void* u)
{
	MyLog(LOGA_DEBUG, "In ssl_error_cb callback: %.*s", (int)len, str);
	if (results.ssl_errors++ == 0)
	{
		if (len >= sizeof(results.ssl_error))
			len = sizeof(results.ssl_error) - 1;
		memcpy(results.ssl_error, str, len);
		results.ssl_error[len] = '\0';
	}
	return 1;
}

#if !defined(ISSUE1726_SYNC)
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
#endif


/*
 * Connect over TLS when SSL_CTX_new() fails. The connect must fail, and not crash,
 * with the OpenSSL error text passed to ssl_error_cb, and without the client sending
 * anything to the server.
 */
static int ssl_ctx_new_failure(char* testname)
{
#if defined(ISSUE1726_SYNC)
	MQTTClient c;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	MQTTClient_SSLOptions sslopts = MQTTClient_SSLOptions_initializer;
#else
	MQTTAsync c;
	MQTTAsync_connectOptions opts = MQTTAsync_connectOptions_initializer;
	MQTTAsync_SSLOptions sslopts = MQTTAsync_SSLOptions_initializer;
#endif
	int rc;

	MyLog(LOGA_INFO, "Starting test %s", testname);
	memset(&results, '\0', sizeof(results));
	tests = failures = 0;

	rc = start_server(&server);
	assert("Start the TCP listener", rc == 0, "rc was %d\n", rc);
	if (failures)
		goto exit;
	MyLog(LOGA_DEBUG, "Listening at %s", server.uri);

	opts.keepAliveInterval = 20;
	opts.cleansession = 1;
	opts.connectTimeout = 10;
	opts.ssl = &sslopts;
	sslopts.enableServerCertAuth = 0;
	sslopts.ssl_error_cb = ssl_error_cb;
	sslopts.ssl_error_context = NULL;

#if defined(ISSUE1726_SYNC)
	rc = MQTTClient_create(&c, server.uri, "issue1726", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("Create the client", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto stop;

	MyLog(LOGA_DEBUG, "Connecting, which crashed before the fix");
	rc = MQTTClient_connect(c, &opts);
	assert("The connect fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTCLIENT_SUCCESS)
		MQTTClient_disconnect(c, 0);
	MQTTClient_destroy(&c);
#else
	opts.onSuccess = onConnect;
	opts.onFailure = onConnectFailure;
	opts.context = NULL;

	rc = MQTTAsync_create(&c, server.uri, "issue1726", MQTTCLIENT_PERSISTENCE_NONE, NULL);
	assert("Create the client", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTASYNC_SUCCESS)
		goto stop;

	MyLog(LOGA_DEBUG, "Connecting, which crashed before the fix");
	rc = MQTTAsync_connect(c, &opts);
	assert("Start the connect", rc == MQTTASYNC_SUCCESS, "rc was %d\n", rc);
	if (rc == MQTTASYNC_SUCCESS)
	{
		/* well inside the connect timeout: the failure should be reported at once */
		wait_for(&results.connect_failure, 1, 5000L);
		assert("The connect fails, without waiting for the connect timeout",
				results.connect_failure == 1, "connect_failure was %d\n", results.connect_failure);
		assert("The connect does not succeed",
				results.connect_success == 0, "connect_success was %d\n", results.connect_success);
	}
	MQTTAsync_destroy(&c);
#endif

	assert("The OpenSSL error text reaches ssl_error_cb", results.ssl_errors > 0,
			"ssl_error_cb was called %d times\n", results.ssl_errors);
	if (results.ssl_errors > 0)
		MyLog(LOGA_DEBUG, "OpenSSL error: %s", results.ssl_error);
	assert("No TLS handshake is started", server.bytes_received == 0,
			"%d bytes were sent to the server\n", server.bytes_received);

stop:
	stop_server(&server);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int run_test(int test_no)
{
	switch (test_no)
	{
	case 1:
		return ssl_ctx_new_failure("test1726-1 - " CLIENT_NAME " TLS connect when SSL_CTX_new() fails");
	}
	return 0;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int count = 1; /* the number of test cases */
	int i;
#if defined(_WIN32)
	WSADATA wsaData;

	WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

	getopts(argc, argv);
#if defined(ISSUE1726_SYNC)
	MQTTClient_setTraceLevel(MQTTCLIENT_TRACE_ERROR);
#else
	MQTTAsync_setTraceLevel(MQTTASYNC_TRACE_ERROR);
#endif

	if (!make_ssl_ctx_new_fail())
	{
		MyLog(LOGA_INFO, "SSL_CTX_new() does not fail with only the OpenSSL base provider (%s), so test skipped",
				OPENSSL_VERSION_TEXT);
		rc = SKIPPED;
	}
	else if (options.test_no == 0)
	{
		for (i = 1; i <= count; ++i)
			rc += run_test(i);
	}
	else if (options.test_no > 0 && options.test_no <= count)
		rc = run_test(options.test_no);
	else
		usage();

	if (rc == SKIPPED)
		MyLog(LOGA_INFO, "verdict skipped");
	else if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");
	remove(OPENSSL_CONF_FILE);
#if defined(_WIN32)
	WSACleanup();
#endif
	return rc;
}
