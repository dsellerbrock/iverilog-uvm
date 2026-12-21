#include <string.h>
#include <vpi_user.h>

static vpiHandle assignments[8];
static unsigned assignment_count;
static int failed;

static void fail(const char *message)
{
    vpi_printf("FAIL issue4291 %s\n", message);
    failed = 1;
}

static void collect_assignments(vpiHandle parent)
{
    vpiHandle iter = vpi_iterate(vpiStmt, parent);
    vpiHandle stmt;
    while (iter && (stmt = vpi_scan(iter))) {
        if (vpi_get(vpiType, stmt) == vpiAssignment) {
            if (assignment_count < sizeof assignments / sizeof assignments[0])
                assignments[assignment_count] = stmt;
            ++assignment_count;
        } else {
            collect_assignments(stmt);
        }
    }
}

static int named_in(vpiHandle obj, const char *name, vpiHandle scope)
{
    const char *full;
    if (!obj) return 0;
    full = vpi_get_str(vpiName, obj);
    if (!full || strcmp(full, name) != 0) return 0;
    return scope == 0 || vpi_handle(vpiScope, obj) == scope;
}

static int check_signal_pair(vpiHandle stmt, const char *lhs_name,
                             const char *rhs_name, vpiHandle scope)
{
    vpiHandle lhs, rhs;
    if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment) return 0;
    lhs = vpi_handle(vpiLhs, stmt);
    rhs = vpi_handle(vpiRhs, stmt);
    return named_in(lhs, lhs_name, scope)
        && named_in(rhs, rhs_name, scope);
}

static int check_const_pair(vpiHandle stmt, const char *lhs_name,
                            int value, vpiHandle scope)
{
    vpiHandle lhs, rhs;
    s_vpi_value out;
    if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment) return 0;
    lhs = vpi_handle(vpiLhs, stmt);
    rhs = vpi_handle(vpiRhs, stmt);
    if (!named_in(lhs, lhs_name, scope)
        || !rhs || vpi_get(vpiType, rhs) != vpiConstant)
        return 0;
    out.format = vpiIntVal;
    vpi_get_value(rhs, &out);
    return out.format == vpiIntVal
        && (out.value.integer & 0xff) == value;
}

static unsigned char read_signal(vpiHandle top, const char *name)
{
    vpiHandle obj = vpi_handle_by_name(name, top);
    s_vpi_value out;
    if (!obj) {
        fail("missing signal");
        return 0;
    }
    out.format = vpiIntVal;
    vpi_get_value(obj, &out);
    if (out.format != vpiIntVal) {
        fail("signal value format");
        return 0;
    }
    return (unsigned char)(out.value.integer & 0xff);
}

static PLI_INT32 before_run(p_cb_data cb)
{
    vpiHandle top = vpi_handle_by_name("top", 0);
    vpiHandle task = vpi_handle_by_name("top.run", 0);
    vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
    (void)cb;

    if (!top || !task || !root) {
        fail("cannot resolve top or run task");
        return 0;
    }
    collect_assignments(root);
    if (assignment_count != 8) {
        fail("statement tree does not expose the eight source assignments");
        return 0;
    }
    if (!check_const_pair(assignments[0], "src", 0x11, top)
        || !check_signal_pair(assignments[1], "dst_delay", "src", top)
        || !check_const_pair(assignments[2], "src", 0x22, top)
        || !check_signal_pair(assignments[3], "dst_event", "src", top)
        || !check_const_pair(assignments[4], "src", 0x33, top)
        || !check_signal_pair(assignments[5], "dst_nba", "src", top)
        || !check_const_pair(assignments[6], "src", 0x44, top)
        || !check_signal_pair(assignments[7], "dst_add", "src", top))
        fail("source assignment operands or scopes wrong");
    return 0;
}

static PLI_INT32 check_values(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle top = vpi_handle_by_name("top", 0);
    (void)user;

    if (!top) {
        fail("cannot resolve top at check");
        return 0;
    }
    if (assignment_count != 8
        || !check_signal_pair(assignments[1], "dst_delay", "src", top)
        || !check_signal_pair(assignments[3], "dst_event", "src", top)
        || !check_signal_pair(assignments[5], "dst_nba", "src", top)
        || !check_signal_pair(assignments[7], "dst_add", "src", top))
        fail("source assignment handles changed after execution");
    if (read_signal(top, "top.src") != 0x44)
        fail("source value");
    if (read_signal(top, "top.dst_delay") != 0x11)
        fail("delayed blocking update did not use captured value");
    if (read_signal(top, "top.dst_event") != 0x22)
        fail("event-controlled update did not use captured value");
    if (read_signal(top, "top.dst_nba") != 0x33)
        fail("timed nonblocking update did not use captured value");
    if (read_signal(top, "top.dst_add") != 0x64)
        fail("compound assignment value");
    if (!failed)
        vpi_printf("issue4291 PASSED\n");
    return 0;
}

static void register_probe(void)
{
    static int registered;
    s_cb_data cb = { 0 };
    s_vpi_systf_data tf = { 0 };

    /* JSON ivtest also loads the module that iverilog embeds. */
    if (registered) return;
    registered = 1;

    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = before_run;
    vpi_register_cb(&cb);

    tf.type = vpiSysTask;
    tf.tfname = "$issue4291_check";
    tf.calltf = check_values;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
