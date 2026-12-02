/** @file
 * @brief odhcpd-public-ts: DHCPv6 packet builder and parser (engine side)
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 *
 * @author Maxim Menshikov <maxim.menshikov@interpretica.io>
 */
#define TE_LGR_USER "tsapi_dhcpv6"

#include "te_config.h"

#include <string.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>

#include "te_defs.h"
#include "logger_api.h"
#include "rcf_rpc.h"
#include "tapi_rpc_socket.h"
#include "tapi_rpc_unistd.h"
#include "te_rpc_sys_socket.h"

#include <unistd.h>

#include "tsapi_dhcpv6.h"

void
tsapi_dhcpv6_begin(tsapi_dhcpv6_msg *m, uint8_t type)
{
    m->len = 0;
    m->buf[m->len++] = type;
    /* a fixed, recognisable transaction id */
    m->buf[m->len++] = 0xAB;
    m->buf[m->len++] = 0xCD;
    m->buf[m->len++] = 0xEF;
}

uint32_t
tsapi_dhcpv6_xid(const tsapi_dhcpv6_msg *m)
{
    return ((uint32_t)m->buf[1] << 16) | ((uint32_t)m->buf[2] << 8) | m->buf[3];
}

void
tsapi_dhcpv6_opt(tsapi_dhcpv6_msg *m, uint16_t code, const void *data,
                 size_t dlen)
{
    if (m->len + 4 + dlen > sizeof(m->buf))
        return;
    m->buf[m->len++] = code >> 8;
    m->buf[m->len++] = code & 0xff;
    m->buf[m->len++] = dlen >> 8;
    m->buf[m->len++] = dlen & 0xff;
    if (dlen > 0)
        memcpy(&m->buf[m->len], data, dlen);
    m->len += dlen;
}

void
tsapi_dhcpv6_clientid(tsapi_dhcpv6_msg *m, const uint8_t mac[6])
{
    uint8_t duid[10] = { 0x00, 0x03, 0x00, 0x01 };

    memcpy(&duid[4], mac, 6);
    tsapi_dhcpv6_opt(m, TSAPI_D6O_CLIENTID, duid, sizeof(duid));
}

void
tsapi_dhcpv6_elapsed(tsapi_dhcpv6_msg *m)
{
    uint8_t zero[2] = { 0, 0 };

    tsapi_dhcpv6_opt(m, TSAPI_D6O_ELAPSED, zero, sizeof(zero));
}


void
tsapi_dhcpv6_ia_na(tsapi_dhcpv6_msg *m, uint32_t iaid)
{
    uint8_t body[12] = { 0 };

    body[0] = iaid >> 24; body[1] = iaid >> 16;
    body[2] = iaid >> 8;  body[3] = iaid;
    tsapi_dhcpv6_opt(m, TSAPI_D6O_IA_NA, body, sizeof(body));
}



void
tsapi_dhcpv6_parse(tsapi_dhcpv6_reply *r, const uint8_t *data, size_t len)
{
    size_t i;

    memset(r, 0, sizeof(*r));
    if (len < 4) {
        r->got = (len > 0);
        return;
    }
    r->got = true;
    r->len = len;
    r->type = data[0];
    r->xid = ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
    if (len <= sizeof(r->buf))
        memcpy(r->buf, data, len);

    for (i = 4; i + 4 <= len; ) {
        uint16_t olen = (data[i + 2] << 8) | data[i + 3];

        if (i + 4 + olen > len)
            break;
        i += 4 + olen;
    }
}

te_errno
tsapi_dhcpv6_send(tsapi_ctx *ctx, const char *dev, const char *src6,
                  const tsapi_dhcpv6_msg *m, int timeout_ms,
                  tsapi_dhcpv6_reply *reply)
{
    rcf_rpc_server      *rpcs = NULL;
    struct sockaddr_in6  src = { .sin6_family = AF_INET6 };
    struct sockaddr_in6  dst = { .sin6_family = AF_INET6 };
    uint8_t              rbuf[9000];
    unsigned int         idx;
    int                  s = -1;
    int                  waited;
    ssize_t              n;
    te_errno             rc = 0;

    memset(reply, 0, sizeof(*reply));

    /* a dedicated RPC server: sharing the context's server with the job
     * factory that runs the daemons corrupts it for direct socket calls */
    rc = rcf_rpc_server_create(ctx->ta.ptr, "pco_dhcpv6", &rpcs);
    if (rc != 0)
        return rc;

    /* On localhost the engine shares the agent's netns, so the interface
     * index can be read without an RPC (rpc_if_nametoindex is avoided: it
     * faults here after the daemons' jobs ran on the same agent). */
    idx = if_nametoindex(dev);
    if (idx == 0) {
        ERROR("No interface %s visible to the engine", dev);
        rc = TE_RC(TE_TAPI, TE_ENODEV);
        goto out;
    }

    src.sin6_port = htons(546);
    src.sin6_scope_id = idx;
    if (src6 != NULL)
        inet_pton(AF_INET6, src6, &src.sin6_addr);
    dst.sin6_port = htons(547);
    dst.sin6_scope_id = idx;
    inet_pton(AF_INET6, "ff02::1:2", &dst.sin6_addr);

    s = rpc_socket(rpcs, RPC_PF_INET6, RPC_SOCK_DGRAM, RPC_IPPROTO_UDP);
    if (s < 0) {
        rc = TE_RC(TE_TAPI, TE_EFAIL);
        goto out;
    }

    RPC_AWAIT_ERROR(rpcs);
    if (rpc_bind(rpcs, s, (const struct sockaddr *)&src) < 0) {
        rc = TE_RC(TE_TAPI, RPC_ERRNO(rpcs));
        goto out;
    }

    RPC_AWAIT_ERROR(rpcs);
    n = rpc_sendto(rpcs, s, m->buf, m->len, 0, (const struct sockaddr *)&dst);
    if (n < 0) {
        rc = TE_RC(TE_TAPI, RPC_ERRNO(rpcs));
        goto out;
    }

    /* poll for a reply without blocking the RPC server */
    for (waited = 0; waited < timeout_ms; waited += 200) {
        RPC_AWAIT_ERROR(rpcs);
        n = rpc_recv(rpcs, s, rbuf, sizeof(rbuf), RPC_MSG_DONTWAIT);
        if (n > 0) {
            tsapi_dhcpv6_parse(reply, rbuf, (size_t)n);
            break;
        }
        usleep(200000);
    }
    /* no reply within the timeout is a clean "no reply", not an error */

out:
    if (s >= 0) {
        RPC_AWAIT_ERROR(rpcs);
        (void)rpc_close(rpcs, s);
    }
    if (rpcs != NULL)
        (void)rcf_rpc_server_destroy(rpcs);
    return rc;
}
