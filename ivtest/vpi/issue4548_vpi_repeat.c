#include <string.h>
#include <vpi_user.h>

static unsigned compile_count, call_count;
static int failed;

static PLI_INT32 fail(const char *message)
{
    vpi_printf("FAIL issue4548 %s\n", message);
    failed = 1;
    return 0;
}

static int read_assignments(vpiHandle task, vpiHandle *assigns, unsigned count)
{
    unsigned i;
    vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
    vpiHandle iter = root ? vpi_iterate(vpiStmt, root) : 0;
    if (!iter) return 0;
    for (i = 0; i < count; i++) {
        assigns[i] = vpi_scan(iter);
        if (!assigns[i] || vpi_get(vpiType, assigns[i]) != vpiAssignment)
            return 0;
    }
    vpi_free_object(iter);
    return 1;
}

static vpiHandle repeat_control(vpiHandle assign)
{
    vpiHandle repeat = vpi_handle(vpiRepeatControl, assign);
    vpiHandle event = repeat ? vpi_handle(vpiEventControl, repeat) : 0;
    if (!repeat || vpi_get(vpiType, repeat) != vpiRepeatControl
        || !event || vpi_get(vpiType, event) != vpiEventControl
        || vpi_handle(vpiStmt, event) || vpi_iterate(vpiStmt, event)
        || vpi_iterate(vpiStmt, repeat))
        return 0;
    return repeat;
}

static int integer_value(vpiHandle handle, int expected)
{
    s_vpi_value value;
    if (!handle) return 0;
    value.format = vpiIntVal;
    vpi_get_value(handle, &value);
    return value.format == vpiIntVal && value.value.integer == expected;
}

static PLI_INT32 probe(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle cases = vpi_handle_by_name("top.cases", 0);
    vpiHandle assigns[7], repeat, count;
    unsigned i;
    (void)user;
    if (!read_assignments(cases, assigns, 7))
        return fail("expected seven source repeat assignments");
    for (i = 0; i < 7; i++) {
        repeat = repeat_control(assigns[i]);
        if (!repeat) return fail("missing repeat control or event");
        count = vpi_handle(vpiExpr, repeat);
        if (i == 5) {
            if (count)
                return fail("system-function select count should be omitted");
            continue;
        }
        if (!count) return fail("missing VPI count handle");
        if (i == 0 || i == 1) {
            if (vpi_get(vpiType, count) != vpiReg
                || !integer_value(count, 2))
                return fail("variable array-word count handle");
        } else if (i == 2 || i == 3) {
            if (vpi_get(vpiType, count) != vpiIndexedPartSelect
                || !integer_value(count, 2))
                return fail("indexed part-select count handle");
        } else if (i == 4) {
            if (vpi_get(vpiType, count) != vpiOperation
                || vpi_get(vpiOpType, count) != vpiCastOp
                || !integer_value(count, 2))
                return fail("explicit cast count handle");
        } else {
            if (!integer_value(count, 1))
                return fail("count-one repeat handle");
        }
    }
    if (compile_count != 1 || call_count != 0)
        return fail("count system function compiled or called twice");
    return 0;
}

static PLI_INT32 compile_index(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    ++compile_count;
    return 0;
}

static PLI_INT32 call_index(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    s_vpi_value value;
    (void)user;
    ++call_count;
    value.format = vpiIntVal;
    value.value.integer = 1;
    vpi_put_value(vpi_handle(vpiSysTfCall, 0), &value, 0, vpiNoDelay);
    return 0;
}

static PLI_INT32 finish(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (!failed) vpi_printf("issue4548 PASSED\n");
    return 0;
}

static void register_probe(void)
{
    static int registered;
    s_vpi_systf_data tf = {0};
    if (registered) return;
    registered = 1;
    tf.type = vpiSysTask;
    tf.tfname = "$issue4548_probe";
    tf.calltf = probe;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4548_finish";
    tf.calltf = finish;
    vpi_register_systf(&tf);
    tf.type = vpiSysFunc;
    tf.sysfunctype = vpiIntFunc;
    tf.tfname = "$issue4548_index";
    tf.compiletf = compile_index;
    tf.calltf = call_index;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};
