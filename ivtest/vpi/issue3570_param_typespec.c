#include <stdio.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int check_param(const char *path, int want_code, int want_size,
                       int want_signed)
{
    vpiHandle p = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
    vpiHandle spec;
    int fail = 0;
    if (!p || vpi_get(vpiType, p) != vpiParameter) {
        vpi_printf("FAIL %s parameter lookup\n", path);
        return 1;
    }
    spec = vpi_handle(vpiTypespec, p);
    if (!spec) {
        vpi_printf("FAIL %s null typespec\n", path);
        return 1;
    }
    if (vpi_get(vpiType, spec) != want_code ||
        (want_size && (vpi_get(vpiSize, spec) != want_size ||
                       vpi_get(vpiSigned, spec) != want_signed))) {
        vpi_printf("FAIL %s typespec type=%d size=%d signed=%d\n",
                   path, vpi_get(vpiType, spec),
                   vpi_get(vpiSize, spec), vpi_get(vpiSigned, spec));
        fail = 1;
    }
    return fail;
}

static PLI_INT32 probe(p_cb_data cb)
{
    int fail = 0;
    (void)cb;
    fail |= check_param("top.A", vpiIntegerTypespec, 32, 1);
    fail |= check_param("top.B", vpiByteTypespec, 8, 1);
    fail |= check_param("top.L", vpiLogicTypespec, 4, 0);
    fail |= check_param("top.R", vpiRealTypespec, 0, 0);
    fail |= check_param("top.S", vpiStringTypespec, 0, 0);
    if (!fail)
        vpi_printf("PASSED\n");
    return 0;
}

static void startup(void)
{
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = probe;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
