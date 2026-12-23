#include <string.h>
#include <vpi_user.h>

static vpiHandle single_repeat, single_event, case_repeat;
static unsigned checks;
static int failed;

static PLI_INT32 fail(const char *message)
{
    vpi_printf("FAIL issue3893 %s\n", message);
    failed = 1;
    return 0;
}

static int location(vpiHandle obj, int line)
{
    const char *file = vpi_get_str(vpiFile, obj);
    return file && strstr(file, "issue3893_vpi_blocking_repeat.sv")
        && vpi_get(vpiLineNo, obj) == line;
}

static vpiHandle repeat_control(vpiHandle assign)
{
    vpiHandle repeat = vpi_handle(vpiRepeatControl, assign);
    vpiHandle event = repeat ? vpi_handle(vpiEventControl, repeat) : 0;
    if (!repeat || vpi_get(vpiType, repeat) != vpiRepeatControl
        || !event || vpi_get(vpiType, event) != vpiEventControl
        || vpi_handle(vpiParent, repeat) != assign
        || vpi_handle(vpiParent, event) != repeat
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

static int constant_type(vpiHandle count, int width, int is_signed)
{
    return count && vpi_get(vpiType, count) == vpiConstant
        && vpi_get(vpiSize, count) == width
        && vpi_get(vpiSigned, count) == is_signed;
}

static int lhs_is(vpiHandle stmt, const char *name)
{
    vpiHandle lhs = vpi_handle(vpiLhs, stmt);
    const char *lname = lhs ? vpi_get_str(vpiName, lhs) : 0;
    return lname && strcmp(lname, name) == 0;
}

static int lhs_synthetic(vpiHandle stmt)
{
    vpiHandle lhs = vpi_handle(vpiLhs, stmt);
    const char *lname = lhs ? vpi_get_str(vpiName, lhs) : 0;
    return lname && strncmp(lname, "_ivl_", 5) == 0;
}

static int find_ordinary_repeat(vpiHandle stmt, int seen_repeat);

static int collect_repeats(vpiHandle root, vpiHandle *out, unsigned max,
                           unsigned *count)
{
    vpiHandle iter, child;
    if (!root) return 1;
    if (vpi_get(vpiType, root) == vpiAssignment) {
        if (lhs_synthetic(root)) return 0;
        vpiHandle repeat = vpi_handle(vpiRepeatControl, root);
        if (repeat) {
            if (!lhs_is(root, "q") || *count >= max || !repeat_control(root))
                return 0;
            if (vpi_iterate(vpiStmt, root)) return 0;
            out[(*count)++] = root;
        }
    }
    iter = vpi_iterate(vpiStmt, root);
    while (iter && (child = vpi_scan(iter))) {
        if (!collect_repeats(child, out, max, count)) {
            vpi_free_object(iter);
            return 0;
        }
    }
    return 1;
}

static PLI_INT32 probe(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle single = vpi_handle_by_name("top.single", 0);
    vpiHandle cases = vpi_handle_by_name("top.cases", 0);
    vpiHandle ordinary = vpi_handle_by_name("top.ordinary", 0);
    vpiHandle root, assigns[7], repeat, event, count, iter, arg;
    s_vpi_value value;
    unsigned i, n = 0;
    int expected;
    (void)user;

    root = single ? vpi_handle(vpiStmt, single) : 0;
    if (!root || vpi_get(vpiType, root) != vpiAssignment
        || !lhs_is(root, "q") || vpi_iterate(vpiStmt, root))
        return fail("singleton task root is not one source assignment");
    repeat = repeat_control(root);
    event = repeat ? vpi_handle(vpiEventControl, repeat) : 0;
    if (!repeat) return fail("singleton blocking repeat control missing");
    count = vpi_handle(vpiExpr, repeat);
    if (!constant_type(count, 6, 1) || !integer_value(count, 2))
        return fail("singleton count is not signed six-bit constant 2");
    if (!location(repeat, 9) || !location(event, 11))
        return fail("singleton repeat or event source location");
    if (checks && (!vpi_compare_objects(single_repeat, repeat)
                   || !vpi_compare_objects(single_event, event)))
        return fail("singleton repeat or event identity changed");
    single_repeat = repeat;
    single_event = event;

    root = cases ? vpi_handle(vpiStmt, cases) : 0;
    if (!root || !collect_repeats(root, assigns, 7, &n) || n != 7)
        return fail("expected seven source blocking repeat assignments");

    repeat = repeat_control(assigns[0]);
    event = repeat ? vpi_handle(vpiEventControl, repeat) : 0;
    if (!repeat || !location(repeat, 17) || !location(event, 18))
        return fail("count-zero repeat or event source location");
    repeat = repeat_control(assigns[1]);
    event = repeat ? vpi_handle(vpiEventControl, repeat) : 0;
    if (!repeat || !location(repeat, 20) || !location(event, 21))
        return fail("count-one repeat or event source location");
    repeat = repeat_control(assigns[2]);
    event = repeat ? vpi_handle(vpiEventControl, repeat) : 0;
    if (!repeat || !location(repeat, 23) || !location(event, 24))
        return fail("four-state repeat or event source location");

    for (i = 0; i < 2; i++) {
        count = vpi_handle(vpiExpr, vpi_handle(vpiRepeatControl, assigns[i]));
        if (!constant_type(count, 5, i) || !integer_value(count, i))
            return fail("optimized constant count changed");
    }
    count = vpi_handle(vpiExpr, vpi_handle(vpiRepeatControl, assigns[2]));
    if (!constant_type(count, 6, 1)) return fail("four-state count type");
    value.format = vpiBinStrVal;
    vpi_get_value(count, &value);
    if (value.format != vpiBinStrVal || strcmp(value.value.str, "00xz00"))
        return fail("four-state count bits changed");

    iter = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
    if (!iter) return fail("missing probe argument");
    arg = vpi_scan(iter);
    value.format = vpiIntVal;
    vpi_get_value(arg, &value);
    expected = value.value.integer;
    vpi_free_object(iter);
    count = vpi_handle(vpiExpr, vpi_handle(vpiRepeatControl, assigns[3]));
    if (!count || vpi_get(vpiType, count) != vpiOperation
        || vpi_get(vpiOpType, count) != vpiAddOp
        || vpi_get(vpiSize, count) != 8 || vpi_get(vpiSigned, count) != 1
        || !integer_value(count, expected))
        return fail("live count operation type or value");
    iter = vpi_iterate(vpiOperand, count);
    if (!iter) return fail("live count has no operands");
    arg = vpi_scan(iter);
    if (!arg || arg != vpi_handle_by_name("top.count_base", 0))
        return fail("live count does not reuse the module variable handle");
    arg = vpi_scan(iter);
    if (!constant_type(arg, 8, 1) || !integer_value(arg, 1))
        return fail("live count constant operand changed");
    if (vpi_scan(iter)) {
        vpi_free_object(iter);
        return fail("live count has extra operands");
    }
    count = vpi_handle(vpiExpr, vpi_handle(vpiRepeatControl, assigns[4]));
    if (!count || vpi_get(vpiType, count) != vpiReg
        || vpi_handle(vpiParent, count)
            != vpi_handle_by_name("top.count_words", 0)
        || vpi_get(vpiSize, count) != 6 || vpi_get(vpiSigned, count) != 1
        || !integer_value(count, 7))
        return fail("fixed-array count word type or value");
    count = vpi_handle(vpiExpr, vpi_handle(vpiRepeatControl, assigns[5]));
    if (count && (vpi_get(vpiSize, count) != 16
                  || vpi_get(vpiSigned, count) != 0
                  || !integer_value(count, expected - 1)))
        return fail("dynamic cast count was replaced by its operand");
    count = vpi_handle(vpiExpr, vpi_handle(vpiRepeatControl, assigns[6]));
    if (!constant_type(count, 8, 1) || !integer_value(count, -3))
        return fail("folded parameter cast count type or value");

    {
        static const int repeat_lines[7] = {17, 20, 23, 25, 26, 27, 28};
        static const int event_lines[7] = {18, 21, 24, 25, 26, 27, 28};
        for (i = 0; i < 7; i++) {
            repeat = vpi_handle(vpiRepeatControl, assigns[i]);
            event = vpi_handle(vpiEventControl, repeat);
            if (!checks && vpi_compare_objects(repeat, single_repeat))
                return fail("different assignments share a repeat object");
            if (i == 0) case_repeat = repeat;
            else if (checks && vpi_compare_objects(repeat, case_repeat))
                return fail("case repeat identity changed");
            if (!location(repeat, repeat_lines[i])
                || !location(event, event_lines[i]))
                return fail("case repeat or event source location");
        }
    }

    root = ordinary ? vpi_handle(vpiStmt, ordinary) : 0;
    if (!root) return fail("missing ordinary repeat task");
    if (!find_ordinary_repeat(root, 0))
        return fail("ordinary standalone repeat loop control changed");

    ++checks;
    return 0;
}

static int find_ordinary_repeat(vpiHandle stmt, int seen_repeat)
{
    vpiHandle iter, child;
    int type = vpi_get(vpiType, stmt);
    if (type == vpiAssignment) {
        if (lhs_synthetic(stmt)) return 0;
        if (seen_repeat && !lhs_is(stmt, "q"))
            return 0;
        if (seen_repeat && vpi_handle(vpiRepeatControl, stmt))
            return 0;
    }
    if (type == vpiRepeat) {
        if (seen_repeat) return 0;
        seen_repeat = 1;
    }
    iter = vpi_iterate(vpiStmt, stmt);
    while (iter && (child = vpi_scan(iter))) {
        if (!find_ordinary_repeat(child, seen_repeat)) {
            vpi_free_object(iter);
            return 0;
        }
    }
    return seen_repeat;
}

static PLI_INT32 finish(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (!failed && checks == 2) vpi_printf("issue3893 PASSED\n");
    return 0;
}

static void register_probe(void)
{
    static int registered;
    s_vpi_systf_data tf = {0};
    if (registered) return;
    registered = 1;
    tf.type = vpiSysTask;
    tf.tfname = "$issue3893_probe";
    tf.calltf = probe;
    vpi_register_systf(&tf);
    tf.tfname = "$issue3893_finish";
    tf.calltf = finish;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};
