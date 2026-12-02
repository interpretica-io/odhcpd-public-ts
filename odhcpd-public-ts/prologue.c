/** @file
 * @brief Test suite prologue
 *
 * Resolves the IUT agent, builds the odhcpd DUT for the active mode, and
 * brings up the isolated veth link the tests serve on.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 *
 * @author Maxim Menshikov <maxim.menshikov@interpretica.io>
 */
#define TE_TEST_NAME "prologue"

#include "te_config.h"

#include <stdlib.h>

#include "tapi_test.h"
#include "tsapi_evo.h"
#include "tsapi_agent.h"
#include "tsapi_odhcpd.h"

int
main(int argc, char **argv)
{
    tsapi_odhcpd_variant  variant = TSAPI_ODHCPD_ASAN;
    tsapi_ctx            ctx = TSAPI_CTX_INIT;

    TEST_START;
    tsapi_evo_analysis_hint("Suite prologue: build odhcpd and bring up the "
                            "test link.");

    TEST_STEP("Resolve the IUT agent");
    if (tsapi_ctx_open(&ctx, "pco_prologue") != 0)
        TEST_VERDICT("required role IUT has no running agent");
    TEST_STEP("Build the DUT");
    if (tsapi_odhcpd_build(&ctx, variant) != 0)
        TEST_VERDICT("odhcpd build failed on the IUT agent");

    TEST_STEP("Bring up the isolated veth link");
    CHECK_RC(tsapi_odhcpd_link_up(&ctx));

    TEST_SUCCESS;

cleanup:
    tsapi_ctx_close(&ctx);
    TEST_END;
}
