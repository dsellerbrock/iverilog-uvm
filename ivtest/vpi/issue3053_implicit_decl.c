#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

/* IEEE 1800-2017 27.6 / 2023 27.6: an unnamed generate block receives the
   implicit name genblk<N>; a selected member of an unnamed generate loop adds
   its index suffix. */
static int is_implicit_genblk(const char *name)
{
    const char *p;

    if (!name || strncmp(name, "genblk", 6) != 0)
        return 0;
    p = name + 6;
    if (*p < '0' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9') p++;
    if (*p == '[') {
        p++;
        if (*p < '0' || *p > '9')
            return 0;
        while (*p >= '0' && *p <= '9') p++;
        if (*p != ']')
            return 0;
        p++;
    }
    return *p == 0;
}

static PLI_INT32 probe_implicit_decl(PLI_BYTE8 *data)
{
    vpiHandle call, top, iter, scope;
    int labeled = 0, unnamed = 0;
    (void)data;

    call = vpi_handle(vpiSysTfCall, 0);
    top = call ? vpi_handle(vpiScope, call) : 0;
    iter = top ? vpi_iterate(vpiGenScope, top) : 0;
    while (iter && (scope = vpi_scan(iter))) {
        const char *name = vpi_get_str(vpiName, scope);
        int expected = is_implicit_genblk(name);
        int got = vpi_get(vpiImplicitDecl, scope);

        if (got != expected) {
            vpi_printf("FAIL %s vpiImplicitDecl=%d expected %d\n",
                       name ? name : "?", got, expected);
            vpi_control(vpiFinish, 1);
            return 0;
        }
        if (expected)
            unnamed++;
        else
            labeled++;
    }

    if (labeled == 0 || unnamed == 0) {
        vpi_printf("FAIL labeled=%d unnamed=%d\n", labeled, unnamed);
        vpi_control(vpiFinish, 1);
        return 0;
    }

    vpi_printf("PASSED\n");
    vpi_printf("labeled=%d unnamed=%d\n", labeled, unnamed);
    return 0;
}

static void register_probe(void)
{
    s_vpi_systf_data data;
    memset(&data, 0, sizeof(data));
    data.type = vpiSysTask;
    data.tfname = "$probe_implicit_decl";
    data.calltf = probe_implicit_decl;
    vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
