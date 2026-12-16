#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;

static void check_int(const char *what, int actual, int expected)
{
    if (actual != expected) {
        vpi_printf("FAIL %s got=%d expected=%d\n", what, actual, expected);
        failures++;
    }
}

static void check_name(vpiHandle handle, const char *expected)
{
    const char *actual = handle ? vpi_get_str(vpiFullName, handle) : NULL;
    if (!actual || strcmp(actual, expected) != 0) {
        vpi_printf("FAIL name got=%s expected=%s\n",
                   actual ? actual : "<null>", expected);
        failures++;
    }
}

static PLI_INT32 cb_end(s_cb_data *cb)
{
    (void)cb;
    vpiHandle word = vpi_handle_by_name((PLI_BYTE8*)"top.va[3]", 0);
    vpiHandle bit  = vpi_handle_by_name((PLI_BYTE8*)"top.va[3][1]", 0);
    vpiHandle byi  = word ? vpi_handle_by_index(word, 1) : 0;

    check_name(word, "top.va[3]");
    check_name(bit, "top.va[3][1]");
    check_name(byi, "top.va[3][1]");

    check_int("bit type", bit ? vpi_get(vpiType, bit) : 0, vpiRegBit);
    check_int("bit index", bit ? vpi_get(vpiIndex, bit) : -1, 1);
    check_int("by_index equals by_name", (byi == bit) ? 1 : 0, 1);

    vpiHandle parent = bit ? vpi_handle(vpiParent, bit) : 0;
    if (parent != word) {
        vpi_printf("FAIL parent mismatch\n");
        failures++;
    }

    if (bit) {
        s_vpi_value vp;
        memset(&vp, 0, sizeof vp);
        vp.format = vpiIntVal;
        vpi_get_value(bit, &vp);
        check_int("bit value", vp.value.integer, 1);
        vp.value.integer = 0;
        vpi_put_value(bit, &vp, 0, vpiNoDelay);
        vpi_get_value(bit, &vp);
        check_int("bit value after write", vp.value.integer, 0);
    }

    if (failures == 0) vpi_printf("PASS\n");
    else vpi_printf("FAIL count=%d\n", failures);
    return 0;
}

static void register_probe(void)
{
    s_cb_data cb;
    memset(&cb, 0, sizeof cb);
    cb.reason = cbEndOfSimulation;
    cb.cb_rtn = cb_end;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};