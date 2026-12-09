#include <string.h>
#include <vpi_user.h>

static vpiHandle probe_assignments[5];
static unsigned read_count, check_count;
static int failed;

static void fail(const char *message)
{
    vpi_printf("FAIL issue4290 %s\n", message);
    failed = 1;
}

static vpiHandle find_stmt(vpiHandle parent, int type, unsigned *skip)
{
    vpiHandle iter = vpi_iterate(vpiStmt, parent);
    vpiHandle stmt, match;
    while (iter && (stmt = vpi_scan(iter))) {
        if (vpi_get(vpiType, stmt) == type) {
            if (!*skip) {
                vpi_free_object(iter);
                return stmt;
            }
            --*skip;
        }
        match = find_stmt(stmt, type, skip);
        if (match) {
            vpi_free_object(iter);
            return match;
        }
    }
    return 0;
}

static vpiHandle nth_stmt(vpiHandle parent, int type, unsigned index)
{
    return find_stmt(parent, type, &index);
}

static int named_in(vpiHandle obj, const char *name, vpiHandle scope)
{
    const char *full;
    if (!obj) return 0;
    full = vpi_get_str(vpiName, obj);
    if (!full || strcmp(full, name) != 0) return 0;
    return scope == 0 || vpi_handle(vpiScope, obj) == scope;
}

/* One assignment relation pair: the LHS variable in its scope and the
   RHS as either a constant value or a variable in its scope. */
static int check_pair(vpiHandle stmt, const char *lhs_name, vpiHandle lhs_scope,
                      int rhs_type, const char *rhs_name, vpiHandle rhs_scope,
                      int const_value)
{
    vpiHandle lhs, rhs;

    if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment) return 0;
    lhs = vpi_handle(vpiLhs, stmt);
    rhs = vpi_handle(vpiRhs, stmt);
    if (!named_in(lhs, lhs_name, lhs_scope) || !rhs) return 0;
    switch (rhs_type) {
      case vpiConstant: {
        s_vpi_value value;
        if (vpi_get(vpiType, rhs) != vpiConstant) return 0;
        value.format = vpiIntVal;
        vpi_get_value(rhs, &value);
        return (value.value.integer & 0xff) == const_value;
      }
      case 0:
        return named_in(rhs, rhs_name, rhs_scope);
      default:
        return 0;
    }
}

/* The sum RHS: a vpiAddOp operation over two variables in the task. */
static int check_sum_pair(vpiHandle stmt, const char *lhs_name, vpiHandle lhs_scope,
                          const char *first_name, const char *second_name,
                          vpiHandle op_scope)
{
    vpiHandle lhs, rhs, iter, first, second;

    if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment) return 0;
    lhs = vpi_handle(vpiLhs, stmt);
    if (!named_in(lhs, lhs_name, lhs_scope)) return 0;
    rhs = vpi_handle(vpiRhs, stmt);
    if (!rhs || vpi_get(vpiType, rhs) != vpiOperation
        || vpi_get(vpiOpType, rhs) != vpiAddOp)
        return 0;
    iter = vpi_iterate(vpiOperand, rhs);
    if (!iter) return 0;
    /* Scanning off the end frees the iterator itself (vpi_iter.cc),
       so the third scan below consumes it; never free it here. */
    first = vpi_scan(iter);
    second = vpi_scan(iter);
    if (!first || !second)
        return 0;
    if (vpi_scan(iter))
        return 0;
    if (!named_in(first, first_name, op_scope)) return 0;
    if (!named_in(second, second_name, op_scope)) return 0;
    return 1;
}

/* A unary RHS: one vpiOperand naming the task variable. */
static int check_unary_pair(vpiHandle stmt, const char *lhs_name,
                            vpiHandle lhs_scope, int op_type,
                            const char *operand_name, vpiHandle op_scope)
{
    vpiHandle lhs, rhs, iter, operand;

    if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment) return 0;
    lhs = vpi_handle(vpiLhs, stmt);
    if (!named_in(lhs, lhs_name, lhs_scope)) return 0;
    rhs = vpi_handle(vpiRhs, stmt);
    if (!rhs || vpi_get(vpiType, rhs) != vpiOperation
        || vpi_get(vpiOpType, rhs) != op_type)
        return 0;
    iter = vpi_iterate(vpiOperand, rhs);
    if (!iter) return 0;
    operand = vpi_scan(iter);
    if (!operand || !named_in(operand, operand_name, op_scope)) return 0;
    return vpi_scan(iter) == 0;
}

/* A conditional RHS: condition, true and false operands in that order. */
static int check_ternary_pair(vpiHandle stmt, const char *lhs_name,
                              vpiHandle lhs_scope, const char *first_name,
                              const char *second_name, vpiHandle op_scope,
                              int const_value)
{
    vpiHandle lhs, rhs, iter, first, second, third;
    s_vpi_value value;

    if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment) return 0;
    lhs = vpi_handle(vpiLhs, stmt);
    if (!named_in(lhs, lhs_name, lhs_scope)) return 0;
    rhs = vpi_handle(vpiRhs, stmt);
    if (!rhs || vpi_get(vpiType, rhs) != vpiOperation
        || vpi_get(vpiOpType, rhs) != 32)
        return 0;
    iter = vpi_iterate(vpiOperand, rhs);
    if (!iter) return 0;
    first = vpi_scan(iter);
    second = vpi_scan(iter);
    third = vpi_scan(iter);
    if (!first || !second || !third) return 0;
    if (vpi_scan(iter)) return 0;
    if (!named_in(first, first_name, op_scope)) return 0;
    if (!named_in(second, second_name, op_scope)) return 0;
    if (vpi_get(vpiType, third) != vpiConstant) return 0;
    value.format = vpiIntVal;
    vpi_get_value(third, &value);
    return value.format == vpiIntVal
        && (value.value.integer & 0xff) == const_value;
}

static PLI_INT32 before_task(p_cb_data cb)
{
    vpiHandle top = vpi_handle_by_name("top", 0);
    vpiHandle drive = vpi_handle_by_name("top.drive", 0);
    vpiHandle task = vpi_handle_by_name("top.probe", 0);
    vpiHandle root = drive ? vpi_handle(vpiStmt, drive) : 0;
    vpiHandle task_root = task ? vpi_handle(vpiStmt, task) : 0;
    vpiHandle rhs;
    s_vpi_value value;
    (void)cb;

    if (!top || !drive || !task || !root || !task_root) {
        fail("cannot resolve top, drive or probe");
        return 0;
    }
    /* Static task statements: argument RHS, variable RHS, NBA variable RHS. */
    if (!check_pair(nth_stmt(root, vpiAssignment, 0), "init_v", top,
                    0, "v", drive, 0)
        || !check_pair(nth_stmt(root, vpiAssignment, 1), "static_a", top,
                       0, "init_v", top, 0)
        || !check_pair(nth_stmt(root, vpiAssignment, 2), "static_b", top,
                       0, "init_v", top, 0))
        fail("drive LHS/RHS relations or scopes wrong");

    /* Automatic task statements, kept for the live read checks. */
    probe_assignments[0] = nth_stmt(task_root, vpiAssignment, 0);
    probe_assignments[1] = nth_stmt(task_root, vpiAssignment, 1);
    probe_assignments[2] = nth_stmt(task_root, vpiAssignment, 2);
    if (!check_pair(probe_assignments[0], "local_v", task,
                    0, "in", task, 0))
        fail("probe local RHS relation wrong");
    if (!check_sum_pair(probe_assignments[1], "static_a", top,
                        "local_v", "in", task))
        fail("probe sum RHS relation wrong");
    if (!check_pair(probe_assignments[2], "static_b", top,
                    0, "in", task, 0))
        fail("probe NBA RHS relation wrong");
    if (!check_pair(nth_stmt(task_root, vpiAssignment, 3), "init_v", top,
                    vpiConstant, 0, 0, 0xC3))
        fail("probe constant RHS relation wrong");

    /* Unary and conditional RHS expressions the emitter fully describes. */
    probe_assignments[3] = nth_stmt(task_root, vpiAssignment, 4);
    probe_assignments[4] = nth_stmt(task_root, vpiAssignment, 5);
    if (!check_unary_pair(probe_assignments[3], "static_u", top, vpiBitNegOp,
                          "in", task))
        fail("probe unary RHS relation wrong");
    if (!check_ternary_pair(probe_assignments[4], "static_t", top,
                            "c", "in", task, 0x00))
        fail("probe conditional RHS relation wrong");

    /* An automatic RHS read outside its call reports unavailable. */
    rhs = probe_assignments[0] ? vpi_handle(vpiRhs, probe_assignments[0]) : 0;
    if (!rhs) {
        fail("automatic RHS relation missing");
    } else {
        value.format = vpiHexStrVal;
        vpi_get_value(rhs, &value);
        if (value.format != vpiHexStrVal || strcmp(value.value.str, "xx") != 0)
            fail("inactive automatic RHS did not read as unavailable");
    }
    return 0;
}

static PLI_INT32 read_values(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle iter = vpi_iterate(vpiArgument, call);
    vpiHandle arg = iter ? vpi_scan(iter) : 0;
    s_vpi_value value;
    int in;
    (void)user;

    if (iter) vpi_free_object(iter);
    if (!arg) {
        fail("missing argument to $issue4290_read");
        return 0;
    }
    value.format = vpiIntVal;
    vpi_get_value(arg, &value);
    in = value.value.integer & 0xff;

    {
        vpiHandle r0 = probe_assignments[0]
            ? vpi_handle(vpiRhs, probe_assignments[0]) : 0;
        vpiHandle r1 = probe_assignments[1]
            ? vpi_handle(vpiRhs, probe_assignments[1]) : 0;
        vpiHandle r3 = probe_assignments[3]
            ? vpi_handle(vpiRhs, probe_assignments[3]) : 0;
        vpiHandle r4 = probe_assignments[4]
            ? vpi_handle(vpiRhs, probe_assignments[4]) : 0;
        if (!r0 || !r1 || !r3 || !r4) {
            fail("task assignment RHS handles missing during the call");
            return 0;
        }
        value.format = vpiIntVal;
        vpi_get_value(r0, &value);
        if (value.format != vpiIntVal || (value.value.integer & 0xff) != in)
            fail("live in operand value");

        value.format = vpiIntVal;
        vpi_get_value(r1, &value);
        if (value.format != vpiIntVal || (value.value.integer & 0xff) != ((in + in) & 0xff))
            fail("live sum operand value");

        value.format = vpiIntVal;
        vpi_get_value(r3, &value);
        if (value.format != vpiIntVal || (value.value.integer & 0xff) != ((~in) & 0xff))
            fail("live unary operand value");

        value.format = vpiIntVal;
        vpi_get_value(r4, &value);
        if (value.format != vpiIntVal || (value.value.integer & 0xff) != in)
            fail("live conditional operand value");
    }
    ++read_count;
    return 0;
}

static PLI_INT32 check_statics(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle iter = vpi_iterate(vpiArgument, call);
    vpiHandle phase_arg = iter ? vpi_scan(iter) : 0;
    vpiHandle a = vpi_handle_by_name("top.static_a", 0);
    vpiHandle b = vpi_handle_by_name("top.static_b", 0);
    s_vpi_value value;
    int phase;
    (void)user;

    if (iter) vpi_free_object(iter);
    if (!phase_arg || !a || !b) {
        fail("check arguments missing");
        return 0;
    }
    value.format = vpiIntVal;
    vpi_get_value(phase_arg, &value);
    phase = value.value.integer;

    value.format = vpiIntVal;
    vpi_get_value(a, &value);
    if ((value.value.integer & 0xff) != (phase == 1 ? 0x78 : 0x08))
        fail("static_a value with changing input");
    vpi_get_value(b, &value);
    if ((value.value.integer & 0xff) != (phase == 1 ? 0x3C : 0x04))
        fail("static_b value with changing input");
    ++check_count;
    return 0;
}

static PLI_INT32 finish_check(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (read_count != 2 || check_count != 2) {
        vpi_printf("FAIL issue4290 reads=%u checks=%u\n", read_count, check_count);
        failed = 1;
    }
    if (!failed) vpi_printf("issue4290 PASSED\n");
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
    cb.cb_rtn = before_task;
    vpi_register_cb(&cb);

    tf.type = vpiSysTask;
    tf.tfname = "$issue4290_read";
    tf.calltf = read_values;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4290_check";
    tf.calltf = check_statics;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4290_finish";
    tf.calltf = finish_check;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
