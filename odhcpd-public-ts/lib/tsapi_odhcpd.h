/** @file
 * @brief odhcpd-public-ts: bring the odhcpd DUT up on a Test Agent
 *
 * Builds the DUT (upstream odhcpd master, optionally sanitized or patched),
 * sets up an isolated veth link through the Configurator, and starts odhcpd
 * together with the ubusd and fake-netifd it needs - all as tapi_job
 * processes on the agent, never through a shell. odhcpd's stderr is captured
 * so a sanitizer report can be read back.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 *
 * @author Maxim Menshikov <maxim.menshikov@interpretica.io>
 */
#ifndef __TSAPI_ODHCPD_H__
#define __TSAPI_ODHCPD_H__

#include "te_errno.h"
#include "te_string.h"
#include "tapi_devtool_run.h"
#include "tsapi_agent.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Client side of the test link (the attacker sends from here). */
#define TSAPI_ODHCPD_CLIENT_IF "odh-c"
/** Server side of the test link (odhcpd serves here). */
#define TSAPI_ODHCPD_SERVER_IF "odh-s"

/** Which build of odhcpd the DUT is. */
typedef enum tsapi_odhcpd_variant {
    TSAPI_ODHCPD_PLAIN = 0, /**< master */
    TSAPI_ODHCPD_ASAN,      /**< master, AddressSanitizer+UBSan */
} tsapi_odhcpd_variant;

/** A running odhcpd DUT and its helpers. */
typedef struct tsapi_odhcpd {
    tsapi_ctx        *ctx;
    tapi_devtool_run  ubusd;
    tapi_devtool_run  netifd;
    tapi_devtool_run  odhcpd;
    te_string         workdir;   /**< config dir and run files on the agent */
    te_string         deps_lib;  /**< dependency library path */
    bool              started;
} tsapi_odhcpd;

/** Static initializer. */
#define TSAPI_ODHCPD_INIT { .workdir = TE_STRING_INIT, .deps_lib = TE_STRING_INIT }

/**
 * Build the DUT and its dependency chain on the agent (idempotent).
 *
 * @param ctx           Agent context.
 * @param variant       Which build to produce and use.
 *
 * @return Status code.
 */
extern te_errno tsapi_odhcpd_build(tsapi_ctx *ctx, tsapi_odhcpd_variant variant);

/**
 * Create the isolated veth link and address it, through the Configurator
 * (rolled back automatically at the end of the test).
 *
 * @param ctx           Agent context.
 *
 * @return Status code.
 */
extern te_errno tsapi_odhcpd_link_up(tsapi_ctx *ctx);

/**
 * Start odhcpd (of @p variant), ubusd and fake-netifd on the link.
 *
 * @param[in]  ctx      Agent context.
 * @param[in]  variant  Build to run.
 * @param[out] dut      Handle, #TSAPI_ODHCPD_INIT initialized.
 *
 * @return Status code.
 */
extern te_errno tsapi_odhcpd_start(tsapi_ctx *ctx, tsapi_odhcpd_variant variant,
                                   tsapi_odhcpd *dut);

/**
 * Is odhcpd still running?
 *
 * @param dut           Handle.
 *
 * @return @c true if the odhcpd process is alive.
 */
extern bool tsapi_odhcpd_alive(tsapi_odhcpd *dut);

/**
 * Read odhcpd's captured stderr (for sanitizer reports).
 *
 * @param[in]  dut      Handle.
 * @param[out] err      String to append the stderr to.
 */
extern void tsapi_odhcpd_stderr(tsapi_odhcpd *dut, te_string *err);


/**
 * Stop the daemons and release the handle.
 *
 * @param dut           Handle.
 */
extern void tsapi_odhcpd_stop(tsapi_odhcpd *dut);

#ifdef __cplusplus
}
#endif
#endif /* __TSAPI_ODHCPD_H__ */
