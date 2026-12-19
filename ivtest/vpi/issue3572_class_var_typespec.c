#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static PLI_INT32 probe(p_cb_data cb)
{
    vpiHandle var = vpi_handle_by_name((PLI_BYTE8 *)"top.obj", 0);
    vpiHandle type = var ? vpi_handle(vpiTypespec, var) : 0;
    const char *name = type ? vpi_get_str(vpiName, type) : 0;
    vpiHandle defn = type ? vpi_handle(vpiClassDefn, type) : 0;
    (void)cb;

    if (!var || vpi_get(vpiType, var) != vpiClassVar) {
        vpi_printf("FAIL class variable handle\n");
        return 0;
    }
    if (!type || vpi_get(vpiType, type) != vpiClassTypespec ||
        !name || strcmp(name, "C") != 0) {
        vpi_printf("FAIL class variable typespec: type=%d name=%s\n",
                   type ? vpi_get(vpiType, type) : -1,
                   name ? name : "<null>");
        return 0;
    }
    if (!defn || vpi_get(vpiType, defn) != vpiClassDefn) {
        vpi_printf("FAIL class definition from typespec\n");
        return 0;
    }
    vpi_printf("PASSED\n");
    return 0;
}

static void startup(void)
{
    s_cb_data cb;
    memset(&cb, 0, sizeof cb);
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = probe;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
