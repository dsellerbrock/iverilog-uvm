#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiAssignmentPatternOp
#define vpiAssignmentPatternOp 75
#endif

static int failed;
static unsigned check_count;
static unsigned copy_count;
static unsigned stream_count;

static void fail(const char *message)
{
    if (!failed)
        vpi_printf("FAIL issue4294 %s\n", message);
    failed = 1;
}

static void fail_value(const char *what, const char *expected,
                       const char *actual)
{
    char message[512];
    snprintf(message, sizeof message, "%s: expected %s, got %s",
             what, expected, actual ? actual : "<null>");
    fail(message);
}

static void collect_assignments(vpiHandle parent, vpiHandle *out,
                                unsigned *count, unsigned max)
{
    vpiHandle iter = vpi_iterate(vpiStmt, parent);
    vpiHandle stmt;
    while (iter && (stmt = vpi_scan(iter))) {
        if (vpi_get(vpiType, stmt) == vpiAssignment) {
            if (*count < max)
                out[*count] = stmt;
            ++*count;
        } else {
            collect_assignments(stmt, out, count, max);
        }
    }
}

static int read_int(vpiHandle handle, int *out)
{
    s_vpi_value value;
    if (!handle) return 0;
    value.format = vpiIntVal;
    vpi_get_value(handle, &value);
    if (value.format != vpiIntVal) return 0;
    *out = value.value.integer;
    return 1;
}

static void expect_int_prop(vpiHandle handle, int property, int expected,
                            const char *what)
{
    int actual;
    if (!handle) {
        fail(what);
        return;
    }
    actual = vpi_get(property, handle);
    if (actual != expected) {
        char buf[128];
        snprintf(buf, sizeof buf, "%s: expected %d, got %d",
                 what, expected, actual);
        fail(buf);
    }
}

static void expect_name(vpiHandle handle, const char *expected,
                        const char *what)
{
    const char *actual = handle ? vpi_get_str(vpiName, handle) : 0;
    if (!actual || strcmp(actual, expected) != 0)
        fail_value(what, expected, actual);
}

static void expect_decompile(vpiHandle handle, const char *expected,
                             const char *what)
{
    const char *actual = handle ? vpi_get_str(vpiDecompile, handle) : 0;
    if (!actual || strcmp(actual, expected) != 0)
        fail_value(what, expected, actual);
}

static void expect_bits(vpiHandle handle, const char *expected,
                        const char *what)
{
    s_vpi_value value;
    if (!handle) {
        fail(what);
        return;
    }
    memset(&value, 0, sizeof value);
    value.format = vpiBinStrVal;
    vpi_get_value(handle, &value);
    if (value.format != vpiBinStrVal || !value.value.str
        || strcmp(value.value.str, expected) != 0)
        fail_value(what, expected,
                   value.format == vpiBinStrVal ? value.value.str : 0);
}

static void check_scope_count(const char *name, unsigned expected,
                              const char *what)
{
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
    vpiHandle root = scope ? vpi_handle(vpiStmt, scope) : 0;
    vpiHandle assignments[64];
    unsigned count = 0;
    if (!scope || !root) {
        fail(what);
        return;
    }
    collect_assignments(root, assignments, &count, 64);
    if (count != expected) {
        char buf[128];
        snprintf(buf, sizeof buf, "%s: expected %u assignments, got %u",
                 what, expected, count);
        fail(buf);
    }
}

static void check_cast_expr(vpiHandle expr, const char *decompile,
                            int signed_flag, const char *bits,
                            const char *what)
{
    vpiHandle iter;
    vpiHandle operand;
    vpiHandle src = vpi_handle_by_name((PLI_BYTE8 *)"top.src", 0);
    vpiHandle typespec;

    if (!expr || vpi_get(vpiType, expr) != vpiOperation
        || vpi_get(vpiOpType, expr) != vpiCastOp) {
        fail(what);
        return;
    }
    expect_int_prop(expr, vpiSize, 12, what);
    expect_int_prop(expr, vpiSigned, signed_flag, what);
    expect_decompile(expr, decompile, what);

    iter = vpi_iterate(vpiOperand, expr);
    operand = iter ? vpi_scan(iter) : 0;
    if (!operand || operand != src)
        fail("cast operand is not top.src");
    else if (vpi_scan(iter)) {
        fail("cast has an extra operand");
        vpi_free_object(iter);
    }

    typespec = vpi_handle(vpiTypespec, expr);
    if (!typespec) {
        fail("cast has no typespec");
    } else {
        expect_int_prop(typespec, vpiSize, 12, "cast typespec width");
        expect_int_prop(typespec, vpiSigned, signed_flag,
                        "cast typespec signedness");
    }
    expect_bits(expr, bits, what);
}

static void collect_rhs_operands(vpiHandle expr, vpiHandle *ops,
                                 unsigned max, unsigned *count)
{
    vpiHandle iter = vpi_iterate(vpiOperand, expr);
    vpiHandle op;
    while (iter && (op = vpi_scan(iter))) {
        if (*count < max)
            ops[*count] = op;
        ++*count;
    }
}

static void check_pattern_constants(vpiHandle expr, const char *decompile,
                                    const int *want, unsigned n,
                                    const char *what)
{
    vpiHandle ops[8];
    unsigned count = 0;
    unsigned i;

    if (!expr || vpi_get(vpiType, expr) != vpiOperation
        || vpi_get(vpiOpType, expr) != vpiAssignmentPatternOp) {
        fail(what);
        return;
    }
    expect_decompile(expr, decompile, what);
    collect_rhs_operands(expr, ops, 8, &count);
    if (count != n) {
        char buf[128];
        snprintf(buf, sizeof buf, "%s: expected %u operands, got %u",
                 what, n, count);
        fail(buf);
        return;
    }
    for (i = 0; i < n; i += 1) {
        int value = 0;
        if (!read_int(ops[i], &value) || value != want[i]) {
            char buf[160];
            snprintf(buf, sizeof buf, "%s operand %u: expected %d, got %d",
                     what, i, want[i], value);
            fail(buf);
        }
    }
}

static void check_cast_scope(void)
{
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)"top.run_cast", 0);
    vpiHandle root = scope ? vpi_handle(vpiStmt, scope) : 0;
    vpiHandle assignments[8];
    unsigned count = 0;

    if (!scope || !root) {
        fail("missing top.run_cast");
        return;
    }
    collect_assignments(root, assignments, &count, 8);
    if (count != 3) {
        fail("top.run_cast assignment count");
        return;
    }
    check_cast_expr(vpi_handle(vpiRhs, assignments[0]),
                    "s12_t'(src)", 1, "100000000001", "s12_t cast");
    check_cast_expr(vpi_handle(vpiRhs, assignments[1]),
                    "u12_t'(src)", 0, "100000000001", "u12_t cast");
    check_cast_expr(vpi_handle(vpiRhs, assignments[2]),
                    "signed'(src)", 1, "100000000001", "signed cast");
}

static void check_pattern_scope(void)
{
    static const int p1[] = { 3, 4 };
    static const int p2[] = { 12, 2 };
    static const int nested_arr[] = { 5, 6 };
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)"top.run_pattern", 0);
    vpiHandle root = scope ? vpi_handle(vpiStmt, scope) : 0;
    vpiHandle assignments[8];
    vpiHandle ops[4];
    vpiHandle nested;
    unsigned count = 0;
    unsigned n = 0;
    int value;

    if (!scope || !root) {
        fail("missing top.run_pattern");
        return;
    }
    collect_assignments(root, assignments, &count, 8);
    if (count != 3) {
        fail("top.run_pattern assignment count");
        return;
    }
    check_pattern_constants(vpi_handle(vpiRhs, assignments[0]),
                            "'{4'd3, 4'd4}", p1, 2, "named pattern");
    check_pattern_constants(vpi_handle(vpiRhs, assignments[1]),
                            "'{4'd12, 4'd2}", p2, 2,
                            "reordered keyed pattern");

    nested = vpi_handle(vpiRhs, assignments[2]);
    if (!nested || vpi_get(vpiType, nested) != vpiOperation
        || vpi_get(vpiOpType, nested) != vpiAssignmentPatternOp) {
        fail("nested pattern outer operation");
        return;
    }
    expect_decompile(nested, "'{'{4'd5, 4'd6}, 4'd7}", "nested pattern");
    collect_rhs_operands(nested, ops, 4, &n);
    if (n != 2) {
        fail("nested pattern outer arity");
        return;
    }
    check_pattern_constants(ops[0], "'{4'd5, 4'd6}", nested_arr, 2,
                            "nested positional pattern");
    if (!read_int(ops[1], &value) || value != 7)
        fail("nested pattern trailing member");
}

static vpiHandle find_array_assign(vpiHandle *assignments, unsigned count,
                                   const char *lhs_name,
                                   const char *rhs_name,
                                   const char *what)
{
    vpiHandle lhs_want =
        vpi_handle_by_name((PLI_BYTE8 *)lhs_name, 0);
    vpiHandle rhs_want =
        vpi_handle_by_name((PLI_BYTE8 *)rhs_name, 0);
    unsigned i;

    if (!lhs_want || !rhs_want) {
        fail("missing array handles");
        return 0;
    }
    for (i = 0; i < count && i < 64; i += 1) {
        vpiHandle lhs = vpi_handle(vpiLhs, assignments[i]);
        vpiHandle rhs = vpi_handle(vpiRhs, assignments[i]);
        if (lhs == lhs_want && rhs == rhs_want)
            return assignments[i];
    }
    fail(what);
    return 0;
}

static void check_copy_scope(void)
{
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)"top.run_copy", 0);
    vpiHandle root = scope ? vpi_handle(vpiStmt, scope) : 0;
    vpiHandle assignments[64];
    copy_count = 0;

    if (!scope || !root) {
        fail("missing top.run_copy");
        return;
    }
    collect_assignments(root, assignments, &copy_count, 64);
    if (!find_array_assign(assignments, copy_count, "top.arr", "top.arr2",
                           "whole-array arr copy operand tree"))
        fail("missing whole-array copy source operands");
    if (!find_array_assign(assignments, copy_count, "top.rev", "top.arr2",
                           "whole-array rev copy operand tree"))
        fail("missing whole-array copy source operands");
}

static void expect_array_lhs(vpiHandle *assignments, unsigned count,
                             const char *lhs_name, const char *what)
{
    vpiHandle want = vpi_handle_by_name((PLI_BYTE8 *)lhs_name, 0);
    unsigned i;
    for (i = 0; i < count && i < 256; i += 1) {
        vpiHandle lhs = vpi_handle(vpiLhs, assignments[i]);
        if (lhs != want)
            continue;
        expect_name(lhs, lhs_name + 4, what);
        return;
    }
    fail(what);
}

static void check_stream_scope(void)
{
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)"top.run_stream", 0);
    vpiHandle root = scope ? vpi_handle(vpiStmt, scope) : 0;
    vpiHandle assignments[256];
    vpiHandle right_rhs = 0;
    vpiHandle left_rhs = 0;
    vpiHandle want_arr;
    vpiHandle want_rev;
    const char *right_first;
    const char *left_first;
    unsigned i;

    stream_count = 0;
    if (!scope || !root) {
        fail("missing top.run_stream");
        return;
    }
    collect_assignments(root, assignments, &stream_count, 256);
    want_arr = vpi_handle_by_name((PLI_BYTE8 *)"top.arr", 0);
    want_rev = vpi_handle_by_name((PLI_BYTE8 *)"top.rev", 0);
    for (i = 0; i < stream_count && i < 256; i += 1) {
        vpiHandle lhs = vpi_handle(vpiLhs, assignments[i]);
        if (lhs == want_arr && !right_rhs)
            right_rhs = vpi_handle(vpiRhs, assignments[i]);
        if (lhs == want_rev && !left_rhs)
            left_rhs = vpi_handle(vpiRhs, assignments[i]);
    }
    expect_array_lhs(assignments, stream_count, "top.arr",
                     "streaming right whole-array LHS");
    expect_array_lhs(assignments, stream_count, "top.rev",
                     "streaming left whole-array LHS");
    if (!right_rhs || !left_rhs) {
        fail("streaming source operands missing");
        return;
    }
    if (vpi_get(vpiType, right_rhs) != vpiOperation || vpi_get(vpiOpType, right_rhs) != vpiAssignmentPatternOp)
        fail("streaming right source aggregate");
    if (vpi_get(vpiType, left_rhs) != vpiOperation || vpi_get(vpiOpType, left_rhs) != vpiAssignmentPatternOp)
        fail("streaming left source aggregate");
    if (vpi_get(vpiSize, right_rhs) != 1 || vpi_get(vpiSize, left_rhs) != 1)
        fail("streaming source aggregate width");

    {
        vpiHandle iter = vpi_iterate(vpiOperand, right_rhs);
        vpiHandle first = iter ? vpi_scan(iter) : 0;
        right_first = first ? vpi_get_str(vpiDecompile, first) : 0;
    }
    {
        vpiHandle iter = vpi_iterate(vpiOperand, left_rhs);
        vpiHandle first = iter ? vpi_scan(iter) : 0;
        left_first = first ? vpi_get_str(vpiDecompile, first) : 0;
    }
    if (!right_first || !left_first || strcmp(right_first, left_first) == 0)
        fail("streaming direction did not change source operand order");
}

static PLI_INT32 check_values(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    check_scope_count("top.run_cast", 3, "cast assignments");
    check_scope_count("top.run_pattern", 3, "pattern assignments");
    check_cast_scope();
    check_pattern_scope();
    check_copy_scope();
    check_stream_scope();
    ++check_count;
    return 0;
}

static PLI_INT32 finish_check(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (check_count != 1) {
        vpi_printf("FAIL issue4294 checks=%u\n", check_count);
        failed = 1;
    }
    if (!failed)
        vpi_printf("issue4294 PASSED\n");
    return 0;
}

static void register_probe(void)
{
    static int registered;
    s_vpi_systf_data tf = { 0 };

    if (registered) return;
    registered = 1;

    tf.type = vpiSysTask;
    tf.tfname = "$issue4294_check";
    tf.calltf = check_values;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4294_finish";
    tf.calltf = finish_check;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
