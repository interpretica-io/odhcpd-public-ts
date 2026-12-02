/** @file
 * @brief odhcpd-public-ts: bring the odhcpd DUT up on a Test Agent
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 *
 * @author Maxim Menshikov <maxim.menshikov@interpretica.io>
 */
#define TE_LGR_USER "tsapi_odhcpd"

#include "te_config.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "te_defs.h"
#include "te_string.h"
#include "logger_api.h"
#include "tapi_job.h"
#include "tapi_cfg_base.h"
#include "tapi_cfg_sys.h"
#include "tapi_devtool_run.h"
#include "te_sleep.h"

#include "tsapi_odhcpd.h"

#define BUILD_TIMEOUT_MS 900000
#define BIND_WAIT_MS     3000

/** Prefix of the DUT prefix directory of a variant. */
static const char *
variant_dir(tsapi_odhcpd_variant v)
{
    return v == TSAPI_ODHCPD_ASAN ? "master-asan" : "master";
}

te_errno
tsapi_odhcpd_build(tsapi_ctx *ctx, tsapi_odhcpd_variant variant)
{
    te_string     script = TE_STRING_INIT;
    te_string     odh = TE_STRING_INIT;
    tsapi_run_res res = TSAPI_RUN_RES_INIT;
    const char   *argv[4];
    te_errno      rc;

    tsapi_path(&odh, "%s/build-dut/dut-prefix/%s/sbin/odhcpd", ctx->top.ptr,
               variant_dir(variant));
    if (tsapi_exists(ctx, odh.ptr))
        goto out;

    tsapi_path(&script, "%s/scripts/build-dut.sh", ctx->top.ptr);
    argv[0] = "bash";
    argv[1] = script.ptr;
    argv[2] = variant == TSAPI_ODHCPD_ASAN ? "master-asan" : "master";
    argv[3] = NULL;
    rc = tsapi_run(ctx, "build-dut", argv, NULL, NULL, BUILD_TIMEOUT_MS, &res);
    if (rc == 0 && !(res.exited && res.status == 0)) {
        ERROR("build-dut.sh failed:\n%s", te_string_value(&res.err));
        rc = TE_RC(TE_TAPI, TE_ESHCMD);
    }
    tsapi_run_res_free(&res);
    if (rc != 0) {
        te_string_free(&script);
        te_string_free(&odh);
        return rc;
    }
out:
    te_string_free(&script);
    te_string_free(&odh);
    return 0;
}

/** Disable DAD on an interface so the link-locals come up at once. */
static te_errno
no_dad(tsapi_ctx *ctx, const char *dev)
{
    return tapi_cfg_sys_set_int(ctx->ta.ptr, 0, NULL,
                                "net/ipv6/conf/%s/accept_dad", dev);
}

te_errno
tsapi_odhcpd_link_up(tsapi_ctx *ctx)
{
    const char      *c = TSAPI_ODHCPD_CLIENT_IF;
    const char      *s = TSAPI_ODHCPD_SERVER_IF;
    struct sockaddr_in6 a6 = { .sin6_family = AF_INET6 };
    cfg_handle       h;
    te_errno         rc;

    rc = tapi_cfg_base_if_add_veth(ctx->ta.ptr, c, s);
    if (rc != 0 && TE_RC_GET_ERROR(rc) != TE_EEXIST)
        return rc;
    (void)tapi_cfg_base_if_add_rsrc(ctx->ta.ptr, c);
    (void)tapi_cfg_base_if_add_rsrc(ctx->ta.ptr, s);
    (void)no_dad(ctx, c);
    (void)no_dad(ctx, s);
    if ((rc = tapi_cfg_base_if_up(ctx->ta.ptr, c)) != 0 ||
        (rc = tapi_cfg_base_if_up(ctx->ta.ptr, s)) != 0)
        return rc;

    /* a routable /64 on the server side, so odhcpd has a prefix to serve */
    inet_pton(AF_INET6, "2001:db8:1::1", &a6.sin6_addr);
    rc = tapi_cfg_base_if_add_net_addr(ctx->ta.ptr, s,
                                       (const struct sockaddr *)&a6, 64,
                                       false, &h);
    if (TE_RC_GET_ERROR(rc) == TE_EEXIST)
        rc = 0;
    return rc;
}

te_errno
tsapi_odhcpd_start(tsapi_ctx *ctx, tsapi_odhcpd_variant variant,
                   tsapi_odhcpd *dut)
{
    te_string  odhcpd = TE_STRING_INIT;
    te_string  fake = TE_STRING_INIT;
    te_string  ubusd = TE_STRING_INIT;
    te_string  ld = TE_STRING_INIT;
    te_string  conf = TE_STRING_INIT;
    te_string  cfg = TE_STRING_INIT;
    const char *ld_env[2];
    const char *odh_env[3];
    te_errno   rc;

    dut->ctx = ctx;
    dut->ubusd = (tapi_devtool_run)TAPI_DEVTOOL_RUN_INIT;
    dut->netifd = (tapi_devtool_run)TAPI_DEVTOOL_RUN_INIT;
    dut->odhcpd = (tapi_devtool_run)TAPI_DEVTOOL_RUN_INIT;

    tsapi_path(&dut->deps_lib, "%s/build-dut/deps/lib", ctx->top.ptr);
    if ((rc = tsapi_wd_create(ctx, &dut->workdir)) != 0)
        goto out;

    /* uci config dir with one served DHCPv6 interface */
    tsapi_path(&conf, "%s/conf", dut->workdir.ptr);
    if ((rc = tsapi_mkdir(ctx, conf.ptr, 0755)) != 0)
        goto out;
    te_string_append(&cfg,
        "config odhcpd 'odhcpd'\n"
        "\toption maindhcp '0'\n"
        "\toption leasefile '%s/leases'\n"
        "\toption leasetrigger '/bin/true'\n"
        "config dhcp 'lan'\n"
        "\toption interface 'lan'\n"
        "\toption dhcpv6 'server'\n"
        "\toption ra 'server'\n"
        "\toption ignore '0'\n",
        dut->workdir.ptr);
    if ((rc = tsapi_write(ctx, tsapi_path(&odhcpd, "%s/dhcp", conf.ptr),
                          cfg.ptr)) != 0)
        goto out;

    te_string_append(&ld, "LD_LIBRARY_PATH=%s", dut->deps_lib.ptr);
    ld_env[0] = ld.ptr;
    ld_env[1] = NULL;

    /* ubusd on the default socket (install bindir is deps/sbin) */
    tsapi_path(&ubusd, "%s/build-dut/deps/sbin/ubusd", ctx->top.ptr);
    {
        const char *argv[] = { ubusd.ptr, NULL };

        if ((rc = tsapi_start_env(ctx, "ubusd", argv, ld_env,
                                  &dut->ubusd)) != 0)
            goto out;
    }
    te_motivated_sleep(1, "let ubusd create its socket");

    /* fake-netifd publishes network.interface (lan -> server veth) */
    tsapi_path(&fake, "%s/build-dut/fake-netifd", ctx->top.ptr);
    {
        const char *argv[] = { fake.ptr, TSAPI_ODHCPD_SERVER_IF, NULL };

        if ((rc = tsapi_start_env(ctx, "fake-netifd", argv, ld_env,
                                  &dut->netifd)) != 0)
            goto out;
    }
    te_motivated_sleep(1, "let fake-netifd register on ubus");

    /* odhcpd, stderr captured, sanitizer set not to abort so we can read it */
    tsapi_path(&odhcpd, "%s/build-dut/dut-prefix/%s/sbin/odhcpd",
               ctx->top.ptr, variant_dir(variant));
    odh_env[0] = ld.ptr;
    odh_env[1] = "ASAN_OPTIONS=abort_on_error=0:detect_leaks=0:"
                 "halt_on_error=0";
    odh_env[2] = NULL;
    {
        const char *argv[] = { odhcpd.ptr, "-c", conf.ptr, "-l", "7", NULL };

        if ((rc = tsapi_start_env(ctx, "odhcpd", argv, odh_env,
                                  &dut->odhcpd)) != 0)
            goto out;
    }
    /* wait for the DHCPv6 socket to be bound */
    te_motivated_sleep(3, "let odhcpd read ubus and bind DHCPv6");
    dut->started = true;

out:
    te_string_free(&odhcpd);
    te_string_free(&fake);
    te_string_free(&ubusd);
    te_string_free(&ld);
    te_string_free(&conf);
    te_string_free(&cfg);
    return rc;
}

bool
tsapi_odhcpd_alive(tsapi_odhcpd *dut)
{
    te_errno rc = tapi_devtool_run_wait(&dut->odhcpd, 0);

    /* still running: wait returns EINPROGRESS */
    return TE_RC_GET_ERROR(rc) == TE_EINPROGRESS;
}

void
tsapi_odhcpd_stderr(tsapi_odhcpd *dut, te_string *err)
{
    te_string_append(err, "%s", te_string_value(&dut->odhcpd.err));
}


void
tsapi_odhcpd_stop(tsapi_odhcpd *dut)
{
    if (dut->odhcpd.job != NULL)
        (void)tapi_job_killpg(dut->odhcpd.job, SIGKILL);
    if (dut->netifd.job != NULL)
        (void)tapi_job_killpg(dut->netifd.job, SIGKILL);
    if (dut->ubusd.job != NULL)
        (void)tapi_job_killpg(dut->ubusd.job, SIGKILL);
    (void)tapi_devtool_run_fini(&dut->odhcpd);
    (void)tapi_devtool_run_fini(&dut->netifd);
    (void)tapi_devtool_run_fini(&dut->ubusd);
    if (dut->workdir.len > 0)
        tsapi_tree_remove(dut->ctx, dut->workdir.ptr);
    te_string_free(&dut->workdir);
    te_string_free(&dut->deps_lib);
}
