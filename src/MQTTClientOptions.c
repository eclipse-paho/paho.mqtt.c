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
 * \brief Checking and copying of application supplied client options
 *
 * The options of MQTTClient and MQTTAsync have the same layout and error codes, so
 * both clients share these functions.
 */

#include <stdlib.h>
#include <string.h>

#include "MQTTClientOptions.h"
#include "MQTTPacket.h"
#include "MQTTProtocolClient.h"
#include "StackTrace.h"
#include "utf-8.h"

#include "Heap.h" /* must always be the last header as malloc, free are redefined */

#define URI_TCP   "tcp://"
#define URI_MQTT  "mqtt://"
#define URI_WS    "ws://"
#define URI_WSS   "wss://"
#define URI_SSL   "ssl://"
#define URI_TLS   "tls://"
#define URI_MQTTS "mqtts://"
#define URI_UNIX  "unix://"


/**
 * Find the transport selected by the scheme of a server URI.
 * @param uri the server URI, with or without a scheme
 * @param transport set to the transport of the URI: all fields are set, so none is
 * left over from another URI
 * @return the URI after its scheme, the URI itself if it has none, or NULL if this
 * build doesn't support the scheme
 */
const char* MQTTClientOptions_parseURIScheme(const char* uri, MQTTClientOptions_transport* transport)
{
	static const struct
	{
		const char* scheme;
		MQTTClientOptions_transport transport;
	} schemes[] =
	{
		{URI_TCP, {0, 0, 0}},
		{URI_MQTT, {0, 0, 0}},
		{URI_WS, {0, 1, 0}},
#if defined(OPENSSL)
		{URI_SSL, {1, 0, 0}},
		{URI_TLS, {1, 0, 0}},
		{URI_MQTTS, {1, 0, 0}},
		{URI_WSS, {1, 1, 0}},
#endif
#if defined(UNIXSOCK)
		{URI_UNIX, {0, 0, 1}},
#endif
	};
	const char* rc = NULL;
	size_t i;

	FUNC_ENTRY;
	memset(transport, '\0', sizeof(MQTTClientOptions_transport));
	if (strstr(uri, "://") == NULL)
		rc = uri;
	else
	{
		for (i = 0; i < sizeof(schemes) / sizeof(schemes[0]); ++i)
		{
			size_t len = strlen(schemes[i].scheme);

			if (strncmp(schemes[i].scheme, uri, len) == 0)
			{
				*transport = schemes[i].transport;
				rc = uri + len;
				break;
			}
		}
	}
	FUNC_EXIT;
	return rc;
}


/**
 * Check the server URI, client ID and persistence type given to create a client.
 * @param serverURI the server URI
 * @param clientId the client ID
 * @param persistence_type the type of persistence
 * @param transport set to the transport of the server URI
 * @param address set to the server URI after its scheme
 * @return MQTTCLIENT_SUCCESS, MQTTCLIENT_NULL_PARAMETER if there is no server URI or client ID,
 * MQTTCLIENT_BAD_UTF8_STRING if the client ID isn't valid UTF-8, MQTTCLIENT_BAD_STRUCTURE if it is
 * longer than 65535 bytes, MQTTCLIENT_PERSISTENCE_ERROR if it is empty with the default
 * persistence, which names its store after it, or MQTTCLIENT_BAD_PROTOCOL if this build doesn't
 * support the scheme of the server URI. MQTTAsync has the same values.
 */
int MQTTClientOptions_checkCreate(const char* serverURI, const char* clientId, int persistence_type,
		MQTTClientOptions_transport* transport, const char** address)
{
	int rc = MQTTCLIENT_SUCCESS;

	FUNC_ENTRY;
	if (serverURI == NULL || clientId == NULL)
		rc = MQTTCLIENT_NULL_PARAMETER;
	else if (!UTF8_validateString(clientId))
		rc = MQTTCLIENT_BAD_UTF8_STRING;
	else if (strlen(clientId) > MQTT_MAX_FIELD_LENGTH)
		rc = MQTTCLIENT_BAD_STRUCTURE;
	else if (strlen(clientId) == 0 && persistence_type == MQTTCLIENT_PERSISTENCE_DEFAULT)
		rc = MQTTCLIENT_PERSISTENCE_ERROR;
	else if ((*address = MQTTClientOptions_parseURIScheme(serverURI, transport)) == NULL)
		rc = MQTTCLIENT_BAD_PROTOCOL;
	FUNC_EXIT_RC(rc);
	return rc;
}


/**
 * Check the server URIs of the connect options.
 * @param serverURIs the server URIs
 * @param count the number of server URIs
 * @param have_ssl whether the connect options include SSL options
 * @return MQTTCLIENT_SUCCESS, MQTTCLIENT_BAD_PROTOCOL if a scheme isn't supported, or
 * MQTTCLIENT_NULL_PARAMETER if a URI needs SSL options which aren't given. MQTTAsync has
 * the same values.
 */
int MQTTClientOptions_checkServerURIs(char* const* serverURIs, int count, int have_ssl)
{
	int rc = MQTTCLIENT_SUCCESS;
	int i;

	FUNC_ENTRY;
	for (i = 0; i < count; ++i)
	{
		MQTTClientOptions_transport transport;

		if (MQTTClientOptions_parseURIScheme(serverURIs[i], &transport) == NULL)
		{
			rc = MQTTCLIENT_BAD_PROTOCOL;
			break;
		}
		if (transport.ssl && !have_ssl)
		{
			rc = MQTTCLIENT_NULL_PARAMETER;
			break;
		}
	}
	FUNC_EXIT_RC(rc);
	return rc;
}


/**
 * Validate an ALPN protocol name list and copy it into library-owned memory.
 *
 * The list is in the TLS wire format of RFC 7301, section 3.1: a sequence of
 * protocol names, each prefixed by a single length byte.  Empty names are not
 * allowed, a name must not extend past the end of the list and the whole list
 * must fit the 16-bit length of the ProtocolNameList.  The names are opaque
 * bytes, so the list is not treated as a NUL-terminated string.
 * @param protos the protocol name list, or NULL if ALPN is not used
 * @param protos_len the length of the list in bytes, 0 if ALPN is not used
 * @param copy set to a newly allocated copy of the list, or to NULL if ALPN is not used
 * @return MQTTCLIENT_SUCCESS, MQTTCLIENT_BAD_STRUCTURE if the list is not valid
 * or PAHO_MEMORY_ERROR if the copy cannot be allocated
 */
int MQTTClientOptions_copyALPN(const unsigned char* protos, unsigned int protos_len, unsigned char** copy)
{
	unsigned int pos = 0;
	int rc = MQTTCLIENT_SUCCESS;

	FUNC_ENTRY;
	*copy = NULL;
	if (protos == NULL || protos_len == 0)
		goto exit; /* ALPN not used */

	if (protos_len > 0xFFFF)
	{
		rc = MQTTCLIENT_BAD_STRUCTURE;
		goto exit;
	}
	while (pos < protos_len)
	{
		unsigned int name_len = protos[pos];

		if (name_len == 0 || name_len > protos_len - pos - 1)
		{
			rc = MQTTCLIENT_BAD_STRUCTURE;
			goto exit;
		}
		pos += 1 + name_len;
	}

	if ((*copy = malloc(protos_len)) == NULL)
	{
		rc = PAHO_MEMORY_ERROR;
		goto exit;
	}
	memcpy(*copy, protos, protos_len);
exit:
	FUNC_EXIT_RC(rc);
	return rc;
}


/**
 * Free SSL options and all the data they own.
 * @param opts the options to free, may be NULL
 */
void MQTTClientOptions_freeSSL(MQTTClient_SSLOptions* opts)
{
	FUNC_ENTRY;
	if (opts == NULL)
		goto exit;
	if (opts->trustStore)
		free((void*)opts->trustStore);
	if (opts->keyStore)
		free((void*)opts->keyStore);
	if (opts->privateKey)
		free((void*)opts->privateKey);
	if (opts->privateKeyPassword)
		free((void*)opts->privateKeyPassword);
	if (opts->enabledCipherSuites)
		free((void*)opts->enabledCipherSuites);
	if (opts->struct_version >= 2 && opts->CApath)
		free((void*)opts->CApath);
	if (opts->struct_version >= 5 && opts->protos)
		free((void*)opts->protos);
	free(opts);
exit:
	FUNC_EXIT;
}


/**
 * Duplicate an optional string.
 * @param src the string to copy, may be NULL
 * @param dest set to the copy, left unchanged if src is NULL
 * @return MQTTCLIENT_SUCCESS or PAHO_MEMORY_ERROR
 */
static int MQTTClientOptions_strdup(const char* src, const char** dest)
{
	if (src == NULL)
		return MQTTCLIENT_SUCCESS;
	return ((*dest = MQTTStrdup(src)) == NULL) ? PAHO_MEMORY_ERROR : MQTTCLIENT_SUCCESS;
}


/**
 * Make a deep copy of application supplied SSL options, so that the library
 * does not depend on the application's memory after connect returns.
 * Only the fields present in src->struct_version are copied.
 * @param src the options supplied by the application
 * @param dest set to the newly allocated copy, or to NULL on failure
 * @return MQTTCLIENT_SUCCESS, MQTTCLIENT_BAD_STRUCTURE if the ALPN list is not valid
 * or PAHO_MEMORY_ERROR if memory cannot be allocated
 */
int MQTTClientOptions_copySSL(const MQTTClient_SSLOptions* src, MQTTClient_SSLOptions** dest)
{
	MQTTClient_SSLOptions* opts = NULL;
	int rc = MQTTCLIENT_SUCCESS;

	FUNC_ENTRY;
	*dest = NULL;
	if ((opts = malloc(sizeof(MQTTClient_SSLOptions))) == NULL)
	{
		rc = PAHO_MEMORY_ERROR;
		goto exit;
	}
	memset(opts, '\0', sizeof(MQTTClient_SSLOptions));
	memcpy(opts->struct_id, src->struct_id, sizeof(opts->struct_id));
	opts->struct_version = src->struct_version;
	opts->enableServerCertAuth = src->enableServerCertAuth;

	if ((rc = MQTTClientOptions_strdup(src->trustStore, &opts->trustStore)) != MQTTCLIENT_SUCCESS ||
		(rc = MQTTClientOptions_strdup(src->keyStore, &opts->keyStore)) != MQTTCLIENT_SUCCESS ||
		(rc = MQTTClientOptions_strdup(src->privateKey, &opts->privateKey)) != MQTTCLIENT_SUCCESS ||
		(rc = MQTTClientOptions_strdup(src->privateKeyPassword, &opts->privateKeyPassword)) != MQTTCLIENT_SUCCESS ||
		(rc = MQTTClientOptions_strdup(src->enabledCipherSuites, &opts->enabledCipherSuites)) != MQTTCLIENT_SUCCESS)
		goto exit;

	if (opts->struct_version >= 1)
		opts->sslVersion = src->sslVersion;
	if (opts->struct_version >= 2)
	{
		opts->verify = src->verify;
		if ((rc = MQTTClientOptions_strdup(src->CApath, &opts->CApath)) != MQTTCLIENT_SUCCESS)
			goto exit;
	}
	if (opts->struct_version >= 3)
	{
		opts->ssl_error_cb = src->ssl_error_cb;
		opts->ssl_error_context = src->ssl_error_context;
	}
	if (opts->struct_version >= 4)
	{
		opts->ssl_psk_cb = src->ssl_psk_cb;
		opts->ssl_psk_context = src->ssl_psk_context;
		opts->disableDefaultTrustStore = src->disableDefaultTrustStore;
	}
	if (opts->struct_version >= 5)
	{
		unsigned char* protos = NULL;

		if ((rc = MQTTClientOptions_copyALPN(src->protos, src->protos_len, &protos)) != MQTTCLIENT_SUCCESS)
			goto exit;
		opts->protos = protos;
		opts->protos_len = protos ? src->protos_len : 0;
	}
exit:
	if (rc == MQTTCLIENT_SUCCESS)
		*dest = opts;
	else
		MQTTClientOptions_freeSSL(opts);
	FUNC_EXIT_RC(rc);
	return rc;
}


/**
 * Free the HTTP and HTTPS proxy options of a client.
 * The proxy chosen for a connection is reset too, as it may point into the options.
 * @param client the client
 */
void MQTTClientOptions_freeProxies(Clients* client)
{
	FUNC_ENTRY;
	client->net.http_proxy = NULL;
#if defined(OPENSSL)
	client->net.https_proxy = NULL;
#endif
	if (client->httpProxy)
	{
		free(client->httpProxy);
		client->httpProxy = NULL;
	}
	if (client->httpsProxy)
	{
		free(client->httpsProxy);
		client->httpsProxy = NULL;
	}
	FUNC_EXIT;
}


/**
 * Replace the HTTP and HTTPS proxy options of a client with copies of the given ones.
 * @param client the client
 * @param httpProxy the HTTP proxy, may be NULL
 * @param httpsProxy the HTTPS proxy, may be NULL
 * @return MQTTCLIENT_SUCCESS or PAHO_MEMORY_ERROR, in which case the options are unchanged
 */
int MQTTClientOptions_setProxies(Clients* client, const char* httpProxy, const char* httpsProxy)
{
	const char* http = NULL;
	const char* https = NULL;
	int rc = MQTTCLIENT_SUCCESS;

	FUNC_ENTRY;
	if ((rc = MQTTClientOptions_strdup(httpProxy, &http)) != MQTTCLIENT_SUCCESS)
		goto exit;
	if ((rc = MQTTClientOptions_strdup(httpsProxy, &https)) != MQTTCLIENT_SUCCESS)
	{
		free((void*)http);
		goto exit;
	}

	MQTTClientOptions_freeProxies(client);
	client->httpProxy = (char*)http;
	client->httpsProxy = (char*)https;
exit:
	FUNC_EXIT_RC(rc);
	return rc;
}
