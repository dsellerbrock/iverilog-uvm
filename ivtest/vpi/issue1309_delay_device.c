#include <string.h>
#include <vpi_user.h>

static unsigned failures;

static int fail(const char *object, const char *reason)
{
    vpi_printf("FAIL %s: %s\n", object, reason);
    ++failures;
    return 0;
}

static int same_handle(vpiHandle a, vpiHandle b)
{
    return a && b && vpi_compare_objects(a, b);
}

static int expect_value(vpiHandle obj, const char *name, const char *expected)
{
    s_vpi_value value = {0};
    value.format = vpiBinStrVal;
    vpi_get_value(obj, &value);
    if (value.value.str && strcmp(value.value.str, expected) == 0)
        return 1;
    vpi_printf("expected %s, got %s\n", expected,
               value.value.str ? value.value.str : "<no value>");
    return fail(name, "wrong four-state value");
}

static PLI_INT32 probe(PLI_BYTE8 *ud)
{
    vpiHandle top = vpi_handle_by_name((PLI_BYTE8 *)"top", 0);
    vpiHandle it = top ? vpi_iterate(vpiDelayDevice, top) : 0;
    vpiHandle dev = 0, item, in, out;
    unsigned count = 0;
    s_vpi_time now = {0};
    (void)ud;

    while (it && (item = vpi_scan(it))) {
        if (!dev) dev = item;
        ++count;
    }
    if (count != 1)
        return fail("delay device", "expected one delay device in top");
    if (vpi_get(vpiType, dev) != vpiDelayDevice ||
        !same_handle(top, vpi_handle(vpiModule, dev)))
        return fail("delay device", "wrong type or owning module");

    in = vpi_handle(vpiInTerm, dev);
    out = vpi_handle(vpiOutTerm, dev);
    if (!in || !out || same_handle(in, out) ||
        vpi_get(vpiType, in) != vpiDelayTerm ||
        vpi_get(vpiType, out) != vpiDelayTerm ||
        !same_handle(dev, vpi_handle(vpiDelayDevice, in)) ||
        !same_handle(dev, vpi_handle(vpiDelayDevice, out)))
        return fail("delay terminals", "wrong terminal types or relations");

    now.type = vpiSimTime;
    vpi_get_time(0, &now);
    if (now.low == 0) {
        if (!expect_value(in, "input at t=0", "x") ||
            !expect_value(out, "output at t=0", "x"))
            return 0;
    } else if (now.low == 3) {
        if (!expect_value(in, "input at t=3", "1") ||
            !expect_value(out, "output at t=3", "x"))
            return 0;
    } else if (now.low == 7) {
        if (!expect_value(in, "input at t=7", "1") ||
            !expect_value(out, "output at t=7", "1"))
            return 0;
        if (failures) {
            vpip_set_return_value(1);
            vpi_control(vpiFinish, 0);
        } else {
            vpi_printf("issue1309 PASSED\n");
        }
    } else {
        return fail("delay terminals", "unexpected simulation time");
    }
    return 0;
}

static void register_probe(void)
{
    s_vpi_systf_data tf = {0};
    tf.type = vpiSysTask;
    tf.tfname = "$dprobe";
    tf.calltf = probe;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};
