#include <stdio.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int nfail, nsucc, registered;

static PLI_INT32 assertion_cb(PLI_INT32 reason, p_vpi_time t,
                              vpiHandle assertion, p_vpi_attempt_info info,
                              PLI_BYTE8 *user_data)
{
    (void)t; (void)assertion; (void)info; (void)user_data;
    if (reason == cbAssertionFailure) nfail += 1;
    if (reason == cbAssertionSuccess) nsucc += 1;
    return 0;
}

static PLI_INT32 ctl(PLI_BYTE8 *user_data)
{
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle args = vpi_iterate(vpiArgument, call);
    vpiHandle arg = vpi_scan(args);
    s_vpi_value v;
    vpiHandle assertions, assertion;
    int op, rc = 1, count = 0;
    (void)user_data;
    if (!arg) return 0;
    v.format = vpiIntVal;
    vpi_get_value(arg, &v);
    op = v.value.integer;
    assertions = vpi_iterate(vpiAssertion, 0);
    while (assertions && (assertion = vpi_scan(assertions))) {
        count += 1;
        if (!registered) {
            vpi_register_assertion_cb(assertion, cbAssertionFailure,
                                      assertion_cb, 0);
            vpi_register_assertion_cb(assertion, cbAssertionSuccess,
                                      assertion_cb, 0);
        }
        if (!vpi_control(op, assertion))
            rc = 0;
    }
    registered = 1;
    vpi_printf("CTL op=%d assertions=%d rc=%d\n", op, count, rc);
    if (rc != 1) nfail += 100;
    return 0;
}

static PLI_INT32 rep(PLI_BYTE8 *user_data)
{
    (void)user_data;
    vpi_printf("COUNTS fail=%d succ=%d\n", nfail, nsucc);
    if (nfail == 2 && nsucc == 2)
        vpi_printf("PASSED\n");
    return 0;
}

static void startup(void)
{
    s_vpi_systf_data tf = {0};
    tf.type = vpiSysTask;
    tf.tfname = (PLI_BYTE8 *)"$ctl";
    tf.calltf = ctl;
    vpi_register_systf(&tf);
    tf.tfname = (PLI_BYTE8 *)"$rep";
    tf.calltf = rep;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
