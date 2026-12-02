/** @file
 * @brief odhcpd-public-ts: DHCPv6 packet builder and parser (engine side)
 *
 * Pure engine-side helpers: build a DHCPv6 client message into a buffer and
 * read back a server reply. No agent state; the bytes are sent and received
 * with RPC sockets on the Test Agent (tsapi_dhcpv6_send()).
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 *
 * @author Maxim Menshikov <maxim.menshikov@interpretica.io>
 */
#ifndef __TSAPI_DHCPV6_H__
#define __TSAPI_DHCPV6_H__

#include <stdint.h>
#include <stddef.h>
#include "te_errno.h"
#include "tsapi_agent.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @name DHCPv6 message types. */
/**@{*/
#define TSAPI_DHCPV6_SOLICIT      1
#define TSAPI_DHCPV6_ADVERTISE    2
#define TSAPI_DHCPV6_REQUEST      3
#define TSAPI_DHCPV6_INFOREQUEST  11
/**@}*/

/** @name DHCPv6 option codes. */
/**@{*/
#define TSAPI_D6O_CLIENTID   1
#define TSAPI_D6O_IA_NA      3
#define TSAPI_D6O_IAADDR     5
#define TSAPI_D6O_ORO        6
#define TSAPI_D6O_ELAPSED    8
#define TSAPI_D6O_IA_PD      25
#define TSAPI_D6O_IAPREFIX   26
/**@}*/

/** A DHCPv6 message under construction. */
typedef struct tsapi_dhcpv6_msg {
    uint8_t  buf[9000];
    size_t   len;
} tsapi_dhcpv6_msg;

/** Start a message of @p type with a random transaction id. */
extern void tsapi_dhcpv6_begin(tsapi_dhcpv6_msg *m, uint8_t type);

/** Append a raw option (@p code, @p data of @p dlen bytes). */
extern void tsapi_dhcpv6_opt(tsapi_dhcpv6_msg *m, uint16_t code,
                             const void *data, size_t dlen);

/** Append a client id (a DUID-LL with @p mac, 6 bytes). */
extern void tsapi_dhcpv6_clientid(tsapi_dhcpv6_msg *m, const uint8_t mac[6]);

/** Append an elapsed-time option of 0. */
extern void tsapi_dhcpv6_elapsed(tsapi_dhcpv6_msg *m);


/** Append an empty IA_NA with @p iaid. */
extern void tsapi_dhcpv6_ia_na(tsapi_dhcpv6_msg *m, uint32_t iaid);



/** The transaction id of @p m (low 24 bits). */
extern uint32_t tsapi_dhcpv6_xid(const tsapi_dhcpv6_msg *m);

/** A reply read back from the server. */
typedef struct tsapi_dhcpv6_reply {
    bool     got;        /**< a datagram was received */
    uint8_t  type;       /**< message type */
    uint32_t xid;        /**< transaction id */
    size_t   len;        /**< datagram length */
    uint8_t  buf[9000];
} tsapi_dhcpv6_reply;

/** Parse a received datagram of @p len bytes into @p r. */
extern void tsapi_dhcpv6_parse(tsapi_dhcpv6_reply *r, const uint8_t *data,
                               size_t len);

/**
 * Send @p m from a UDP socket bound to @p dev on the agent, to
 * ff02::1:2 port 547, and wait up to @p timeout_ms for one reply.
 *
 * @param[in]  ctx          Agent context.

 * @param[in]  dev          Interface to send from (the client veth).
 * @param[in]  src6         Source address to bind to (NULL for any).
 * @param[in]  m            Message to send.
 * @param[in]  timeout_ms   How long to wait for a reply.
 * @param[out] reply        Reply (reply->got is false on timeout).
 *
 * @return Status code.
 */
extern te_errno tsapi_dhcpv6_send(tsapi_ctx *ctx, const char *dev,
                                  const char *src6,
                                  const tsapi_dhcpv6_msg *m, int timeout_ms,
                                  tsapi_dhcpv6_reply *reply);

#ifdef __cplusplus
}
#endif
#endif /* __TSAPI_DHCPV6_H__ */
