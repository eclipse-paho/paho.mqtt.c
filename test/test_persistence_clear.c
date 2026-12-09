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
 *    Ian Craggs - use _snprintf with Visual Studio before 2015, which has no snprintf
 *******************************************************************************/

/**
 * @file
 * Test for clearing the default file persistence store.
 *
 * clearUnix passed the bare file names read from the persistence directory to
 * lstat() and remove(), so they were looked up in the current working
 * directory instead. The store wasn't cleared, and a file in the current
 * working directory with the same name as a store entry was deleted.
 *
 * The test makes a temporary directory with a persistence store and a
 * separate working directory, puts a file with the same name in both, and
 * connects with cleansession to a port nothing listens on. The failed connect
 * clears the session, so the file in the store must be removed, and the one in
 * the working directory must be kept. No broker is needed. On Windows, where
 * clearWin32 already used the full path, it checks the same.
 */

#include "MQTTClient.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>

#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#include <sys/timeb.h>
#define getcwd _getcwd
#define chdir _chdir
#define rmdir _rmdir
#define make_dir(path) _mkdir(path)
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#else
#include <sys/time.h>
#include <sys/stat.h>
#include <unistd.h>
#define make_dir(path) mkdir(path, 0700)
#endif

void usage(void)
{
	printf("Options:\n");
	printf("  --test_no <n>          1: clear removes the store's files, not the working directory's (default all)\n");
	printf("  --connection <uri>     host:port to connect to, which must refuse connections (default 127.0.0.1:1)\n");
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
	"127.0.0.1:1",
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
	sprintf(&msg_buf[strlen(msg_buf)], ".%.3lu ", ts.tv_usec / 1000L);
#endif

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


int write_file(const char* path)
{
	FILE* f = fopen(path, "wb");

	if (f == NULL)
		return -1;
	fputs("not a persisted packet", f);
	return fclose(f);
}

int file_exists(const char* path)
{
	FILE* f = fopen(path, "rb");

	if (f == NULL)
		return 0;
	fclose(f);
	return 1;
}

/* make a new, empty temporary directory, whose path is put in base */
int make_temp_dir(char* base, size_t size)
{
#if defined(_WIN32)
	char tmp[MAX_PATH];

	if (GetTempPathA(sizeof(tmp), tmp) == 0)
		return -1;
	snprintf(base, size, "%spaho_persistence_clear_%lu", tmp, (unsigned long)GetCurrentProcessId());
	return make_dir(base);
#else
	snprintf(base, size, "/tmp/paho_persistence_clear_XXXXXX");
	return (mkdtemp(base) == NULL) ? -1 : 0;
#endif
}


#define CLIENTID "clearunix"
#define KEYFILE "s-1.msg"

int test1(struct Options options)
{
	char* testname = "test_persistence_clear - clear removes the store's files, not the working directory's";
	char base[200] = "";
	char store[256] = "", cwd[256] = "", clientdir[512] = "", storefile[600] = "", cwdfile[300] = "";
	char server[100] = "";
	char olddir[1024];
	char* ptr = NULL;
	MQTTClient c = NULL;
	MQTTClient_connectOptions opts = MQTTClient_connectOptions_initializer;
	int rc = 0;

	MyLog(LOGA_INFO, "Starting %s", testname);

	if (getcwd(olddir, sizeof(olddir)) == NULL)
	{
		assert("getcwd succeeds", 0, "errno %d\n", errno);
		goto exit;
	}
	if (make_temp_dir(base, sizeof(base)) != 0)
	{
		assert("temporary directory created", 0, "errno %d\n", errno);
		goto exit;
	}
	snprintf(store, sizeof(store), "%s/store", base);
	snprintf(cwd, sizeof(cwd), "%s/cwd", base);
	if (make_dir(cwd) != 0 || chdir(cwd) != 0)
	{
		assert("working directory created", 0, "errno %d\n", errno);
		goto cleanup;
	}

	/* the store directory is store/clientID-serverURI, with ':' replaced by '-' */
	snprintf(server, sizeof(server), "%s", options.connection);
	while ((ptr = strchr(server, ':')) != NULL)
		*ptr = '-';
	snprintf(clientdir, sizeof(clientdir), "%s/%s-%s", store, CLIENTID, server);
	snprintf(storefile, sizeof(storefile), "%s/%s", clientdir, KEYFILE);
	snprintf(cwdfile, sizeof(cwdfile), "%s/%s", cwd, KEYFILE);

	/* the store's path is relative to the working directory, as an absolute path with a
	   drive letter isn't created on Windows */
	rc = MQTTClient_create(&c, options.connection, CLIENTID, MQTTCLIENT_PERSISTENCE_DEFAULT, "../store");
	assert("good rc from create", rc == MQTTCLIENT_SUCCESS, "rc was %d\n", rc);
	if (rc != MQTTCLIENT_SUCCESS)
		goto cleanup;

	/* the files are written after create, so that they aren't restored */
	assert("file written to the store", write_file(storefile) == 0, "path %s, errno %d\n", storefile, errno);
	assert("file written to the working directory", write_file(cwdfile) == 0, "path %s, errno %d\n", cwdfile, errno);

	opts.cleansession = 1;
	opts.connectTimeout = 2;
	rc = MQTTClient_connect(c, &opts);
	MyLog(LOGA_DEBUG, "rc from connect %d", rc);
	assert("connect fails", rc != MQTTCLIENT_SUCCESS, "rc was %d\n", rc);

	assert("file in the store removed", !file_exists(storefile), "%s still exists\n", storefile);
	assert("file in the working directory kept", file_exists(cwdfile), "%s was removed\n", cwdfile);

	MQTTClient_destroy(&c);

cleanup:
	if (chdir(olddir) != 0)
		MyLog(LOGA_INFO, "Failed to change back to %s", olddir);
	remove(storefile);
	remove(cwdfile);
	rmdir(clientdir);
	rmdir(store);
	rmdir(cwd);
	rmdir(base);
exit:
	MyLog(LOGA_INFO, "%s: test %s. %d tests run, %d failures.",
			(failures == 0) ? "passed" : "failed", testname, tests, failures);
	return failures;
}


int main(int argc, char** argv)
{
	int rc = 0;
	int (*test_funcs[])(struct Options) = {NULL, test1};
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

	MyLog(LOGA_INFO, "Total tests run: %d", tests);
	if (rc == 0)
		MyLog(LOGA_INFO, "verdict pass");
	else
		MyLog(LOGA_INFO, "verdict fail");

	return rc;
}
