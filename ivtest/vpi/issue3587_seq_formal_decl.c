#include <string.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static PLI_INT32 probe(p_cb_data cb)
{
    static const char *expected[] = { "x", "y" };
    vpiHandle seq = vpi_handle_by_name((PLI_BYTE8 *)"top.sq", 0);
    vpiHandle iter = seq ? vpi_iterate(vpiSeqFormalDecl, seq) : 0;
    vpiHandle formal;
    unsigned count = 0;
    int fail = 0;
    (void)cb;

    if (!seq || vpi_get(vpiType, seq) != vpiSequenceDecl) {
        vpi_printf("FAIL sequence declaration lookup\n");
        return 0;
    }
    while (iter && (formal = vpi_scan(iter))) {
        char full[64];
        const char *name = vpi_get_str(vpiName, formal);
        const char *fullname = vpi_get_str(vpiFullName, formal);
        if (count >= 2) {
            vpi_printf("FAIL extra formal\n");
            fail = 1;
        } else {
            if (!name || strcmp(name, expected[count]) != 0 ||
                vpi_get(vpiType, formal) != vpiSeqFormalDecl ||
                vpi_handle(vpiParent, formal) != seq ||
                vpi_get(vpiDirection, formal) != vpiNoDirection) {
                vpi_printf("FAIL formal %u name=%s type=%d dir=%d\n",
                           count, name ? name : "<null>",
                           vpi_get(vpiType, formal),
                           vpi_get(vpiDirection, formal));
                fail = 1;
            }
            if (fullname) {
                strncpy(full, fullname, sizeof full - 1);
                full[sizeof full - 1] = '\0';
                if (strcmp(full, count == 0 ? "top.sq.x" : "top.sq.y") != 0) {
                    vpi_printf("FAIL formal full name %s\n", full);
                    fail = 1;
                }
            } else {
                vpi_printf("FAIL formal missing full name\n");
                fail = 1;
            }
        }
        count += 1;
    }
    if (count != 2) {
        vpi_printf("FAIL formal count=%u\n", count);
        fail = 1;
    }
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
