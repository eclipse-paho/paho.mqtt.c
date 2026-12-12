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
 *******************************************************************************/

#if !defined(HTTP_PROXY_H)
#define HTTP_PROXY_H

/**
 * @file
 * An HTTP proxy for tests, so that they need neither a proxy nor a broker. It listens
 * on a free loopback port, and in a thread of its own accepts connections one after
 * the other. It captures the CONNECT request of each, answers it with the status
 * given to http_proxy_start, and closes the connection, so that the client's connect
 * fails straight away with a status other than 2xx.
 *
 * A connection which starts with an MQTT CONNECT packet, which a client sends when it
 * connects to the same address without the proxy, is counted and closed.
 *
 * On Windows, the test calls WSAStartup before starting a proxy.
 */

/** The most requests captured: later ones are answered, but not kept */
#define HTTP_PROXY_MAX_REQUESTS 8

/** The longest request captured, with its headers: a longer one closes the connection */
#define HTTP_PROXY_REQUEST_SIZE 4096

/** A proxy. */
struct http_proxy;

/**
 * Start a proxy.
 * @param status the HTTP status to answer the CONNECT requests with, such as 403
 * @return the proxy, or NULL if it couldn't be started
 */
struct http_proxy* http_proxy_start(int status);

/**
 * Stop a proxy: close its connection, if it has one, end its thread and free it, with
 * the requests it has captured.
 * @param proxy the proxy, or NULL
 */
void http_proxy_stop(struct http_proxy* proxy);

/** @return the port the proxy listens on */
int http_proxy_port(const struct http_proxy* proxy);

/** @return the number of CONNECT requests captured */
int http_proxy_requests(const struct http_proxy* proxy);

/**
 * @param i the number of the request, from 0
 * @return the request, with its request line and headers up to the empty line which
 * ends them, or NULL if there's no such request
 */
const char* http_proxy_request(const struct http_proxy* proxy, int i);

/** @return the number of connections which started with an MQTT CONNECT packet */
int http_proxy_mqtt_connects(const struct http_proxy* proxy);

#endif
