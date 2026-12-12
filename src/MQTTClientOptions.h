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

#if !defined(MQTTCLIENTOPTIONS_H)
#define MQTTCLIENTOPTIONS_H

#include "MQTTClient.h"
#include "Clients.h"

/** The transport selected by the scheme of a server URI */
typedef struct
{
	int ssl;       /**< ssl://, tls://, mqtts:// or wss:// */
	int websocket; /**< ws:// or wss:// */
	int unixsock;  /**< unix:// */
} MQTTClientOptions_transport;

/**
 * The connect options which MQTTClient and MQTTAsync check and copy in the same way, taken
 * from the fields which exist in the version of the caller's connect options structure.
 * MQTTAsync_willOptions and MQTTAsync_SSLOptions have the same layout as the MQTTClient ones.
 */
typedef struct
{
	const MQTTClient_willOptions* will;      /**< the will options, or NULL */
	const MQTTClient_SSLOptions* ssl;        /**< the SSL options, or NULL */
	const char* username;                    /**< the user name, or NULL */
	const char* password;                    /**< the password, or NULL */
	int binarypwdlen;                        /**< the binary password length, used without password */
	const void* binarypwd;                   /**< the binary password, or NULL */
	const MQTTProperties* connectProperties; /**< the MQTT 5 connect properties, or NULL */
	const MQTTProperties* willProperties;    /**< the MQTT 5 will properties, or NULL */
} MQTTClientOptions_connect;

const char* MQTTClientOptions_parseURIScheme(const char* uri, MQTTClientOptions_transport* transport);
int MQTTClientOptions_checkServerURIs(char* const* serverURIs, int count, int have_ssl);
int MQTTClientOptions_copyALPN(const unsigned char* protos, unsigned int protos_len, unsigned char** copy);
int MQTTClientOptions_copySSL(const MQTTClient_SSLOptions* src, MQTTClient_SSLOptions** dest);
void MQTTClientOptions_freeSSL(MQTTClient_SSLOptions* opts);
void MQTTClientOptions_freeProxies(Clients* client);
int MQTTClientOptions_setProxies(Clients* client, const char* httpProxy, const char* httpsProxy);
int MQTTClientOptions_checkConnect(const MQTTClientOptions_connect* options);
int MQTTClientOptions_setConnect(Clients* client, const MQTTClientOptions_connect* options);

#endif
