#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int compiletf_count;
static int calltf_count;
static int failures;
static int marker;
static vpiHandle run_assignments[8];

static void fail(const char *message)
{
    vpi_printf("FAIL issue4295 %s\n", message);
    failures++;
}

static int int_arg(vpiHandle call, int *count)
{
    vpiHandle it = vpi_iterate(vpiArgument, call);
    vpiHandle arg = it ? vpi_scan(it) : 0;
    s_vpi_value val;
    int n = 0;
    if (!arg) {
        fail("call has no argument");
        return 0;
    }
    val.format = vpiIntVal;
    vpi_get_value(arg, &val);
    n = val.value.integer;
    if (it && vpi_scan(it)) fail("call has an extra argument");
    *count = n;
    return 1;
}

static PLI_INT32 fn_compiletf(PLI_BYTE8 *unused)
{
    (void)unused;
    compiletf_count++;
    vpi_put_userdata(vpi_handle(vpiSysTfCall, 0), &marker);
    return 0;
}

static PLI_INT32 fn_calltf(PLI_BYTE8 *user_data)
{
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    s_vpi_value val;
    int n = 0;
    calltf_count++;
    if (strcmp((const char *)user_data, "ORIGINAL") != 0)
        fail("calltf user_data changed");
    if (vpi_get_userdata(call) != &marker)
        fail("call-site userdata changed");
    if (!int_arg(call, &n)) return 0;
    val.format = vpiIntVal;
    val.value.integer = 0x20 + n;
    vpi_put_value(call, &val, 0, vpiNoDelay);
    return 0;
}

static void collect_assignments(vpiHandle parent)
{
    vpiHandle it = vpi_iterate(vpiStmt, parent);
    vpiHandle stmt;
    while (it && (stmt = vpi_scan(it))) {
        if (vpi_get(vpiType, stmt) == vpiAssignment) {
            unsigned i;
            for (i = 0; i < sizeof run_assignments / sizeof run_assignments[0]; i++)
                if (!run_assignments[i]) {
                    run_assignments[i] = stmt;
                    break;
                }
        } else {
            collect_assignments(stmt);
        }
    }
}

static void check_call(vpiHandle call, int expected_arg, int canonical)
{
    int n = 0;
    if (!call || vpi_get(vpiType, call) != vpiSysFuncCall) {
        fail("operand is not a vpiSysFuncCall");
        return;
    }
    if (strcmp(vpi_get_str(vpiName, call), "$issue4295_fn") != 0)
        fail("call name is not $issue4295_fn");
    if (canonical && vpi_get_userdata(call) != &marker)
        fail("metadata call handle lost userdata");
    if (!int_arg(call, &n) || n != expected_arg)
        fail("call argument value");
}

static PLI_INT32 probe(PLI_BYTE8 *unused)
{
    vpiHandle task = vpi_handle_by_name("top.run", 0);
    vpiHandle block = task ? vpi_handle(vpiStmt, task) : 0;
    vpiHandle rhs, it, idx, arg;
    vpiHandle call0 = 0, call1 = 0;
    s_vpi_value val;
    unsigned i;
    (void)unused;

    if (!task || !block) {
        fail("top.run task or block missing");
        return 0;
    }
    collect_assignments(block);
    for (i = 0; i < 4; i++) {
        if (!run_assignments[i]) {
            fail("assignment missing");
            return 0;
        }
        if (!vpi_handle(vpiLhs, run_assignments[i])
            || !vpi_handle(vpiRhs, run_assignments[i]))
            fail("assignment LHS/RHS relation missing");
    }
    rhs = vpi_handle(vpiRhs, run_assignments[1]);
    if (!rhs || vpi_get(vpiType, rhs) != vpiOperation
        || vpi_get(vpiOpType, rhs) != vpiAddOp)
        fail("two-call RHS is not an add operation");
    else {
        it = vpi_iterate(vpiOperand, rhs);
        call0 = it ? vpi_scan(it) : 0;
        call1 = it ? vpi_scan(it) : 0;
        if (!call0 || !call1 || vpi_scan(it)) fail("two-call operands");
        if (call0 == call1) fail("same-name calls share a handle");
        check_call(call0, 1, 1);
        check_call(call1, 2, 1);
    }
    rhs = vpi_handle(vpiRhs, run_assignments[2]);
    if (!rhs) {
        fail("selector RHS missing");
    } else {
        idx = vpi_handle(vpiIndex, rhs);
        check_call(idx, 3, 0);
    }
    rhs = vpi_handle(vpiRhs, run_assignments[3]);
    if (!rhs || vpi_get(vpiType, rhs) != vpiFuncCall
        || strcmp(vpi_get_str(vpiName, rhs), "auto_fn") != 0) {
        fail("automatic function RHS missing");
    } else {
        it = vpi_iterate(vpiArgument, rhs);
        arg = it ? vpi_scan(it) : 0;
        check_call(arg, 4, 1);
    }
    if (compiletf_count != 4) fail("compiletf per source occurrence");
    if (calltf_count != 0) fail("calltf during structural traversal");

    rhs = vpi_handle(vpiRhs, run_assignments[1]);
    val.format = vpiIntVal;
    val.value.integer = 0;
    vpi_get_value(rhs, &val);
    if (val.value.integer != 0x43) fail("explicit read return value");
    if (calltf_count != 2) fail("explicit read call count");
    return 0;
}

static PLI_INT32 finish_check(PLI_BYTE8 *unused)
{
    s_vpi_value val;
    (void)unused;
    if (compiletf_count != 4) fail("final compiletf count");
    if (calltf_count != 6) fail("final calltf count");
    val.format = vpiIntVal;
    val.value.integer = failures == 0;
    vpi_put_value(vpi_handle(vpiSysTfCall, 0), &val, 0, vpiNoDelay);
    return 0;
}

static void register_tasks(void)
{
    s_vpi_systf_data tf;
    memset(&tf, 0, sizeof tf);
    tf.type = vpiSysTask;
    tf.tfname = "$issue4295_probe";
    tf.calltf = probe;
    vpi_register_systf(&tf);
    memset(&tf, 0, sizeof tf);
    tf.type = vpiSysFunc;
    tf.sysfunctype = vpiIntFunc;
    tf.tfname = "$issue4295_finish";
    tf.calltf = finish_check;
    vpi_register_systf(&tf);
    memset(&tf, 0, sizeof tf);
    tf.type = vpiSysFunc;
    tf.sysfunctype = vpiIntFunc;
    tf.tfname = "$issue4295_fn";
    tf.user_data = (PLI_BYTE8 *)"ORIGINAL";
    tf.compiletf = fn_compiletf;
    tf.calltf = fn_calltf;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
