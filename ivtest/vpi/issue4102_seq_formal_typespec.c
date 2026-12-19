#include <string.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int check_formal(vpiHandle seq, unsigned idx, const char *want_name,
                        int want_kind, int want_left, int want_right)
{
    vpiHandle iter = vpi_iterate(vpiSeqFormalDecl, seq);
    vpiHandle formal = 0;
    vpiHandle spec;
    unsigned i;
    for (i = 0; i <= idx && iter; i += 1)
        formal = vpi_scan(iter);
    if (iter) vpi_free_object(iter);
    if (!formal) {
        vpi_printf("FAIL missing formal %u %s\n", idx, want_name);
        return 1;
    }
    if (strcmp(vpi_get_str(vpiName, formal), want_name) != 0) {
        vpi_printf("FAIL formal %u name=%s want=%s\n", idx,
                   vpi_get_str(vpiName, formal), want_name);
        return 1;
    }
    spec = vpi_handle(vpiTypespec, formal);
    if (want_kind == 0) {
        if (spec) {
            vpi_printf("FAIL %s untyped has typespec type=%d\n",
                       want_name, vpi_get(vpiType, spec));
            return 1;
        }
        return 0;
    }
    if (!spec) {
        vpi_printf("FAIL %s missing typespec\n", want_name);
        return 1;
    }
    if (vpi_get(vpiType, spec) != want_kind) {
        vpi_printf("FAIL %s typespec type=%d want=%d\n", want_name,
                   vpi_get(vpiType, spec), want_kind);
        return 1;
    }
    if (want_kind == vpiIntTypespec) {
        if (vpi_get(vpiSize, spec) != 32 || vpi_get(vpiSigned, spec) != 1) {
            vpi_printf("FAIL int typespec size=%d signed=%d\n",
                       vpi_get(vpiSize, spec), vpi_get(vpiSigned, spec));
            return 1;
        }
    }
    if (want_kind == vpiLogicTypespec) {
        if (vpi_get(vpiLeftRange, spec) != want_left ||
            vpi_get(vpiRightRange, spec) != want_right ||
            vpi_get(vpiSize, spec) != want_left - want_right + 1 ||
            vpi_get(vpiSigned, spec) != 1) {
            vpi_printf("FAIL %s range=%d:%d size=%d signed=%d\n", want_name,
                       vpi_get(vpiLeftRange, spec),
                       vpi_get(vpiRightRange, spec),
                       vpi_get(vpiSize, spec), vpi_get(vpiSigned, spec));
            return 1;
        }
    }
    return 0;
}

static int check_instance(const char *path, int width)
{
    vpiHandle seq = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
    int fail = 0;
    if (!seq || vpi_get(vpiType, seq) != vpiSequenceDecl) {
        vpi_printf("FAIL sequence declaration lookup %s\n", path);
        return 1;
    }
    fail |= check_formal(seq, 0, "z", vpiLogicTypespec, width - 1, 0);
    fail |= check_formal(seq, 1, "a", vpiLogicTypespec, width - 1, 0);
    fail |= check_formal(seq, 2, "x", 0, 0, 0);
    fail |= check_formal(seq, 3, "i", vpiIntTypespec, 0, 0);
    fail |= check_formal(seq, 4, "s", vpiSequenceTypespec, 0, 0);
    fail |= check_formal(seq, 5, "e", vpiEventTypespec, 0, 0);
    return fail;
}

static PLI_INT32 probe(p_cb_data cb)
{
    int fail = 0;
    (void)cb;
    fail |= check_instance("top.u8.sq", 8);
    fail |= check_instance("top.u16.sq", 16);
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
