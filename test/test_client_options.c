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
 * Contributors:
 *    Roman Ondráček - initial implementation
 *******************************************************************************/

/**
 * @file
 * Unit tests for the checking and copying of the will, SSL, user name and password connect
 * options which MQTTClient and MQTTAsync share: MQTTClientOptions_checkConnect and
 * MQTTClientOptions_setConnect. Built with and without OpenSSL, as the client structure and
 * the handling of the SSL options depend on it.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "MQTTAsync.h"
#include "MQTTClientOptions.h"
#include "MQTTPacket.h"
#include "Heap.h"

static unsigned int fails = 0u;

#define TEST_EXPECT(name, x) \
	do { if (!(x)) { fprintf(stderr, "failed test: %s (%s:%d)\n", name, __FILE__, __LINE__); ++fails; } } while (0)


/* a string of the given length, freed by the caller */
static char* long_string(size_t len)
{
	char* s = malloc(len + 1);

	if (s)
	{
		memset(s, 'a', len);
		s[len] = '\0';
	}
	return s;
}


static void test_check_will(void)
{
	MQTTClient_willOptions will = MQTTClient_willOptions_initializer;
	MQTTClientOptions_connect options;
	char* topic = long_string(MQTT_MAX_FIELD_LENGTH + 1);
	char* message = long_string(MQTT_MAX_FIELD_LENGTH + 1);

	memset(&options, '\0', sizeof(options));
	TEST_EXPECT("no options are valid", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);

	will.topicName = "will/topic";
	will.message = "will message";
	options.will = &will;
	TEST_EXPECT("a will is valid", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);

	will.struct_id[3] = 'X';
	TEST_EXPECT("a will with the wrong struct_id is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
	will.struct_id[3] = 'W';
	will.struct_version = 2;
	TEST_EXPECT("a will with an unknown struct_version is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
	will.struct_version = 1;

	will.qos = 3;
	TEST_EXPECT("a will QoS of 3 is refused", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_QOS);
	will.qos = -1;
	TEST_EXPECT("a will QoS of -1 is refused", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_QOS);
	will.qos = 2;

	will.topicName = NULL;
	TEST_EXPECT("a will without a topic is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_NULL_PARAMETER);
	will.topicName = "";
	TEST_EXPECT("a will with an empty topic is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_0_LEN_WILL_TOPIC);
	will.topicName = "will/topic";

	if (topic && message)
	{
		topic[MQTT_MAX_FIELD_LENGTH] = '\0';
		will.topicName = topic;
		TEST_EXPECT("a will topic of 65535 bytes is valid",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
		topic[MQTT_MAX_FIELD_LENGTH] = 'a';
		TEST_EXPECT("a will topic of 65536 bytes is refused",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
		will.topicName = "will/topic";

		will.message = message;
		TEST_EXPECT("a will message of 65536 bytes is refused",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);

		/* a binary payload replaces the message, so the message's length doesn't matter */
		will.payload.data = "payload";
		will.payload.len = 7;
		TEST_EXPECT("a binary will payload is used instead of the message",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
		will.payload.len = MQTT_MAX_FIELD_LENGTH + 1;
		TEST_EXPECT("a binary will payload of 65536 bytes is refused",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
		will.payload.len = -1;
		TEST_EXPECT("a binary will payload with a negative length is refused",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);

		/* there is no binary payload in version 0 of the structure */
		will.struct_version = 0;
		TEST_EXPECT("a binary will payload isn't read from a version 0 structure",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
		will.message = "will message";
		TEST_EXPECT("a version 0 will with a short message is valid",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
	}
	free(topic);
	free(message);
}


static void test_check_credentials(void)
{
	MQTTClientOptions_connect options;
	char* text = long_string(MQTT_MAX_FIELD_LENGTH + 1);
	const char bad_utf8[] = { 'u', (char)0xC3, (char)0x28, '\0' };

	memset(&options, '\0', sizeof(options));
	options.username = "user";
	options.password = "password";
	TEST_EXPECT("a user name and password are valid", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);

	options.username = bad_utf8;
	TEST_EXPECT("a user name which isn't UTF-8 is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_UTF8_STRING);
	options.username = "user";
	options.password = bad_utf8;
	TEST_EXPECT("a password which isn't UTF-8 is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_UTF8_STRING);
	options.password = "password";

	if (text)
	{
		options.username = text;
		TEST_EXPECT("a user name of 65536 bytes is refused",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
		options.username = "user";
		options.password = text;
		TEST_EXPECT("a password of 65536 bytes is refused",
				MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
		options.password = "password";
	}

	/* the binary password is only used without a password */
	options.binarypwd = "\0\1\2";
	options.binarypwdlen = -1;
	TEST_EXPECT("a binary password isn't checked when there is a password",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
	options.password = NULL;
	TEST_EXPECT("a binary password with a negative length is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
	options.binarypwdlen = MQTT_MAX_FIELD_LENGTH + 1;
	TEST_EXPECT("a binary password of 65536 bytes is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
	options.binarypwdlen = 3;
	TEST_EXPECT("a binary password is valid", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
	free(text);
}


static void test_check_properties(void)
{
	MQTTClientOptions_connect options;
	MQTTProperty property;
	MQTTProperties properties = MQTTProperties_initializer;
	char content_type[] = "text/plain";

	memset(&options, '\0', sizeof(options));
	memset(&property, '\0', sizeof(property));
	property.identifier = MQTTPROPERTY_CODE_CONTENT_TYPE;
	property.value.data.data = content_type;
	property.value.data.len = 10;
	properties.array = &property;
	properties.count = properties.max_count = 1;

	options.connectProperties = &properties;
	TEST_EXPECT("connect properties are valid", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
	property.value.data.len = MQTT_MAX_FIELD_LENGTH + 1;
	TEST_EXPECT("a connect property of 65536 bytes is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
	options.connectProperties = NULL;
	options.willProperties = &properties;
	TEST_EXPECT("a will property of 65536 bytes is refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
}


static void test_check_ssl(void)
{
	MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
	MQTTClientOptions_connect options;

	memset(&options, '\0', sizeof(options));
	options.ssl = &ssl;
	TEST_EXPECT("SSL options are valid", MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
	ssl.struct_version = 6;
#if defined(OPENSSL)
	TEST_EXPECT("SSL options with an unknown struct_version are refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
	ssl.struct_version = 5;
	ssl.struct_id[0] = 'X';
	TEST_EXPECT("SSL options with the wrong struct_id are refused",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_BAD_STRUCTURE);
#else
	/* MQTTClient ignores them without OpenSSL, and MQTTAsync refuses them itself */
	TEST_EXPECT("SSL options aren't checked without OpenSSL",
			MQTTClientOptions_checkConnect(&options) == MQTTCLIENT_SUCCESS);
#endif
}


static void test_set(void)
{
	Clients client;
	MQTTClient_willOptions will = MQTTClient_willOptions_initializer;
	MQTTClientOptions_connect options;
	char topic[] = "will/topic";
	char message[] = "will message";
	char username[] = "user";
	char password[] = "password";
	const unsigned char binary[] = { 0x00, 0x01, 0xFF };

	memset(&client, '\0', sizeof(client));
	memset(&options, '\0', sizeof(options));
	will.topicName = topic;
	will.message = message;
	will.qos = 1;
	will.retained = 1;
	options.will = &will;
	options.username = username;
	options.password = password;

	TEST_EXPECT("options are set", MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("the will is copied", client.will != NULL && client.will->topic != topic &&
			strcmp(client.will->topic, "will/topic") == 0 && client.will->qos == 1 && client.will->retained == 1 &&
			client.will->payloadlen == (int)strlen(message) && client.will->payload != message &&
			memcmp(client.will->payload, message, strlen(message)) == 0);
	TEST_EXPECT("the user name and password are copied", client.username != NULL && client.username != username &&
			strcmp(client.username, "user") == 0 && client.password != password &&
			client.passwordlen == (int)strlen(password) && memcmp(client.password, password, strlen(password)) == 0);

	/* the caller may reuse its buffers after connect */
	memset(topic, 'x', strlen(topic));
	memset(message, 'x', strlen(message));
	memset(username, 'x', strlen(username));
	memset(password, 'x', strlen(password));
	TEST_EXPECT("the copies are independent of the caller's buffers",
			strcmp(client.will->topic, "will/topic") == 0 && memcmp(client.will->payload, "will message", 12) == 0 &&
			strcmp(client.username, "user") == 0 && memcmp(client.password, "password", 8) == 0);

	/* a binary will payload and password, replacing the previous options */
	will.struct_version = 1;
	will.topicName = "other/topic";
	will.message = NULL;
	will.payload.data = binary;
	will.payload.len = sizeof(binary);
	options.username = NULL;
	options.password = NULL;
	options.binarypwd = binary;
	options.binarypwdlen = sizeof(binary);
	TEST_EXPECT("options are replaced", MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("the binary will payload is copied", client.will != NULL &&
			strcmp(client.will->topic, "other/topic") == 0 && client.will->payloadlen == (int)sizeof(binary) &&
			memcmp(client.will->payload, binary, sizeof(binary)) == 0);
	TEST_EXPECT("the previous user name is removed", client.username == NULL);
	TEST_EXPECT("the binary password is copied", client.password != NULL && client.password != (const void*)binary &&
			client.passwordlen == (int)sizeof(binary) && memcmp(client.password, binary, sizeof(binary)) == 0);

	/* a will without a message has no payload */
	will.payload.data = NULL;
	will.payload.len = 0;
	TEST_EXPECT("a will without a payload is set", MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("a will without a message has no payload",
			client.will != NULL && client.will->payload == NULL && client.will->payloadlen == 0);

	/* no options remove them all */
	memset(&options, '\0', sizeof(options));
	TEST_EXPECT("options are removed", MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("no will, user name or password is left", client.will == NULL && client.username == NULL &&
			client.password == NULL && client.passwordlen == 0);
}


/* Through MQTTAsync_connect, only the fields which exist in the version of the connect options
 * structure are checked. Each case fails a check made after them, so nothing is sent. */
static void test_async_connect_versions(void)
{
	MQTTAsync client = NULL;
	MQTTAsync_connectOptions options = MQTTAsync_connectOptions_initializer;
	MQTTAsync_connectOptions options5 = MQTTAsync_connectOptions_initializer5;
	MQTTProperty property;
	MQTTProperties properties = MQTTProperties_initializer;
	char content_type[] = "text/plain";

	if (MQTTAsync_create(&client, "tcp://localhost:1883", "test_client_options", MQTTCLIENT_PERSISTENCE_NONE,
			NULL) != MQTTASYNC_SUCCESS)
	{
		TEST_EXPECT("the client is created", 0);
		return;
	}

	/* the binary password only exists in version 5 and later structures */
	options.struct_version = 4;
	options.MQTTVersion = MQTTVERSION_5; /* refused for a client not created for MQTT 5 */
	options.binarypwd.data = "password";
	options.binarypwd.len = -1;
	TEST_EXPECT("the binary password isn't read from a version 4 structure",
			MQTTAsync_connect(client, &options) == MQTTASYNC_WRONG_MQTT_VERSION);
	options.struct_version = 5;
	TEST_EXPECT("the binary password is checked in a version 5 structure",
			MQTTAsync_connect(client, &options) == MQTTASYNC_BAD_STRUCTURE);

	/* the properties are only used for MQTT 5 */
	memset(&property, '\0', sizeof(property));
	property.identifier = MQTTPROPERTY_CODE_CONTENT_TYPE;
	property.value.data.data = content_type;
	property.value.data.len = MQTT_MAX_FIELD_LENGTH + 1;
	properties.array = &property;
	properties.count = properties.max_count = 1;
	options5.MQTTVersion = MQTTVERSION_3_1_1;
	options5.cleanstart = 0;
	options5.cleansession = 1;
	options5.connectProperties = &properties; /* refused for MQTT 3.1.1 */
	TEST_EXPECT("the properties aren't checked for MQTT 3.1.1",
			MQTTAsync_connect(client, &options5) == MQTTASYNC_BAD_MQTT_OPTION);

#if !defined(OPENSSL)
	{
		MQTTAsync_connectOptions ssl_options = MQTTAsync_connectOptions_initializer;
		MQTTAsync_SSLOptions ssl = MQTTAsync_SSLOptions_initializer;

		ssl_options.ssl = &ssl;
		TEST_EXPECT("SSL options are refused without OpenSSL",
				MQTTAsync_connect(client, &ssl_options) == MQTTASYNC_SSL_NOT_SUPPORTED);
	}
#endif
	MQTTAsync_destroy(&client);
}


#if defined(OPENSSL)
static void test_set_ssl(void)
{
	Clients client;
	MQTTClient_willOptions will = MQTTClient_willOptions_initializer;
	MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
	MQTTClientOptions_connect options;
	const unsigned char bad_protos[] = { 0x05, 'm', 'q', 't', 't' };
	willMessages* previous_will = NULL;
	const char* previous_username = NULL;
	const void* previous_password = NULL;
	MQTTClient_SSLOptions* previous_ssl = NULL;

	memset(&client, '\0', sizeof(client));
	memset(&options, '\0', sizeof(options));
	will.topicName = "will/topic";
	will.message = "will message";
	ssl.trustStore = "ca.pem";
	options.will = &will;
	options.ssl = &ssl;
	options.username = "user";
	options.password = "password";

	TEST_EXPECT("SSL options are set", MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("the SSL options are copied", client.sslopts != NULL && client.sslopts != &ssl &&
			client.sslopts->trustStore != ssl.trustStore && strcmp(client.sslopts->trustStore, "ca.pem") == 0);

	/* a failure after the will is copied leaves the client's options as they were, and frees the
	 * copies made, which LeakSanitizer or the heap tracking would report */
	previous_will = client.will;
	previous_username = client.username;
	previous_password = client.password;
	previous_ssl = client.sslopts;
	will.topicName = "other/topic";
	ssl.protos = bad_protos;
	ssl.protos_len = sizeof(bad_protos);
	options.username = "other";
	TEST_EXPECT("SSL options with an invalid ALPN list are refused",
			MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_BAD_STRUCTURE);
	TEST_EXPECT("a refused set leaves the options unchanged", client.will == previous_will &&
			strcmp(client.will->topic, "will/topic") == 0 && client.username == previous_username &&
			strcmp(client.username, "user") == 0 && client.password == previous_password &&
			client.passwordlen == 8 && client.sslopts == previous_ssl);

	/* no SSL options remove them */
	memset(&options, '\0', sizeof(options));
	TEST_EXPECT("SSL options are removed", MQTTClientOptions_setConnect(&client, &options) == MQTTCLIENT_SUCCESS);
	TEST_EXPECT("no SSL options are left", client.sslopts == NULL && client.will == NULL &&
			client.username == NULL && client.password == NULL);
}
#endif


int main(int argc, char** argv)
{
	MQTTAsync_init_options inits = MQTTAsync_init_options_initializer;

	(void)argc;
	(void)argv;

	inits.do_openssl_init = 1;
	MQTTAsync_global_init(&inits);
#if !defined(HIGH_PERFORMANCE)
	Heap_initialize();
#endif

	test_check_will();
	test_check_credentials();
	test_check_properties();
	test_check_ssl();
	test_set();
#if defined(OPENSSL)
	test_set_ssl();
#endif

#if !defined(HIGH_PERFORMANCE)
	{
		heap_info* heap = Heap_get_info();

		TEST_EXPECT("nothing is left allocated", heap->current_size == 0);
	}
#endif
	/* last, as it leaves the library's global data allocated */
	test_async_connect_versions();

	if (fails)
		printf("%u tests failed\n", fails);
	else
		printf("all tests passed\n");

	return (int)fails;
}
