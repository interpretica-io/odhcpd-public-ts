/* SPDX-License-Identifier: Apache-2.0
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 *
 * Minimal fake-netifd ubus provider for the odhcpd dynamic suite. odhcpd does
 * not read the servable IPv6 prefix from netlink; it looks up the ubus object
 * "network.interface" and invokes its "dump" method, expecting the per-interface
 * state netifd would publish. Standalone there is no netifd, so odhcpd binds no
 * DHCPv6 socket. This daemon publishes just enough of that state (one interface,
 * its l3_device, up, an empty data table and a non-empty ipv6-prefix array) for
 * odhcpd to serve DHCPv6/RA on the test link.
 *
 * usage: fake-netifd <ifname> [<ubus-socket>]   (socket defaults to UBUS_SOCKET)
 */
#include <stdio.h>
#include <string.h>

#include <libubox/uloop.h>
#include <libubox/blobmsg.h>
#include <libubus.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

static struct ubus_context *ctx;
static struct blob_buf b;
static const char *g_ifname = "veth-s";
static const char *g_ifc = "lan";

static int
netifd_dump(struct ubus_context *uctx, struct ubus_object *obj,
            struct ubus_request_data *req, const char *method,
            struct blob_attr *msg)
{
    void *iarr, *itbl, *data, *parr, *ptbl;

    blob_buf_init(&b, 0);
    iarr = blobmsg_open_array(&b, "interface");
    itbl = blobmsg_open_table(&b, NULL);
    blobmsg_add_string(&b, "interface", g_ifc);
    blobmsg_add_string(&b, "l3_device", g_ifname);
    blobmsg_add_u8(&b, "up", 1);
    data = blobmsg_open_table(&b, "data");          /* odhcpd requires a data table */
    blobmsg_close_table(&b, data);
    parr = blobmsg_open_array(&b, "ipv6-prefix");    /* a non-empty prefix to serve */
    ptbl = blobmsg_open_table(&b, NULL);
    blobmsg_add_string(&b, "address", "2001:db8:1::");
    blobmsg_add_u32(&b, "mask", 64);
    blobmsg_close_table(&b, ptbl);
    blobmsg_close_array(&b, parr);
    blobmsg_close_table(&b, itbl);
    blobmsg_close_array(&b, iarr);

    ubus_send_reply(uctx, req, b.head);
    return 0;
}

static const struct ubus_method netifd_methods[] = {
    UBUS_METHOD_NOARG("dump", netifd_dump),
};

static struct ubus_object_type netifd_type =
    UBUS_OBJECT_TYPE("network.interface", netifd_methods);

static struct ubus_object netifd_obj = {
    .name = "network.interface",
    .type = &netifd_type,
    .methods = netifd_methods,
    .n_methods = ARRAY_SIZE(netifd_methods),
};

int
main(int argc, char **argv)
{
    const char *sock = NULL;
    int rc;

    if (argc > 1)
        g_ifname = argv[1];
    if (argc > 2)
        sock = argv[2];

    uloop_init();
    ctx = ubus_connect(sock);
    if (ctx == NULL)
    {
        fprintf(stderr, "fake-netifd: ubus_connect(%s) failed\n",
                sock ? sock : "default");
        return 1;
    }
    ubus_add_uloop(ctx);

    rc = ubus_add_object(ctx, &netifd_obj);
    if (rc != 0)
    {
        fprintf(stderr, "fake-netifd: ubus_add_object failed: %s\n",
                ubus_strerror(rc));
        return 1;
    }
    fprintf(stderr, "fake-netifd: serving network.interface (%s -> %s)\n",
            g_ifc, g_ifname);

    uloop_run();

    ubus_free(ctx);
    uloop_done();
    return 0;
}
