/*******************************************************************************
 * Copyright (c) 2026 IBM Corp. and Ian Craggs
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
 *.  Ian Craggs - initial implementation and documentation
 *    Ian Craggs - tests for received acks, including MQTT 5 AUTH
 *    Ian Craggs - tests for fields longer than a 2-byte length allows - issue #1746
 *    Ian Craggs - free the websocket data of the connection in the WebSocket_upgrade test
 *    Ian Craggs - tests for allocations which overflow, and socket buffers which can't be allocated
 *    Ian Craggs - test for base64 decoding bytes over 127 - issue #1772
 *******************************************************************************/

/**
 * @file
 * White-box unit tests for internal modules that don't need a live broker
 * connection: Base64, Tree, Proxy (parsing only), MQTTProperties, utf-8 and Log.
 * These call internal functions directly (not the public MQTTClient/MQTTAsync
 * API), targeting error/edge paths that the broker-driven integration tests
 * don't reach.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#if !defined(_WIN32)
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/socket.h>
#include <time.h>
#endif

#include "MQTTAsync.h"
#include "MQTTClientOptions.h"
#include "Base64.h"
#include "Tree.h"
#include "Proxy.h"
#include "Socket.h"
#include "SocketBuffer.h"
#include "MQTTProperties.h"
#include "MQTTPacket.h"
#include "utf-8.h"
#include "WebSocket.h"
#include "Log.h"
#include "Heap.h" /* redefines malloc/free as mymalloc/myfree, matching how Proxy.c allocates */

/* internal functions with external linkage that aren't declared in the public headers */
Node* TreeFindContentIndex(Tree* aTree, void* key, int index);
Node* TreeNextElementIndex(Tree* aTree, Node* curnode, int index);
void* TreeRemoveIndex(Tree* aTree, void* content, int index);
int MQTTProperty_write(char** pptr, MQTTProperty* prop);
int MQTTProperty_read(MQTTProperty* prop, char** pptr, char* enddata);

static unsigned int fails = 0u;

#define TEST_EXPECT(name, x) \
	if (!(x)) { fprintf(stderr, "failed test: %s (%s:%d)\n", name, __FILE__, __LINE__); ++fails; }


/* ---------------------------------------------------------------------- */
/* Client options: ALPN validation (RFC 7301) and SSL options copy */
/* ---------------------------------------------------------------------- */

static void test_alpn_copy(void)
{
	/* ALPN vectors are length-delimited binary data, not C strings. */
	unsigned char source[] = { 0x02, 'h', 0x00, 0x04, 'm', 'q', 't', 't' };
	const unsigned char expected[] = { 0x02, 'h', 0x00, 0x04, 'm', 'q', 't', 't' };
	unsigned char* copy = NULL;
	unsigned char* big = NULL;
	int rc;

	rc = MQTTClientOptions_copyALPN(source, sizeof(source), &copy);
	TEST_EXPECT("ALPN copy of a valid list succeeds", rc == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("ALPN copy allocates independent storage", copy != NULL && copy != source);
	TEST_EXPECT("ALPN copy preserves all bytes including embedded NUL",
			copy != NULL && memcmp(copy, expected, sizeof(expected)) == 0);
	if (copy != NULL)
	{
		/* The caller may release or reuse its input immediately after connect. */
		memset(source, 0, sizeof(source));
		TEST_EXPECT("ALPN copy is independent of the caller buffer",
				memcmp(copy, expected, sizeof(expected)) == 0);
		free(copy);
	}

	copy = (unsigned char*)1;
	TEST_EXPECT("ALPN not set (NULL) is accepted",
			MQTTClientOptions_copyALPN(NULL, 5, &copy) == MQTTCLIENT_SUCCESS && copy == NULL);
	copy = (unsigned char*)1;
	TEST_EXPECT("ALPN not set (zero length) is accepted",
			MQTTClientOptions_copyALPN(expected, 0, &copy) == MQTTCLIENT_SUCCESS && copy == NULL);

	{
		const unsigned char empty_name[] = { 0x00 };
		const unsigned char empty_second[] = { 0x02, 'h', '2', 0x00 };
		const unsigned char truncated[] = { 0x03, 'h', '2' };
		const unsigned char truncated_second[] = { 0x02, 'h', '2', 0x08, 'h', 't', 't', 'p' };

		TEST_EXPECT("ALPN rejects an empty protocol name",
				MQTTClientOptions_copyALPN(empty_name, sizeof(empty_name), &copy) == MQTTCLIENT_BAD_STRUCTURE && copy == NULL);
		TEST_EXPECT("ALPN rejects a trailing empty protocol name",
				MQTTClientOptions_copyALPN(empty_second, sizeof(empty_second), &copy) == MQTTCLIENT_BAD_STRUCTURE && copy == NULL);
		TEST_EXPECT("ALPN rejects a truncated protocol name",
				MQTTClientOptions_copyALPN(truncated, sizeof(truncated), &copy) == MQTTCLIENT_BAD_STRUCTURE && copy == NULL);
		TEST_EXPECT("ALPN rejects a truncated second protocol name",
				MQTTClientOptions_copyALPN(truncated_second, sizeof(truncated_second), &copy) == MQTTCLIENT_BAD_STRUCTURE && copy == NULL);
	}

	/* The ProtocolNameList length is a 16-bit field: 257 names of 255 bytes = 65792 bytes */
	if ((big = malloc(257 * 256)) != NULL)
	{
		int i;

		for (i = 0; i < 257; ++i)
		{
			big[i * 256] = 255;
			memset(&big[i * 256 + 1], 'a', 255);
		}
		big[255 * 256] = 254; /* 255 full names + one name of 254 bytes = 65535 bytes */
		rc = MQTTClientOptions_copyALPN(big, 255 * 256 + 255, &copy);
		TEST_EXPECT("ALPN accepts a list of exactly 65535 bytes", rc == MQTTCLIENT_SUCCESS && copy != NULL);
		free(copy);
		big[255 * 256] = 255;
		TEST_EXPECT("ALPN rejects a list longer than 65535 bytes",
				MQTTClientOptions_copyALPN(big, 257 * 256, &copy) == MQTTCLIENT_BAD_STRUCTURE && copy == NULL);
		free(big);
	}
}


static void test_ssl_options_copy(void)
{
	MQTTClient_SSLOptions src = MQTTClient_SSLOptions_initializer;
	MQTTClient_SSLOptions* copy = NULL;
	unsigned char protos[] = { 0x04, 'm', 'q', 't', 't' };
	char trustStore[] = "ca.pem";
	const unsigned char bad_protos[] = { 0x05, 'm', 'q', 't', 't' };

	src.trustStore = trustStore;
	src.CApath = "/etc/ssl/certs";
	src.verify = 1;
	src.protos = protos;
	src.protos_len = sizeof(protos);

	TEST_EXPECT("SSL options copy succeeds",
			MQTTClientOptions_copySSL(&src, &copy) == MQTTCLIENT_SUCCESS && copy != NULL);
	if (copy != NULL)
	{
		TEST_EXPECT("SSL options copy duplicates strings",
				copy->trustStore != src.trustStore && strcmp(copy->trustStore, "ca.pem") == 0 &&
				copy->CApath != src.CApath && strcmp(copy->CApath, "/etc/ssl/certs") == 0);
		TEST_EXPECT("SSL options copy duplicates ALPN",
				copy->protos != src.protos && copy->protos_len == sizeof(protos) &&
				memcmp(copy->protos, protos, sizeof(protos)) == 0);
		TEST_EXPECT("SSL options copy keeps scalar fields",
				copy->struct_version == src.struct_version && copy->verify == 1 &&
				copy->enableServerCertAuth == src.enableServerCertAuth);
		MQTTClientOptions_freeSSL(copy);
	}

	/* fields not present in older struct versions must not be read */
	src.struct_version = 4;
	src.protos = bad_protos;
	TEST_EXPECT("SSL options copy ignores ALPN before struct_version 5",
			MQTTClientOptions_copySSL(&src, &copy) == MQTTCLIENT_SUCCESS && copy != NULL &&
			copy->protos == NULL && copy->protos_len == 0);
	MQTTClientOptions_freeSSL(copy);

	src.struct_version = 5;
	copy = (MQTTClient_SSLOptions*)1;
	TEST_EXPECT("SSL options copy rejects an invalid ALPN list",
			MQTTClientOptions_copySSL(&src, &copy) == MQTTCLIENT_BAD_STRUCTURE && copy == NULL);

	MQTTClientOptions_freeSSL(NULL);
}


/* ---------------------------------------------------------------------- */
/* Base64 */
/* ---------------------------------------------------------------------- */

static void test_base64(void)
{
	char out[512];
	b64_size_t r;

	/* round trip, including edge lengths that leave 1 or 2 bytes of padding */
	const char* inputs[] = { "", "p", "pa", "pah", "paho", "paho with websockets." };
	int i;

	for (i = 0; i < (int)(sizeof(inputs) / sizeof(inputs[0])); ++i)
	{
		char encoded[512];
		char decoded[512];
		b64_size_t inlen = (b64_size_t)strlen(inputs[i]);
		b64_size_t enclen;

		enclen = Base64_encode(encoded, sizeof(encoded), (const b64_data_t*)inputs[i], inlen);
		TEST_EXPECT("base64 encode length matches Base64_encodeLength",
				enclen == Base64_encodeLength((const b64_data_t*)inputs[i], inlen));

		r = Base64_decode((b64_data_t*)decoded, sizeof(decoded), encoded, enclen);
		TEST_EXPECT("base64 decode length matches Base64_decodeLength",
				r == Base64_decodeLength(encoded, enclen));
		TEST_EXPECT("base64 round trip content matches",
				r == inlen && memcmp(decoded, inputs[i], inlen) == 0);
	}

#if !defined(_WIN32)
	/* decode: input length not a multiple of 4 - too short to decode anything */
	r = Base64_decode((b64_data_t*)out, sizeof(out), "cGE", 3);
	TEST_EXPECT("base64 decode with in_len < 4 returns 0", r == 0);

	/* decode: output buffer too small for the first byte only ("cGE=" -> "pa") */
	r = Base64_decode((b64_data_t*)out, 1, "cGE=", 4);
	TEST_EXPECT("base64 decode stops when out_len exhausted after 1st byte", r == 1);

	/* decode: output buffer holds exactly 2 of the 3 decoded bytes ("cGFo" -> "pah") */
	r = Base64_decode((b64_data_t*)out, 2, "cGFo", 4);
	TEST_EXPECT("base64 decode stops when out_len exhausted after 2nd byte", r == 2);

	/* decode: invalid character in the 3rd position of a quad */
	r = Base64_decode((b64_data_t*)out, sizeof(out), "AB!D", 4);
	TEST_EXPECT("base64 decode with invalid 3rd char stops at 1 byte", r == 1);

	/* decode: invalid character in the 4th position of a quad */
	r = Base64_decode((b64_data_t*)out, sizeof(out), "ABC!", 4);
	TEST_EXPECT("base64 decode with invalid 4th char stops at 2 bytes", r == 2);

	/* decode: no byte over 127 is valid. Where char is signed they are negative, so were used
	 * to read before the start of the decode table - issue #1772 */
	for (i = 128; i < 256; ++i)
	{
		char quad[4] = { 'A', 'B', 'C', 'D' };

		quad[2] = (char)i;
		r = Base64_decode((b64_data_t*)out, sizeof(out), quad, sizeof(quad));
		TEST_EXPECT("base64 decode with 3rd char over 127 stops at 1 byte", r == 1);
		quad[2] = 'C';
		quad[3] = (char)i;
		r = Base64_decode((b64_data_t*)out, sizeof(out), quad, sizeof(quad));
		TEST_EXPECT("base64 decode with 4th char over 127 stops at 2 bytes", r == 2);
	}
#endif

	/* decodeLength / encodeLength edge cases (NULL / short inputs) */
	TEST_EXPECT("base64 decodeLength NULL input", Base64_decodeLength(NULL, 4) == 3);
	TEST_EXPECT("base64 decodeLength zero length", Base64_decodeLength("cGE=", 0) == 0);
	TEST_EXPECT("base64 decodeLength length 1, no padding check on 2nd-last byte",
			Base64_decodeLength("c", 1) == 0);
	TEST_EXPECT("base64 decodeLength one padding char", Base64_decodeLength("cGE=", 4) == 2);
	TEST_EXPECT("base64 decodeLength two padding chars", Base64_decodeLength("cA==", 4) == 1);
	TEST_EXPECT("base64 decodeLength no padding", Base64_decodeLength("cGFo", 4) == 3);
}


/* ---------------------------------------------------------------------- */
/* Tree */
/* ---------------------------------------------------------------------- */

/* remove the nodes left in a tree, which TreeFree doesn't free: each index has its own nodes */
static void tree_remove_all(Tree* t)
{
	int i;

	for (i = 0; i < t->indexes; ++i)
		while (t->index[i].root)
			TreeRemoveIndex(t, t->index[i].root->content, i);
}

static void test_tree(void)
{
	Tree* t;
	Tree stackTree;
	Node* n;
	int values[] = { 5, 3, 8, 1, 4, 7, 9, 2, 6, 0 };
	int i, prev, count;
	const char* strs[] = { "banana", "apple", "cherry" };

	/* direct compare function checks (note: these return -1 when the first arg is
	 * the *greater* one - an inverted convention relative to strcmp, but self-consistent
	 * for how the tree uses it) */
	{
		int a = 1, b = 2;
		TEST_EXPECT("TreeIntCompare with a < b", TreeIntCompare(&a, &b, 0) == 1);
		TEST_EXPECT("TreeIntCompare with a > b", TreeIntCompare(&b, &a, 0) == -1);
		TEST_EXPECT("TreeIntCompare equal", TreeIntCompare(&a, &a, 0) == 0);
	}
	{
		int a = 1, b = 2;
		TEST_EXPECT("TreePtrCompare with a > b", TreePtrCompare(&a, &b, 0) == (&a > &b ? -1 : 1));
		TEST_EXPECT("TreePtrCompare equal", TreePtrCompare(&a, &a, 0) == 0);
	}
	TEST_EXPECT("TreeStringCompare less", TreeStringCompare("apple", "banana", 0) < 0);
	TEST_EXPECT("TreeStringCompare equal", TreeStringCompare("apple", "apple", 0) == 0);
	TEST_EXPECT("TreeStringCompare greater", TreeStringCompare("banana", "apple", 0) > 0);

	/* dynamically allocated tree, single index, iteration in sorted order */
	t = TreeInitialize(TreeIntCompare);
	TEST_EXPECT("TreeInitialize returns non-NULL", t != NULL);

	for (i = 0; i < (int)(sizeof(values) / sizeof(values[0])); ++i)
		TreeAdd(t, &values[i], sizeof(int));
	TEST_EXPECT("Tree count after adds", t->count == (int)(sizeof(values) / sizeof(values[0])));

	n = TreeFind(t, &values[0]);
	TEST_EXPECT("TreeFind locates an added value", n != NULL && *(int*)(n->content) == values[0]);

	n = NULL;
	prev = -1;
	count = 0;
	while ((n = TreeNextElement(t, n)) != NULL)
	{
		int v = *(int*)(n->content);
		TEST_EXPECT("TreeNextElement returns ascending order", v > prev);
		prev = v;
		++count;
	}
	TEST_EXPECT("TreeNextElement visited every node", count == (int)(sizeof(values) / sizeof(values[0])));

	{
		int key = 4;
		void* removed = TreeRemove(t, &key);
		TEST_EXPECT("TreeRemove finds and removes an existing key", removed != NULL);
		n = TreeFind(t, &key);
		TEST_EXPECT("TreeFind no longer finds removed key", n == NULL);
	}

	tree_remove_all(t);
	TreeFree(t);

	/* stack-allocated tree (no malloc), second index, both indexes ordering the
	 * same string content (content type must be consistent across all indexes
	 * added via TreeAddIndex, since TreeAdd inserts into every index) */
	TreeInitializeNoMalloc(&stackTree, TreeStringCompare);
	TreeAddIndex(&stackTree, TreeStringCompare);
	TEST_EXPECT("TreeAddIndex increments indexes", stackTree.indexes == 2);

	for (i = 0; i < (int)(sizeof(strs) / sizeof(strs[0])); ++i)
		TreeAdd(&stackTree, (void*)strs[i], strlen(strs[i]) + 1);

	n = TreeFindIndex(&stackTree, (void*)"apple", 1);
	TEST_EXPECT("TreeFindIndex on second index finds content",
			n != NULL && strcmp((char*)n->content, "apple") == 0);

	n = TreeFindContentIndex(&stackTree, (void*)"banana", 1);
	TEST_EXPECT("TreeFindContentIndex on second index finds content",
			n != NULL && strcmp((char*)n->content, "banana") == 0);

	n = NULL;
	count = 0;
	while ((n = TreeNextElementIndex(&stackTree, n, 1)) != NULL)
		++count;
	TEST_EXPECT("TreeNextElementIndex walks all nodes on second index",
			count == (int)(sizeof(strs) / sizeof(strs[0])));

	{
		void* removed = TreeRemoveIndex(&stackTree, (void*)"cherry", 1);
		TEST_EXPECT("TreeRemoveIndex removes via second index", removed != NULL);
	}
	tree_remove_all(&stackTree);

	/* allow_duplicates: when set, adding a key that already compares equal to an
	 * existing one is silently skipped (unlike the default, which replaces the
	 * existing node's content in place). Use a fresh, single-index int tree. */
	{
		Tree dupTree;
		int dupkey1 = 42, dupkey2 = 42;
		void* addResult;
		Node* found;

		TreeInitializeNoMalloc(&dupTree, TreeIntCompare);
		dupTree.allow_duplicates = 1;

		TreeAdd(&dupTree, &dupkey1, sizeof(int));
		addResult = TreeAdd(&dupTree, &dupkey2, sizeof(int));

		TEST_EXPECT("allow_duplicates skips inserting a second equal key",
				dupTree.count == 1 && addResult == NULL);

		found = TreeFind(&dupTree, &dupkey2);
		TEST_EXPECT("allow_duplicates leaves the original entry's content in place",
				found != NULL && found->content == &dupkey1);
		tree_remove_all(&dupTree);
	}
}


/* ---------------------------------------------------------------------- */
/* Proxy (pure parsing functions only - no live connection) */
/* ---------------------------------------------------------------------- */

static void test_proxy(void)
{
	char no_proxy_buf[256];

	strcpy(no_proxy_buf, "example.com");
	TEST_EXPECT("Proxy_noProxy exact match returns 0 (don't use proxy)",
			Proxy_noProxy("example.com", no_proxy_buf) == 0);

	strcpy(no_proxy_buf, "example.com");
	TEST_EXPECT("Proxy_noProxy suffix match returns 0",
			Proxy_noProxy("sub.example.com", no_proxy_buf) == 0);

	strcpy(no_proxy_buf, "example.com");
	TEST_EXPECT("Proxy_noProxy non-matching host returns 1 (use proxy)",
			Proxy_noProxy("notexample.com", no_proxy_buf) == 1);

	strcpy(no_proxy_buf, "*");
	TEST_EXPECT("Proxy_noProxy wildcard matches anything",
			Proxy_noProxy("anything.example.org", no_proxy_buf) == 0);

	strcpy(no_proxy_buf, "foo.com,example.com");
	TEST_EXPECT("Proxy_noProxy matches second entry in comma list",
			Proxy_noProxy("example.com", no_proxy_buf) == 0);

	strcpy(no_proxy_buf, "foo.com,bar.com");
	TEST_EXPECT("Proxy_noProxy with no match at all returns 1",
			Proxy_noProxy("example.com", no_proxy_buf) == 1);

	/* Proxy_setHTTPProxy: no auth */
	{
		char source[] = "http://myproxy.example.com:8080/";
		char* dest = NULL;
		char* auth_dest = NULL;
		int rc = Proxy_setHTTPProxy(NULL, source, &dest, &auth_dest, "http://");

		TEST_EXPECT("Proxy_setHTTPProxy without auth succeeds", rc == 0);
		TEST_EXPECT("Proxy_setHTTPProxy strips the prefix",
				dest != NULL && strcmp(dest, "myproxy.example.com:8080/") == 0);
		TEST_EXPECT("Proxy_setHTTPProxy leaves auth NULL when none is given", auth_dest == NULL);
	}

	/* Proxy_setHTTPProxy: with user:pass auth, verify the encoded auth matches
	 * an independently computed Base64 encoding of "user:pass" */
	{
		char source[] = "http://user:pass@myproxy.example.com:8080/";
		char* dest = NULL;
		char* auth_dest = NULL;
		char expected[64];
		b64_size_t explen;
		int rc;

		explen = Base64_encode(expected, sizeof(expected), (const b64_data_t*)"user:pass", 9);
		expected[explen] = '\0';

		rc = Proxy_setHTTPProxy(NULL, source, &dest, &auth_dest, "http://");

		TEST_EXPECT("Proxy_setHTTPProxy with auth succeeds", rc == 0);
		TEST_EXPECT("Proxy_setHTTPProxy dest starts after the '@'",
				dest != NULL && strcmp(dest, "myproxy.example.com:8080/") == 0);
		TEST_EXPECT("Proxy_setHTTPProxy encodes auth as expected",
				auth_dest != NULL && strcmp(auth_dest, expected) == 0);
		free(auth_dest);
	}

	/* Proxy_setHTTPProxy: NULL source is a safe no-op */
	{
		char* dest = (char*)0x1; /* sentinel: should remain untouched */
		char* auth_dest = NULL;
		int rc = Proxy_setHTTPProxy(NULL, NULL, &dest, &auth_dest, "http://");

		TEST_EXPECT("Proxy_setHTTPProxy with NULL source returns success", rc == 0);
		TEST_EXPECT("Proxy_setHTTPProxy with NULL source doesn't touch dest",
				dest == (char*)0x1);
	}
}


/* ---------------------------------------------------------------------- */
/* Proxy_connect over a real socket pair, with the response fragmented */
/* ---------------------------------------------------------------------- */

#if !defined(_WIN32)

/** Response the fake proxy sends back, followed by a byte of tunnelled data.
 * The trailing marker must survive Proxy_connect untouched: it belongs to the
 * protocol being tunnelled, not to the proxy. */
#define PROXY_REPLY "HTTP/1.1 200 Connection established\r\nX-Pad: abc\r\n\r\n"
#define PROXY_MARKER 0x42

struct proxy_writer_args
{
	int fd;
	size_t first_chunk;	/**< bytes to send before Proxy_connect can see the rest */
};

/** Sends the tail of the response after a delay, so that the first read in
 * Proxy_connect is necessarily short. */
static void* proxy_writer(void* context)
{
	struct proxy_writer_args* args = (struct proxy_writer_args*)context;
	static const char reply[] = PROXY_REPLY;
	const char marker = (char)PROXY_MARKER;
	size_t i;

	/* 100ms, comfortably inside the 250ms retry interval in Proxy_connect */
	usleep(100000);
	for (i = args->first_chunk; i < sizeof(reply) - 1; ++i)
	{
		if (write(args->fd, &reply[i], 1) != 1)
			break;
		usleep(1000);
	}
	if (write(args->fd, &marker, 1) != 1)
		fprintf(stderr, "proxy_writer: failed to write the marker\n");
	return NULL;
}

struct proxy_connect_args
{
	networkHandles* net;
	int rc;
	int done;
	pthread_mutex_t mutex;
	pthread_cond_t cond;
};

/** Runs the call under test, so that a version of Proxy_connect that fails to
 * terminate shows up as a test failure rather than hanging the test run. */
static void* proxy_connect_runner(void* context)
{
	struct proxy_connect_args* args = (struct proxy_connect_args*)context;
	int rc = Proxy_connect(args->net, 0, "localhost:1883", 1883);

	pthread_mutex_lock(&args->mutex);
	args->rc = rc;
	args->done = 1;
	pthread_cond_signal(&args->cond);
	pthread_mutex_unlock(&args->mutex);
	return NULL;
}

static void test_proxy_connect_fragmented(void)
{
	static const char reply[] = PROXY_REPLY;
	/* short enough that the status line cannot be complete on the first read */
	const size_t first_chunk = 5;
	int fds[2];
	networkHandles net;
	struct proxy_writer_args args;
	struct proxy_connect_args call;
	struct timespec deadline;
	pthread_t writer;
	pthread_t runner;
	char leftover = 0;
	ssize_t got;
	int waitrc = 0;
	int done;

	if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0)
	{
		TEST_EXPECT("socketpair for Proxy_connect test", 0);
		return;
	}

	/* non-blocking, as a connecting socket is in the library, so that a read
	 * with nothing available returns instead of blocking */
	if (fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK) != 0)
	{
		TEST_EXPECT("set Proxy_connect test socket non-blocking", 0);
		close(fds[0]);
		close(fds[1]);
		return;
	}

	memset(&net, '\0', sizeof(net));
	net.socket = fds[0];

	/* Proxy_connect writes through Socket_putdatas and reads through
	 * Socket_getdata, so the socket module's queues have to exist. */
	Socket_outInitialize();
	SocketBuffer_initialize();

	/* the beginning of the status line only - fewer than the 12 bytes that
	 * Proxy_connect asks for */
	if (write(fds[1], reply, first_chunk) != (ssize_t)first_chunk)
	{
		TEST_EXPECT("write first chunk of proxy reply", 0);
		close(fds[0]);
		close(fds[1]);
		return;
	}

	args.fd = fds[1];
	args.first_chunk = first_chunk;
	if (pthread_create(&writer, NULL, proxy_writer, &args) != 0)
	{
		TEST_EXPECT("start proxy reply writer thread", 0);
		close(fds[0]);
		close(fds[1]);
		return;
	}

	call.net = &net;
	call.rc = SOCKET_ERROR;
	call.done = 0;
	pthread_mutex_init(&call.mutex, NULL);
	pthread_cond_init(&call.cond, NULL);

	if (pthread_create(&runner, NULL, proxy_connect_runner, &call) != 0)
	{
		TEST_EXPECT("start Proxy_connect runner thread", 0);
		pthread_join(writer, NULL);
		close(fds[0]);
		close(fds[1]);
		return;
	}

	/* Proxy_connect bounds its own wait at 10 seconds, so anything past that
	 * means it is not going to return at all. */
	clock_gettime(CLOCK_REALTIME, &deadline);
	deadline.tv_sec += 30;
	pthread_mutex_lock(&call.mutex);
	while (!call.done && waitrc == 0)
		waitrc = pthread_cond_timedwait(&call.cond, &call.mutex, &deadline);
	done = call.done;
	pthread_mutex_unlock(&call.mutex);

	TEST_EXPECT("Proxy_connect returns rather than looping forever", done);
	if (!done)
	{
		/* The call is spinning inside the library and still using the socket
		 * buffers, so there is no safe way to carry on in this process. Report
		 * what has been found and stop here rather than letting a stuck thread
		 * corrupt the remaining tests. */
		pthread_detach(runner);
		fprintf(stderr, "%u tests failed\n", fails);
		fflush(NULL);
		_exit((int)fails);
	}

	pthread_join(runner, NULL);
	pthread_join(writer, NULL);

	TEST_EXPECT("Proxy_connect accepts a status line split across reads",
			call.rc != SOCKET_ERROR);

	/* Proxy_connect must stop at the blank line: the tunnelled byte after it
	 * has to still be there, and nothing of the proxy response before it. */
	got = recv(fds[0], &leftover, 1, 0);
	TEST_EXPECT("Proxy_connect leaves the tunnelled data unread",
			got == 1 && leftover == (char)PROXY_MARKER);

	/* and nothing of the proxy response beyond it */
	got = recv(fds[0], &leftover, 1, 0);
	TEST_EXPECT("Proxy_connect consumes the whole proxy response", got <= 0);

	pthread_mutex_destroy(&call.mutex);
	pthread_cond_destroy(&call.cond);
	close(fds[0]);
	close(fds[1]);
}

#endif /* !_WIN32 */


/* ---------------------------------------------------------------------- */
/* utf-8 */
/* ---------------------------------------------------------------------- */

#if !defined(_WIN32)

/* ---------------------------------------------------------------------- */
/* WebSocket_upgrade with the HTTP 101 response split across reads */
/* ---------------------------------------------------------------------- */

/** The key/accept pair from RFC 6455 section 1.3, so the expected value is
 * fixed by the specification rather than recomputed with the code under test. */
#define WS_TEST_KEY "dGhlIHNhbXBsZSBub25jZQ=="
#define WS_TEST_RESPONSE \
	"HTTP/1.1 101 Switching Protocols\r\n" \
	"Upgrade: websocket\r\n" \
	"Connection: Upgrade\r\n" \
	"Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n" \
	"\r\n"

struct ws_writer_args
{
	int fd;
	size_t chunk;	/**< bytes per write */
};

/** Trickles the response out so that WebSocket_upgrade cannot see it all at
 * once, however often it is called. */
static void* ws_writer(void* context)
{
	struct ws_writer_args* args = (struct ws_writer_args*)context;
	static const char response[] = WS_TEST_RESPONSE;
	size_t i;

	for (i = 0; i < sizeof(response) - 1; i += args->chunk)
	{
		size_t n = sizeof(response) - 1 - i;

		if (n > args->chunk)
			n = args->chunk;
		if (write(args->fd, &response[i], n) != (ssize_t)n)
			break;
		usleep(2000);
	}
	return NULL;
}

/** One pass of the fragmented upgrade, with the response delivered @p chunk
 * bytes at a time.  Returns the result of the upgrade. */
static int run_ws_upgrade(size_t chunk)
{
	int fds[2];
	networkHandles net;
	struct ws_writer_args args;
	pthread_t writer;
	int rc = SOCKET_ERROR;
	int i;

	if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0)
		return SOCKET_ERROR;
	if (fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK) != 0)
	{
		close(fds[0]);
		close(fds[1]);
		return SOCKET_ERROR;
	}

	Socket_outInitialize();
	SocketBuffer_initialize();

	memset(&net, '\0', sizeof(net));
	net.socket = fds[0];
	/* freed by WebSocket_upgrade on success, so it must come from the same
	 * allocator the library frees with */
	net.websocket_key = malloc(sizeof(WS_TEST_KEY));
	if (net.websocket_key == NULL)
	{
		close(fds[0]);
		close(fds[1]);
		return SOCKET_ERROR;
	}
	strcpy(net.websocket_key, WS_TEST_KEY);

	args.fd = fds[1];
	args.chunk = chunk;
	if (pthread_create(&writer, NULL, ws_writer, &args) != 0)
	{
		free(net.websocket_key);
		close(fds[0]);
		close(fds[1]);
		return SOCKET_ERROR;
	}

	/* TCPSOCKET_INTERRUPTED means "not all here yet, call again" - which is
	 * exactly the path that has to survive the response being fragmented. */
	for (i = 0; i < 2000; ++i)
	{
		rc = WebSocket_upgrade(&net);
		if (rc != TCPSOCKET_INTERRUPTED)
			break;
		usleep(1000);
	}

	pthread_join(writer, NULL);
	/* the websocket data of the connection, which WebSocket_close frees in the library */
	WebSocket_freeState(&net);
	WebSocket_terminate();
	if (net.websocket_key)
		free(net.websocket_key);
	close(fds[0]);
	close(fds[1]);
	return rc;
}

static void test_websocket_upgrade_fragmented(void)
{
	/* 1 byte per write is the worst case; the others cross the boundary of
	 * the 12-byte status line the code reads first */
	const size_t chunks[] = { 1, 2, 4, 8, 13, 64 };
	size_t i;

	for (i = 0; i < sizeof(chunks) / sizeof(chunks[0]); ++i)
	{
		char name[96];
		int rc = run_ws_upgrade(chunks[i]);

		sprintf(name, "WebSocket_upgrade completes with %d bytes per write",
				(int)chunks[i]);
		TEST_EXPECT(name, rc == 1);
	}
}

#endif /* !_WIN32 */


/* ---------------------------------------------------------------------- */
/* utf-8 */
/* ---------------------------------------------------------------------- */

static void test_utf8(void)
{
	/* 1-byte ASCII */
	TEST_EXPECT("utf8 1-byte ascii valid", UTF8_validate(1, "A") == 1);

	/* 2-byte: (c) copyright sign, 0xC2 0xA9 */
	TEST_EXPECT("utf8 2-byte valid", UTF8_validate(2, "\xC2\xA9") == 1);

	/* 3-byte, each of the four sub-ranges in valid_ranges */
	TEST_EXPECT("utf8 3-byte valid (E0 sub-range)", UTF8_validate(3, "\xE0\xA0\x80") == 1);
	TEST_EXPECT("utf8 3-byte valid (E1-EC sub-range)", UTF8_validate(3, "\xE1\x80\x80") == 1);
	TEST_EXPECT("utf8 3-byte valid (ED sub-range, excludes surrogates)",
			UTF8_validate(3, "\xED\x80\x80") == 1);
	TEST_EXPECT("utf8 3-byte valid (EE-EF sub-range)", UTF8_validate(3, "\xEE\x80\x80") == 1);

	/* 4-byte, each of the three sub-ranges */
	TEST_EXPECT("utf8 4-byte valid (F0 sub-range)", UTF8_validate(4, "\xF0\x90\x80\x80") == 1);
	TEST_EXPECT("utf8 4-byte valid (F1-F3 sub-range)", UTF8_validate(4, "\xF1\x80\x80\x80") == 1);
	TEST_EXPECT("utf8 4-byte valid (F4 sub-range)", UTF8_validate(4, "\xF4\x80\x80\x80") == 1);

	/* truncated multi-byte sequences: not enough bytes for the declared length */
	TEST_EXPECT("utf8 truncated 3-byte sequence is invalid", UTF8_validate(2, "\xE0\xA0") == 0);
	TEST_EXPECT("utf8 truncated 4-byte sequence is invalid", UTF8_validate(3, "\xF0\x90\x80") == 0);

	/* invalid continuation byte within a valid lead byte's range */
	TEST_EXPECT("utf8 invalid 2-byte continuation is invalid", UTF8_validate(2, "\xC2\x20") == 0);
	TEST_EXPECT("utf8 invalid 3-byte continuation is invalid", UTF8_validate(3, "\xE0\x20\x80") == 0);

	/* whole-string validation, embedding a valid multi-byte character */
	TEST_EXPECT("UTF8_validateString accepts a valid multi-byte string",
			UTF8_validateString("caf\xC3\xA9") == 1);
	TEST_EXPECT("UTF8_validateString rejects an invalid byte sequence",
			UTF8_validateString("caf\xFF\xFF") == 0);
}


/* ---------------------------------------------------------------------- */
/* MQTTProperties */
/* ---------------------------------------------------------------------- */

static void test_mqtt_properties(void)
{
	MQTTProperties props = MQTTProperties_initializer;
	MQTTProperty prop;
	int rc;

	/* invalid property identifier is rejected */
	memset(&prop, 0, sizeof(prop));
	prop.identifier = (enum MQTTPropertyCodes)9999;
	rc = MQTTProperties_add(&props, &prop);
	TEST_EXPECT("MQTTProperties_add rejects an unknown property id", rc == MQTT_INVALID_PROPERTY_ID);

	/* BYTE-type property: write then read back */
	{
		char buf[16];
		char* wptr = buf;
		char* rptr = buf;
		MQTTProperty byteProp;
		MQTTProperty readProp;

		memset(&byteProp, 0, sizeof(byteProp));
		byteProp.identifier = MQTTPROPERTY_CODE_MAXIMUM_QOS;
		byteProp.value.byte = 2;

		MQTTProperty_write(&wptr, &byteProp);
		rc = MQTTProperty_read(&readProp, &rptr, buf + sizeof(buf));
		TEST_EXPECT("MQTTProperty_read of a BYTE property succeeds", rc > 0);
		TEST_EXPECT("MQTTProperty_read of a BYTE property returns the value written",
				readProp.identifier == MQTTPROPERTY_CODE_MAXIMUM_QOS && readProp.value.byte == 2);
	}

	/* truncated buffers: not enough data for each property type */
	{
		char buf[8];
		char* pptr;
		MQTTProperty readProp;

		/* BYTE: identifier present, but no value byte */
		pptr = buf;
		buf[0] = (char)MQTTPROPERTY_CODE_MAXIMUM_QOS;
		rc = MQTTProperty_read(&readProp, &pptr, buf + 1);
		TEST_EXPECT("MQTTProperty_read truncated BYTE value fails", rc == -1);

		/* TWO_BYTE_INTEGER: identifier present, only 1 of 2 value bytes */
		pptr = buf;
		buf[0] = (char)MQTTPROPERTY_CODE_TOPIC_ALIAS;
		buf[1] = 0;
		rc = MQTTProperty_read(&readProp, &pptr, buf + 2);
		TEST_EXPECT("MQTTProperty_read truncated TWO_BYTE_INTEGER fails", rc == -1);

		/* FOUR_BYTE_INTEGER: identifier present, only 2 of 4 value bytes */
		pptr = buf;
		buf[0] = (char)MQTTPROPERTY_CODE_SESSION_EXPIRY_INTERVAL;
		buf[1] = 0;
		buf[2] = 0;
		rc = MQTTProperty_read(&readProp, &pptr, buf + 3);
		TEST_EXPECT("MQTTProperty_read truncated FOUR_BYTE_INTEGER fails", rc == -1);

		/* UTF-8 string: identifier present, length prefix says 5 bytes but none follow */
		pptr = buf;
		buf[0] = (char)MQTTPROPERTY_CODE_CONTENT_TYPE;
		buf[1] = 0;
		buf[2] = 5;
		rc = MQTTProperty_read(&readProp, &pptr, buf + 3);
		TEST_EXPECT("MQTTProperty_read truncated UTF-8 string fails", rc == -1);

		/* just the 1-byte identifier, nothing else in the buffer at all */
		pptr = buf;
		buf[0] = (char)MQTTPROPERTY_CODE_MAXIMUM_QOS;
		rc = MQTTProperty_read(&readProp, &pptr, buf);
		TEST_EXPECT("MQTTProperty_read with zero remaining data fails", rc == -1);
	}

	/* MQTTProperties_read: declared remaining length longer than the buffer supplied */
	{
		char buf[8];
		char* pptr = buf;
		MQTTProperties readProps = MQTTProperties_initializer;

		buf[0] = 100; /* VBI: claims 100 bytes of properties follow, buffer is much shorter */
		rc = MQTTProperties_read(&readProps, &pptr, buf + 1);
		TEST_EXPECT("MQTTProperties_read with an over-long declared length fails",
				rc == MQTTPACKET_BUFFER_TOO_SHORT);
	}

	/* MQTTProperties_read: more than 10 properties, to exercise array growth (realloc) */
	{
		char buf[256];
		char* wptr;
		char* pptr;
		MQTTProperties writeProps = MQTTProperties_initializer;
		MQTTProperties readProps = MQTTProperties_initializer;
		int i;
		int numProps = 15;

		for (i = 0; i < numProps; ++i)
		{
			MQTTProperty p;
			memset(&p, 0, sizeof(p));
			p.identifier = MQTTPROPERTY_CODE_SUBSCRIPTION_IDENTIFIER;
			p.value.integer4 = (unsigned int)(i + 1);
			rc = MQTTProperties_add(&writeProps, &p);
			TEST_EXPECT("MQTTProperties_add succeeds while building the growth test list", rc == 0);
		}

		wptr = buf;
		rc = MQTTProperties_write(&wptr, &writeProps);
		TEST_EXPECT("MQTTProperties_write of >10 properties succeeds", rc > 0);

		/* MQTTProperties_read decodes its own leading VBI length prefix, so pptr
		 * must point at the very start of the buffer written by MQTTProperties_write */
		pptr = buf;
		rc = MQTTProperties_read(&readProps, &pptr, buf + sizeof(buf));
		TEST_EXPECT("MQTTProperties_read of >10 properties succeeds", rc == 1);
		TEST_EXPECT("MQTTProperties_read grows the array to hold all properties",
				readProps.count == numProps && readProps.max_count >= numProps);

		MQTTProperties_free(&writeProps);
		MQTTProperties_free(&readProps);
	}

	/* MQTTProperties_read: a corrupt property (unknown identifier) mid-buffer -> MQTTPACKET_BAD */
	{
		char buf[8];
		char* pptr = buf;
		MQTTProperties readProps = MQTTProperties_initializer;

		buf[0] = 1;    /* VBI: 1 byte of properties follows */
		buf[1] = (char)0x7F; /* an identifier that isn't in the known property table */
		rc = MQTTProperties_read(&readProps, &pptr, buf + 2);
		TEST_EXPECT("MQTTProperties_read with an unknown property id fails", rc == MQTTPACKET_BAD);
	}

	/* MQTTProperties_copy: source list has a manually-injected invalid identifier,
	 * which should be skipped/logged rather than crashing the copy */
	{
		MQTTProperties badProps = MQTTProperties_initializer;
		MQTTProperties copied;
		MQTTProperty p;

		memset(&p, 0, sizeof(p));
		p.identifier = MQTTPROPERTY_CODE_MAXIMUM_QOS;
		p.value.byte = 1;
		MQTTProperties_add(&badProps, &p);

		/* bypass validation: hand-corrupt the stored identifier after adding it */
		badProps.array[0].identifier = (enum MQTTPropertyCodes)9999;

		copied = MQTTProperties_copy(&badProps);
		TEST_EXPECT("MQTTProperties_copy with a corrupt source entry doesn't crash and copies nothing",
				copied.count == 0);

		badProps.array[0].identifier = MQTTPROPERTY_CODE_MAXIMUM_QOS; /* restore so free() is safe */
		MQTTProperties_free(&badProps);
		MQTTProperties_free(&copied);
	}

	/* MQTTProperties_getNumericValueAt: BYTE type, and the "unsupported type" default */
	{
		MQTTProperties numProps = MQTTProperties_initializer;
		MQTTProperty p;
		int64_t v;

		memset(&p, 0, sizeof(p));
		p.identifier = MQTTPROPERTY_CODE_MAXIMUM_QOS; /* BYTE type */
		p.value.byte = 7;
		MQTTProperties_add(&numProps, &p);

		v = MQTTProperties_getNumericValue(&numProps, MQTTPROPERTY_CODE_MAXIMUM_QOS);
		TEST_EXPECT("MQTTProperties_getNumericValue reads a BYTE property", v == 7);

		memset(&p, 0, sizeof(p));
		p.identifier = MQTTPROPERTY_CODE_CONTENT_TYPE; /* UTF-8 string: unsupported for numeric read */
		p.value.data.data = (char*)"text/plain";
		p.value.data.len = (int)strlen("text/plain");
		MQTTProperties_add(&numProps, &p);

		v = MQTTProperties_getNumericValue(&numProps, MQTTPROPERTY_CODE_CONTENT_TYPE);
		TEST_EXPECT("MQTTProperties_getNumericValue on a non-numeric type returns the default", v == -999999);

		MQTTProperties_free(&numProps);
	}

	/* MQTTProperties_getPropertyAt: index > 0 to find the second occurrence */
	{
		MQTTProperties userProps = MQTTProperties_initializer;
		MQTTProperty p;
		MQTTProperty* found;

		memset(&p, 0, sizeof(p));
		p.identifier = MQTTPROPERTY_CODE_USER_PROPERTY;
		p.value.data.data = (char*)"k1";
		p.value.data.len = 2;
		p.value.value.data = (char*)"v1";
		p.value.value.len = 2;
		MQTTProperties_add(&userProps, &p);

		p.value.data.data = (char*)"k2";
		p.value.value.data = (char*)"v2";
		MQTTProperties_add(&userProps, &p);

		found = MQTTProperties_getPropertyAt(&userProps, MQTTPROPERTY_CODE_USER_PROPERTY, 1);
		TEST_EXPECT("MQTTProperties_getPropertyAt(index=1) finds the second occurrence",
				found != NULL && strncmp(found->value.data.data, "k2", 2) == 0);

		MQTTProperties_free(&userProps);
	}

	MQTTProperties_free(&props);
}


/* ---------------------------------------------------------------------- */
/* Received acknowledgement packets: MQTTPacket_ack */
/* ---------------------------------------------------------------------- */

static Ack* parse_ack(int MQTTVersion, int type, const char* bytes, size_t len)
{
	Header header;
	char* buf = malloc(len ? len : 1);
	Ack* ack;

	memcpy(buf, bytes, len);
	header.byte = 0;
	header.bits.type = type;
	if (type == PUBREL)
		header.bits.qos = 1;
	ack = MQTTPacket_ack(MQTTVersion, header.byte, buf, len);
	free(buf);
	return ack;
}

/* An MQTT 5 AUTH packet, like DISCONNECT, has no packet identifier: just an optional
 * reason code, then optional properties. It was parsed as if it had one, so its reason
 * code and properties were read from the wrong place. The other acks are checked too,
 * as they share the code. */
static void test_ack_packets(void)
{
	/* AUTH: continue authentication (0x18), with authentication method "SCRM" and data "xy" */
	static const char auth[] = {0x18, 0x0c, 0x15, 0x00, 0x04, 'S', 'C', 'R', 'M', 0x16, 0x00, 0x02, 'x', 'y'};
	/* PUBACK: msgid 0x1234, no matching subscribers (0x10), reason string "no" */
	static const char puback[] = {0x12, 0x34, 0x10, 0x05, 0x1f, 0x00, 0x02, 'n', 'o'};
	/* DISCONNECT: server shutting down (0x8b), with no properties */
	static const char disconnect[] = {(char)0x8b, 0x00};
	Ack* ack;

	ack = parse_ack(MQTTVERSION_5, AUTH, auth, sizeof(auth));
	TEST_EXPECT("auth parsed", ack != NULL);
	if (ack)
	{
		TEST_EXPECT("auth has no msgid", ack->msgId == 0);
		TEST_EXPECT("auth reason code", ack->rc == MQTTREASONCODE_CONTINUE_AUTHENTICATION);
		TEST_EXPECT("auth property count", ack->properties.count == 2);
		TEST_EXPECT("auth method", MQTTProperties_hasProperty(&ack->properties, MQTTPROPERTY_CODE_AUTHENTICATION_METHOD));
		TEST_EXPECT("auth data", MQTTProperties_hasProperty(&ack->properties, MQTTPROPERTY_CODE_AUTHENTICATION_DATA));
		MQTTPacket_freeAck(ack);
	}

	/* a remaining length of 0 means success, and 1 is the reason code alone */
	ack = parse_ack(MQTTVERSION_5, AUTH, auth, 0);
	TEST_EXPECT("auth empty parsed", ack != NULL && ack->rc == MQTTREASONCODE_SUCCESS && ack->properties.count == 0);
	if (ack)
		MQTTPacket_freeAck(ack);
	ack = parse_ack(MQTTVERSION_5, AUTH, auth, 1);
	TEST_EXPECT("auth reason code only", ack != NULL && ack->rc == MQTTREASONCODE_CONTINUE_AUTHENTICATION && ack->properties.count == 0);
	if (ack)
		MQTTPacket_freeAck(ack);

	ack = parse_ack(MQTTVERSION_5, PUBACK, puback, sizeof(puback));
	TEST_EXPECT("puback parsed", ack != NULL);
	if (ack)
	{
		TEST_EXPECT("puback msgid", ack->msgId == 0x1234);
		TEST_EXPECT("puback reason code", ack->rc == MQTTREASONCODE_NO_MATCHING_SUBSCRIBERS);
		TEST_EXPECT("puback reason string", ack->properties.count == 1 &&
			MQTTProperties_hasProperty(&ack->properties, MQTTPROPERTY_CODE_REASON_STRING));
		MQTTPacket_freeAck(ack);
	}
	ack = parse_ack(MQTTVERSION_5, PUBACK, puback, 2); /* msgid only: success */
	TEST_EXPECT("puback msgid only", ack != NULL && ack->msgId == 0x1234 && ack->rc == MQTTREASONCODE_SUCCESS);
	if (ack)
		MQTTPacket_freeAck(ack);
	ack = parse_ack(MQTTVERSION_5, PUBREL, puback, 1); /* too short for the msgid */
	TEST_EXPECT("pubrel too short rejected", ack == NULL);
	ack = parse_ack(MQTTVERSION_3_1_1, PUBCOMP, puback, 2);
	TEST_EXPECT("mqtt 3.1.1 pubcomp", ack != NULL && ack->msgId == 0x1234);
	if (ack)
		MQTTPacket_freeAck(ack);

	ack = parse_ack(MQTTVERSION_5, DISCONNECT, disconnect, sizeof(disconnect));
	TEST_EXPECT("disconnect parsed", ack != NULL && ack->rc == MQTTREASONCODE_SERVER_SHUTTING_DOWN && ack->properties.count == 0);
	if (ack)
		MQTTPacket_freeAck(ack);
}


/* ---------------------------------------------------------------------- */
/* Log trace queue */
/* ---------------------------------------------------------------------- */

static unsigned int trace_entries_seen = 0u;

static void count_trace_entry(enum LOG_LEVELS level, const char* message)
{
	(void)level;
	(void)message;
	++trace_entries_seen;
}


/* ---------------------------------------------------------------------- */
/* Heap tracking and socket buffers: allocations which can't be made */
/* ---------------------------------------------------------------------- */

#if !defined(HIGH_PERFORMANCE)
/* a size which overflows when the heap tracking rounds it up and adds its eyecatchers */
#define OVERFLOWING_SIZE (SIZE_MAX - 4)

static void test_heap_overflow(void)
{
	char* p = NULL;
	char* q = NULL;

	TEST_EXPECT("malloc of a size which overflows fails", malloc(OVERFLOWING_SIZE) == NULL);

	if ((p = malloc(32)) != NULL)
	{
		memset(p, 'x', 32);
		q = realloc(p, OVERFLOWING_SIZE);
		TEST_EXPECT("realloc to a size which overflows fails", q == NULL);
		TEST_EXPECT("realloc to a size which overflows keeps the block", Heap_findItem(p) != NULL && p[31] == 'x');
		free(q ? q : p);
	}

	p = realloc(NULL, 40);
	TEST_EXPECT("realloc of NULL allocates", p != NULL && Heap_findItem(p) != NULL);
	if (p)
	{
		memset(p, 'y', 40);
		free(p);
	}
}

static void test_socketbuffer_nomem(void)
{
	const SOCKET s1 = 1001, s2 = 1002, s3 = 1003;
	size_t len = 99;
	char* buf = NULL;

	SocketBuffer_initialize();

	/* the default queue, which is shared by the sockets which have no data queued */
	buf = SocketBuffer_getQueuedData(s1, OVERFLOWING_SIZE, &len);
	TEST_EXPECT("a buffer which can't be allocated is NULL", buf == NULL && len == 0);
	buf = SocketBuffer_getQueuedData(s2, 100, &len);
	TEST_EXPECT("the next read of another socket gets a buffer", buf != NULL && len == 0);
	if (buf)
		memset(buf, 'a', 100); /* the buffer must have the length asked for */
	SocketBuffer_complete(s2);

	/* a queue of a socket with data queued */
	if ((buf = SocketBuffer_getQueuedData(s3, 10, &len)) != NULL)
	{
		memset(buf, 'b', 5);
		SocketBuffer_interrupted(s3, 5);
		buf = SocketBuffer_getQueuedData(s3, OVERFLOWING_SIZE, &len);
		TEST_EXPECT("a buffer with data queued which can't be allocated is NULL", buf == NULL && len == 0);
		buf = SocketBuffer_getQueuedData(s3, 50, &len);
		TEST_EXPECT("the next read of the socket gets a buffer", buf != NULL && len == 0);
		if (buf)
			memset(buf, 'c', 50);
		SocketBuffer_complete(s3);
	}
	buf = SocketBuffer_getQueuedData(s1, 200, &len);
	TEST_EXPECT("a read of the first socket gets a buffer", buf != NULL && len == 0);
	if (buf)
		memset(buf, 'd', 200);
	SocketBuffer_complete(s1);

	SocketBuffer_terminate();
}
#endif /* !HIGH_PERFORMANCE */


/* The trace queue is a ring buffer of trace_settings.max_trace_entries entries,
 * so the valid indexes are 0 to max_trace_entries - 1. An application can change
 * that setting at any time. Log_pretrace() then reallocates the queue, and it
 * must bring the stored ring indexes back into range when the queue shrinks.
 * This test shrinks the queue to exactly the current write index, which is the
 * smallest index the bounds check has to reject. */
static void test_log_trace_queue_shrink(void)
{
	const int saved_max = trace_settings.max_trace_entries;
	const enum LOG_LEVELS saved_level = trace_settings.trace_level;
	int i;

	Log_terminate();
	trace_settings.max_trace_entries = 10;
	Log_initialize(NULL);
	trace_settings.trace_level = TRACE_MAXIMUM;
	Log_setTraceCallback(count_trace_entry);

	/* Use 5 of the 10 slots. The write index is now 5 and has not wrapped. */
	for (i = 0; i < 5; ++i)
		Log(TRACE_MAXIMUM, -1, "entry %d before the resize", i);

	/* Shrink the queue to 5 entries. Slot 5 no longer exists. */
	trace_settings.max_trace_entries = 5;

	/* The write index must return to a valid slot, and stay in range. */
	for (i = 0; i < 20; ++i)
		Log(TRACE_MAXIMUM, -1, "entry %d after the resize", i);

	TEST_EXPECT("every trace entry reaches the trace callback across a queue resize",
			trace_entries_seen == 25u);

	Log_setTraceCallback(NULL);
	Log_terminate();
	trace_settings.max_trace_entries = saved_max;
	trace_settings.trace_level = saved_level;
}


/* ---------------------------------------------------------------------- */
/* Fields longer than their 2-byte length field can describe (issue #1746) */
/* ---------------------------------------------------------------------- */

static void test_property_lengths(void)
{
	MQTTProperties props = MQTTProperties_initializer;
	MQTTProperties manual = MQTTProperties_initializer;
	MQTTProperty prop;
	MQTTProperty manual_prop;
	char* data = malloc(MQTT_MAX_FIELD_LENGTH + 1);
	int rc;

	if (data == NULL)
	{
		TEST_EXPECT("allocate the long property value", 0);
		return;
	}
	memset(data, 'a', MQTT_MAX_FIELD_LENGTH + 1);

	memset(&prop, 0, sizeof(prop));
	prop.identifier = MQTTPROPERTY_CODE_CONTENT_TYPE;
	prop.value.data.data = data;
	prop.value.data.len = MQTT_MAX_FIELD_LENGTH;
	rc = MQTTProperties_add(&props, &prop);
	TEST_EXPECT("MQTTProperties_add accepts a string of 65535 bytes", rc == 0 && props.count == 1);

	prop.value.data.len = MQTT_MAX_FIELD_LENGTH + 1;
	rc = MQTTProperties_add(&props, &prop);
	TEST_EXPECT("MQTTProperties_add rejects a string of 65536 bytes",
			rc == MQTTASYNC_BAD_STRUCTURE && props.count == 1);

	prop.identifier = MQTTPROPERTY_CODE_CORRELATION_DATA;
	rc = MQTTProperties_add(&props, &prop);
	TEST_EXPECT("MQTTProperties_add rejects binary data of 65536 bytes",
			rc == MQTTASYNC_BAD_STRUCTURE && props.count == 1);

	prop.identifier = MQTTPROPERTY_CODE_USER_PROPERTY;
	prop.value.data.len = 4;
	prop.value.value.data = data;
	prop.value.value.len = MQTT_MAX_FIELD_LENGTH + 1;
	rc = MQTTProperties_add(&props, &prop);
	TEST_EXPECT("MQTTProperties_add rejects a user property value of 65536 bytes",
			rc == MQTTASYNC_BAD_STRUCTURE && props.count == 1);

	prop.value.data.len = MQTT_MAX_FIELD_LENGTH + 1;
	prop.value.value.len = 4;
	rc = MQTTProperties_add(&props, &prop);
	TEST_EXPECT("MQTTProperties_add rejects a user property name of 65536 bytes",
			rc == MQTTASYNC_BAD_STRUCTURE && props.count == 1);

	TEST_EXPECT("MQTTProperties_lengthsValid accepts a list built by MQTTProperties_add",
			MQTTProperties_lengthsValid(&props) == 1);
	TEST_EXPECT("MQTTProperties_lengthsValid accepts NULL", MQTTProperties_lengthsValid(NULL) == 1);

	/* a list built without MQTTProperties_add */
	memset(&manual_prop, 0, sizeof(manual_prop));
	manual_prop.identifier = MQTTPROPERTY_CODE_RESPONSE_TOPIC;
	manual_prop.value.data.data = data;
	manual_prop.value.data.len = MQTT_MAX_FIELD_LENGTH + 1;
	manual.array = &manual_prop;
	manual.count = manual.max_count = 1;
	TEST_EXPECT("MQTTProperties_lengthsValid rejects a string of 65536 bytes",
			MQTTProperties_lengthsValid(&manual) == 0);

	MQTTProperties_free(&props);
	free(data);
}


/* ---------------------------------------------------------------------- */
/* PUBLISH topic names: wildcards are rejected, an empty MQTT 5 topic    */
/* name (topic alias) is accepted                                          */
/* ---------------------------------------------------------------------- */

/* the size of the library's heap, or 0 when it isn't tracked */
static size_t publish_heap_size(void)
{
#if !defined(HIGH_PERFORMANCE)
	return Heap_get_info()->current_size;
#else
	return 0;
#endif
}

static void test_publish_topic_names(void)
{
	/* PUBLISH QoS 0 to "sensor/temp" */
	static const unsigned char plain[] = {0x00, 0x0b, 's', 'e', 'n', 's', 'o', 'r', '/',
		't', 'e', 'm', 'p'};
	/* PUBLISH QoS 0 to "sensor/+/temp" */
	static const unsigned char plus[] = {0x00, 0x0d, 's', 'e', 'n', 's', 'o', 'r', '/', '+', '/',
		't', 'e', 'm', 'p'};
	/* PUBLISH QoS 0 to "sensor/#" */
	static const unsigned char hash[] = {0x00, 0x08, 's', 'e', 'n', 's', 'o', 'r', '/', '#'};
	/* MQTT 5 PUBLISH with a zero-length topic name and Topic Alias 1 */
	static const unsigned char alias[] = {0x00, 0x00, 0x03, 0x23, 0x00, 0x01};
	Publish* pub;
	size_t before;

	TEST_EXPECT("a topic name without a wildcard is valid",
			MQTTPacket_topicNameHasWildcard("sensor/temp", 11) == 0);
	TEST_EXPECT("a topic name with '+' is not valid",
			MQTTPacket_topicNameHasWildcard("sensor/+/temp", 13) == 1);
	TEST_EXPECT("a topic name with '#' is not valid",
			MQTTPacket_topicNameHasWildcard("sensor/#", 8) == 1);
	TEST_EXPECT("an empty topic name is not a wildcard",
			MQTTPacket_topicNameHasWildcard("", 0) == 0);

	before = publish_heap_size();
	pub = MQTTPacket_publish(MQTTVERSION_3_1_1, 0x30, (char*)plain, sizeof(plain));
	TEST_EXPECT("MQTTPacket_publish accepts a plain topic name",
			pub != NULL && pub->topiclen == 11 && strcmp(pub->topic, "sensor/temp") == 0);
	if (pub)
		MQTTPacket_freePublish(pub);

	pub = MQTTPacket_publish(MQTTVERSION_5, 0x30, (char*)alias, sizeof(alias));
	TEST_EXPECT("MQTTPacket_publish accepts an MQTT 5 zero-length topic name with a topic alias",
			pub != NULL && pub->topiclen == 0 && pub->topic[0] == '\0' && pub->properties.count == 1);
	if (pub)
		MQTTPacket_freePublish(pub);

	{
		/* a multibyte UTF-8 topic name whose payload contains '+', '#' and a NUL */
		static const unsigned char boundary[] = {0x00, 0x0d, 's', 'e', 'n', 's', 'o', 'r', 's', '/',
			'c', 'a', 'f', 0xc3, 0xa9, '+', '#', 0x00, 0xc3, 0xa9};
		static const unsigned char boundary_payload[] = {'+', '#', 0x00, 0xc3, 0xa9};

		pub = MQTTPacket_publish(MQTTVERSION_3_1_1, 0x30, (char*)boundary, sizeof(boundary));
		TEST_EXPECT("MQTTPacket_publish accepts a UTF-8 topic name with wildcards only in the payload",
				pub != NULL && pub->topiclen == 13 && strcmp(pub->topic, "sensors/caf\xc3\xa9") == 0 &&
				pub->payloadlen == 5 && memcmp(pub->payload, boundary_payload, sizeof(boundary_payload)) == 0);
		if (pub)
			MQTTPacket_freePublish(pub);
	}

	pub = MQTTPacket_publish(MQTTVERSION_3_1_1, 0x30, (char*)plus, sizeof(plus));
	TEST_EXPECT("MQTTPacket_publish rejects an MQTT 3.1.1 topic name with '+'", pub == NULL);
	if (pub)
		MQTTPacket_freePublish(pub);

	pub = MQTTPacket_publish(MQTTVERSION_3_1_1, 0x30, (char*)hash, sizeof(hash));
	TEST_EXPECT("MQTTPacket_publish rejects an MQTT 3.1.1 topic name with '#'", pub == NULL);
	if (pub)
		MQTTPacket_freePublish(pub);

	{
		/* the MQTT 5 variants also have a zero property length after the topic */
		unsigned char v5plus[sizeof(plus) + 1];
		unsigned char v5hash[sizeof(hash) + 1];

		memcpy(v5plus, plus, sizeof(plus));
		v5plus[sizeof(plus)] = 0x00;
		pub = MQTTPacket_publish(MQTTVERSION_5, 0x30, (char*)v5plus, sizeof(v5plus));
		TEST_EXPECT("MQTTPacket_publish rejects an MQTT 5 topic name with '+'", pub == NULL);
		if (pub)
			MQTTPacket_freePublish(pub);

		memcpy(v5hash, hash, sizeof(hash));
		v5hash[sizeof(hash)] = 0x00;
		pub = MQTTPacket_publish(MQTTVERSION_5, 0x30, (char*)v5hash, sizeof(v5hash));
		TEST_EXPECT("MQTTPacket_publish rejects an MQTT 5 topic name with '#'", pub == NULL);
		if (pub)
			MQTTPacket_freePublish(pub);
	}
	TEST_EXPECT("the rejected topic names left nothing allocated",
			publish_heap_size() == before);
}


#if !defined(_WIN32)
#define SERIALIZER_CASES 11
static int pairs[SERIALIZER_CASES][2];
static int pair_count = 0;

/* A new socket pair for each case, kept open to the end, so that a write left pending on one
 * by a serializer without the length checks can't affect the next case through a reused fd.
 * Returns the end to write to, or -1. */
static int new_pair(void)
{
	int bufsize = 4 * MQTT_MAX_FIELD_LENGTH; /* room for a whole packet of 65 KB */
	int* fds = pairs[pair_count];

	if (pair_count == SERIALIZER_CASES || socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0)
		return -1;
	++pair_count;
	/* neither end blocks: bytes_sent stops when nothing is left, and a serializer that
	 * writes more than the socket buffer holds fails the test instead of hanging it */
	fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL, 0) | O_NONBLOCK);
	fcntl(fds[1], F_SETFL, fcntl(fds[1], F_GETFL, 0) | O_NONBLOCK);
	setsockopt(fds[0], SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
	setsockopt(fds[1], SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
	return fds[0];
}


/* how many bytes a serializer wrote to the newest socket pair */
/* how many bytes a serializer wrote to the newest socket pair, copied to out
 * if it is not NULL and they fit */
static ssize_t bytes_sent_into(char* out, size_t outsize)
{
	char buf[1024];
	ssize_t total = 0, got;

	while ((got = read(pairs[pair_count - 1][1], buf, sizeof(buf))) > 0)
	{
		if (out != NULL && total + got <= (ssize_t)outsize)
			memcpy(out + total, buf, (size_t)got);
		total += got;
	}
	return total;
}

/* how many bytes a serializer wrote to the newest socket pair */
static ssize_t bytes_sent(void)
{
	return bytes_sent_into(NULL, 0);
}


static void test_serializer_lengths(void)
{
	char* topic = malloc(MQTT_MAX_FIELD_LENGTH + 2);
	char shorttopic[] = "issue1746";
	char wildcard_plus[] = "sensor/+/temp";
	char wildcard_hash[] = "sensor/#";
	Clients client;
	Publish pub;
	List* topics = NULL;
	List* qoss = NULL;
	int qos = 1;
	int rc, i;

	if (topic == NULL)
	{
		TEST_EXPECT("allocate the long topic", 0);
		return;
	}
	memset(topic, 'a', MQTT_MAX_FIELD_LENGTH + 1);
	topic[MQTT_MAX_FIELD_LENGTH + 1] = '\0';
	Socket_outInitialize();

	memset(&client, 0, sizeof(client));
	client.MQTTVersion = MQTTVERSION_3_1_1;
	client.clientID = topic;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_connect(&client, MQTTVERSION_3_1_1, NULL, NULL);
	TEST_EXPECT("MQTTPacket_send_connect refuses a client ID of 65536 bytes",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	client.clientID = shorttopic;
	client.username = topic;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_connect(&client, MQTTVERSION_3_1_1, NULL, NULL);
	TEST_EXPECT("MQTTPacket_send_connect refuses a user name of 65536 bytes",
			rc == SOCKET_ERROR && bytes_sent() == 0);
	client.username = NULL;

	memset(&pub, 0, sizeof(pub));
	pub.topic = topic;
	pub.MQTTVersion = MQTTVERSION_3_1_1;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1746");
	TEST_EXPECT("MQTTPacket_send_publish refuses a topic of 65536 bytes",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	/* the topic is sent with one byte less, so the test above sees the length check */
	topic[MQTT_MAX_FIELD_LENGTH] = '\0';
	client.net.socket = new_pair();
	rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1746");
	TEST_EXPECT("MQTTPacket_send_publish sends a topic of 65535 bytes",
			rc == TCPSOCKET_COMPLETE && bytes_sent() == 1 + 3 + 2 + MQTT_MAX_FIELD_LENGTH);
	topic[MQTT_MAX_FIELD_LENGTH] = 'a';

	/* MQTT-4.7.1-1: a PUBLISH topic name must not contain a wildcard */
	pub.topic = wildcard_plus;
	pub.MQTTVersion = MQTTVERSION_3_1_1;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1677");
	TEST_EXPECT("MQTTPacket_send_publish refuses an MQTT 3.1.1 topic with '+'",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	pub.topic = wildcard_hash;
	pub.MQTTVersion = MQTTVERSION_3_1_1;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1677");
	TEST_EXPECT("MQTTPacket_send_publish refuses an MQTT 3.1.1 topic with '#'",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	pub.topic = wildcard_plus;
	pub.MQTTVersion = MQTTVERSION_5;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1677");
	TEST_EXPECT("MQTTPacket_send_publish refuses an MQTT 5 topic with '+'",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	pub.topic = wildcard_hash;
	pub.MQTTVersion = MQTTVERSION_5;
	client.net.socket = new_pair();
	rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1677");
	TEST_EXPECT("MQTTPacket_send_publish refuses an MQTT 5 topic with '#'",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	/* an empty MQTT 5 topic name with Topic Alias 1: a QoS 0 PUBLISH of 8 bytes */
	{
		MQTTProperty alias_prop;
		MQTTProperties alias_props = MQTTProperties_initializer;
		static const unsigned char alias_packet[] = {0x30, 0x06, 0x00, 0x00, 0x03, 0x23, 0x00, 0x01};
		char sent[8];

		memset(&alias_prop, 0, sizeof(alias_prop));
		alias_prop.identifier = MQTTPROPERTY_CODE_TOPIC_ALIAS;
		alias_prop.value.integer2 = 1;
		alias_props.array = &alias_prop;
		alias_props.count = alias_props.max_count = 1;
		alias_props.length = 1 + 2; /* property identifier and two byte integer */

		pub.topic = "";
		pub.MQTTVersion = MQTTVERSION_5;
		pub.properties = alias_props;
		client.net.socket = new_pair();
		rc = MQTTPacket_send_publish(&pub, 0, 0, 0, &client.net, "issue1677");
		TEST_EXPECT("MQTTPacket_send_publish sends an empty MQTT 5 topic name with Topic Alias 1",
				rc == TCPSOCKET_COMPLETE &&
				bytes_sent_into(sent, sizeof(sent)) == (ssize_t)sizeof(alias_packet) &&
				memcmp(sent, alias_packet, sizeof(alias_packet)) == 0);
		memset(&pub.properties, 0, sizeof(pub.properties));
	}
	pub.MQTTVersion = MQTTVERSION_3_1_1;

	topics = ListInitialize();
	qoss = ListInitialize();
	ListAppend(topics, topic, strlen(topic) + 1);
	ListAppend(qoss, &qos, sizeof(qos));
	client.net.socket = new_pair();
	rc = MQTTPacket_send_subscribe(topics, qoss, NULL, NULL, 1, 0, &client);
	TEST_EXPECT("MQTTPacket_send_subscribe refuses a topic filter of 65536 bytes",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	client.net.socket = new_pair();
	rc = MQTTPacket_send_unsubscribe(topics, NULL, 1, 0, &client);
	TEST_EXPECT("MQTTPacket_send_unsubscribe refuses a topic filter of 65536 bytes",
			rc == SOCKET_ERROR && bytes_sent() == 0);

	/* the lists don't own their contents */
	ListFreeNoContent(topics);
	ListFreeNoContent(qoss);
	for (i = 0; i < pair_count; ++i)
	{
		close(pairs[i][0]);
		close(pairs[i][1]);
	}
	free(topic);
}
#endif


int main(int argc, char** argv)
{
	(void)argc;
	(void)argv;

	/* initialize heap tracking / mutexes used internally by these modules,
	 * without needing an actual network connection. MQTTAsync_global_init()
	 * alone isn't enough: Heap_initialize() is normally only called lazily from
	 * MQTTAsync_createWithOptions, so it's called explicitly here instead. */
	MQTTAsync_global_init(NULL);
#if !defined(HIGH_PERFORMANCE)
	Heap_initialize();
#endif

	test_alpn_copy();
	test_ssl_options_copy();
	test_base64();
	test_tree();
	test_proxy();
	test_utf8();
	test_mqtt_properties();
	test_property_lengths();
	test_publish_topic_names();
#if !defined(_WIN32)
	test_serializer_lengths();
#endif
	test_ack_packets();
#if !defined(_WIN32)
	test_websocket_upgrade_fragmented();
#endif
#if !defined(HIGH_PERFORMANCE)
	test_heap_overflow();
	test_socketbuffer_nomem();
#endif
	test_log_trace_queue_shrink();
#if !defined(_WIN32)
	/* last: on failure this one stops the process, see the comment there */
	test_proxy_connect_fragmented();
#endif

	if (fails)
		printf("%u tests failed\n", fails);
	else
		printf("all tests passed\n");

	return (int)fails;
}
