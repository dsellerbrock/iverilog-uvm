#include <stdio.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int check_elem(const char *path, int want_type, int want_left,
                      int want_right, int want_signed)
{
    vpiHandle var = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
    vpiHandle spec = var ? vpi_handle(vpiTypespec, var) : 0;
    vpiHandle elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
    if (!var || !spec || !elem) {
        vpi_printf("FAIL %s missing typespec or element\n", path);
        return 1;
    }
    if (vpi_get(vpiType, elem) != want_type ||
        vpi_get(vpiLeftRange, elem) != want_left ||
        vpi_get(vpiRightRange, elem) != want_right ||
        vpi_get(vpiSize, elem) != (want_left - want_right + 1) ||
        vpi_get(vpiSigned, elem) != want_signed) {
        vpi_printf("FAIL %s elem type=%d range=%d:%d size=%d signed=%d\n",
                   path, vpi_get(vpiType, elem),
                   vpi_get(vpiLeftRange, elem),
                   vpi_get(vpiRightRange, elem),
                   vpi_get(vpiSize, elem),
                   vpi_get(vpiSigned, elem));
        return 1;
    }
    return 0;
}

static PLI_INT32 probe(p_cb_data cb)
{
    int fail = 0;
    (void)cb;
    fail |= check_elem("top.pv", vpiLogicTypespec, 7, 0, 0);
    fail |= check_elem("top.spv", vpiLogicTypespec, 3, 0, 1);
    fail |= check_elem("top.bpv", vpiBitTypespec, 1, 0, 0);
    fail |= check_elem("top.mt", vpiLogicTypespec, 7, 0, 0);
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
