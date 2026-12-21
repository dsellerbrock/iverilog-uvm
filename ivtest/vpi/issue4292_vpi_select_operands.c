#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

#define SIGNAL_PARENT (-2)
#define ASSIGNMENT_COUNT 14

static vpiHandle assignments[ASSIGNMENT_COUNT];
static vpiHandle lhs_handles[ASSIGNMENT_COUNT];
static vpiHandle rhs_handles[ASSIGNMENT_COUNT];
static unsigned assignment_count;
static unsigned check_count;
static int failed;

static void fail(const char *message)
{
    if (!failed)
        vpi_printf("FAIL issue4292 %s\n", message);
    failed = 1;
}

static void fail_value(const char *what, const char *expected,
                       const char *actual)
{
    char message[256];
    snprintf(message, sizeof message, "%s: expected %s, got %s",
             what, expected, actual ? actual : "<null>");
    fail(message);
}

static void collect_assignments(vpiHandle parent)
{
    vpiHandle iter = vpi_iterate(vpiStmt, parent);
    vpiHandle stmt;
    while (iter && (stmt = vpi_scan(iter))) {
        if (vpi_get(vpiType, stmt) == vpiAssignment) {
            if (assignment_count < ASSIGNMENT_COUNT)
                assignments[assignment_count] = stmt;
            ++assignment_count;
        } else {
            collect_assignments(stmt);
        }
    }
}

static int read_bin(vpiHandle handle, char *out, size_t out_size)
{
    s_vpi_value value;
    if (out_size) out[0] = 0;
    if (!handle) return 0;
    value.format = vpiBinStrVal;
    vpi_get_value(handle, &value);
    if (value.format != vpiBinStrVal || !value.value.str
        || strlen(value.value.str) >= out_size)
        return 0;
    strcpy(out, value.value.str);
    return 1;
}

static void expect_bin(vpiHandle handle, const char *expected,
                       const char *what)
{
    char actual[160];
    if (!read_bin(handle, actual, sizeof actual)) {
        fail_value(what, expected, "<unavailable>");
        return;
    }
    if (strcmp(actual, expected) != 0)
        fail_value(what, expected, actual);
}

/* Assignment RHS relations carry the context width of the assignment.
   Selector values occupy the low bits; check those bits and bounds. */
static void expect_low_bits(vpiHandle handle, const char *expected,
                            const char *what)
{
    char actual[160];
    size_t alen, elen;
    if (!read_bin(handle, actual, sizeof actual)) {
        fail_value(what, expected, "<unavailable>");
        return;
    }
    alen = strlen(actual);
    elen = strlen(expected);
    if (alen < elen || strcmp(actual + alen - elen, expected) != 0)
        fail_value(what, expected, actual);
}

static void expect_prop(vpiHandle handle, int property, int expected,
                        const char *what)
{
    int actual;
    char buf[64];
    if (!handle) {
        fail(what);
        return;
    }
    actual = vpi_get(property, handle);
    if (actual != expected) {
        snprintf(buf, sizeof buf, "wrong value %d, expected %d",
                 actual, expected);
        fail(buf);
        (void)what;
    }
}

static void expect_handle_int(vpiHandle handle, int property, int expected,
                              const char *what)
{
    vpiHandle child;
    s_vpi_value value;
    char buf[64];
    if (!handle) {
        fail(what);
        return;
    }
    child = vpi_handle(property, handle);
    if (!child) {
        fail(what);
        return;
    }
    value.format = vpiIntVal;
    vpi_get_value(child, &value);
    if (value.format != vpiIntVal || value.value.integer != expected) {
        snprintf(buf, sizeof buf, "wrong handle value %d, expected %d",
                 value.format == vpiIntVal ? value.value.integer : -999,
                 expected);
        fail(buf);
        (void)what;
    }
}

static void check_parent(vpiHandle handle, const char *name, int word_index,
                         const char *what)
{
    vpiHandle parent;
    const char *actual;
    char buf[96];

    if (!handle) {
        fail(what);
        return;
    }
    parent = vpi_handle(vpiParent, handle);
    actual = parent ? vpi_get_str(vpiName, parent) : 0;
    if (!parent || !actual || strcmp(actual, name) != 0) {
        snprintf(buf, sizeof buf, "parent name %s, expected %s",
                 actual ? actual : "<null>", name);
        fail_value(what, buf, "other");
        return;
    }
    if (word_index == SIGNAL_PARENT) return;

    expect_prop(parent, vpiIndex, word_index, what);
    {
        vpiHandle array = vpi_handle(vpiParent, parent);
        const char *array_name = array ? vpi_get_str(vpiName, array) : 0;
        if (!array || !array_name || strcmp(array_name, "mem") != 0
            || vpi_get(vpiType, array) != vpiRegArray) {
            snprintf(buf, sizeof buf, "bad array parent for %s", name);
            fail(buf);
        }
    }
}

static void check_signal(vpiHandle handle, const char *name,
                         const char *expected, const char *what)
{
    if (!handle) {
        fail(what);
        return;
    }
    expect_prop(handle, vpiType, vpiReg, what);
    {
        const char *actual = vpi_get_str(vpiName, handle);
        if (!actual || strcmp(actual, name) != 0)
            fail(what);
    }
    expect_bin(handle, expected, what);
}

static void check_part(vpiHandle handle, const char *name, int word_index,
                       int left, int right, const char *expected,
                       int check_size, const char *what)
{
    int width = left >= right ? left - right + 1 : right - left + 1;
    if (!handle) {
        fail(what);
        return;
    }
    expect_prop(handle, vpiType, vpiPartSelect, what);
    check_parent(handle, name, word_index, what);
    expect_prop(handle, vpiLeftRange, left, what);
    expect_prop(handle, vpiRightRange, right, what);
    expect_handle_int(handle, vpiLeftRange, left, what);
    expect_handle_int(handle, vpiRightRange, right, what);
    if (check_size)
        expect_prop(handle, vpiSize, width, what);
    expect_low_bits(handle, expected, what);
}

static void check_bit(vpiHandle handle, const char *name, int word_index,
                      int index, const char *index_bin, const char *expected,
                      const char *what)
{
    if (!handle) {
        fail(what);
        return;
    }
    expect_prop(handle, vpiType, vpiBitSelect, what);
    check_parent(handle, name, word_index, what);
    expect_prop(handle, vpiIndex, index, what);
    if (index != vpiUndefined)
        expect_handle_int(handle, vpiIndex, index, what);
    {
        vpiHandle index_handle = vpi_handle(vpiIndex, handle);
        expect_bin(index_handle, index_bin, what);
    }
    expect_prop(handle, vpiSize, 1, what);
    expect_bin(handle, expected, what);
}

static void check_indexed(vpiHandle handle, const char *name, int word_index,
                          int direction, const char *base_bin, int width,
                          const char *expected, int check_size,
                          const char *what)
{
    if (!handle) {
        fail(what);
        return;
    }
    expect_prop(handle, vpiType, vpiIndexedPartSelect, what);
    expect_prop(handle, vpiIndexedPartSelectType, direction, what);
    check_parent(handle, name, word_index, what);
    expect_handle_int(handle, vpiWidthExpr, width, what);
    if (check_size)
        expect_prop(handle, vpiSize, width, what);
    {
        vpiHandle base = vpi_handle(vpiBaseExpr, handle);
        expect_bin(base, base_bin, what);
    }
    expect_low_bits(handle, expected, what);
}

static void check_concat(vpiHandle handle, const char *name, int word_index,
                         const char *desc_bin, const char *asc_bin,
                         const char *mem_bin, const char *expected,
                         const char *what)
{
    vpiHandle iter;
    vpiHandle operands[4];
    unsigned count = 0;

    if (!handle) {
        fail(what);
        return;
    }
    expect_prop(handle, vpiType, vpiOperation, what);
    expect_prop(handle, vpiOpType, vpiConcatOp, what);
    iter = vpi_iterate(vpiOperand, handle);
    while (iter && count < 4) {
        vpiHandle operand = vpi_scan(iter);
        if (!operand) break;
        operands[count++] = operand;
    }
    if (count != 3) {
        fail(what);
        return;
    }
    check_part(operands[0], "desc", SIGNAL_PARENT, 3, 2, desc_bin, 1, what);
    check_part(operands[1], "asc", SIGNAL_PARENT, 1, 4, asc_bin, 1, what);
    check_part(operands[2], name, word_index, 1, 0, mem_bin, 1, what);
    expect_low_bits(handle, expected, what);
}

static void check_stage(int stage)
{
    const char *src_bin = stage == 1 ? "11110000" : "01110111";
    const char *asc_part = stage == 1 ? "0100" : "1000";
    const char *mem4_part = stage == 1 ? "001" : "110";
    const char *mem_hi = stage == 1 ? "0011"
        : stage == 2 ? "0011" : "xxxx";
    const char *mem_idx = stage == 1 ? "001"
        : stage == 2 ? "111" : "xxx";
    const char *desc_part = "01";
    const char *asc_bits = stage == 1 ? "1010" : "1100";
    const char *mem_low = stage == 1 ? "11"
        : stage == 2 ? "01" : "xx";
    const char *concat_bin = stage == 1 ? "01101011"
        : stage == 2 ? "01110001" : "011100xx";
    const char *desc_idx_part = stage == 1 ? "01"
        : stage == 2 ? "11" : "xx";
    const char *desc_bit = stage == 1 ? "1"
        : stage == 2 ? "0" : "x";
    const char *bitv_bin = stage == 1 ? "0" : "1";
    const char *sel_name = stage == 1 ? "mem[4]"
        : stage == 2 ? "mem[5]" : stage == 3 ? "mem[x]" : "mem[7]";
    int sel_index = stage == 1 ? 4 : stage == 2 ? 5
        : stage == 3 ? vpiUndefined : 7;
    const char *idx_bin = stage == 1 ? "0001"
        : stage == 2 ? "0010" : stage == 3 ? "xxxx" : "1010";
    const char *bit_bin = stage == 1 ? "0010"
        : stage == 2 ? "0011" : stage == 3 ? "xxxx" : "1000";
    int bit_value = stage == 1 ? 2 : stage == 2 ? 3
        : stage == 3 ? vpiUndefined : 8;

    /* The source relations keep their handles while values change. */
    for (unsigned i = 0; i < ASSIGNMENT_COUNT; i += 1) {
        vpiHandle stmt = assignments[i];
        if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment
            || vpi_handle(vpiLhs, stmt) != lhs_handles[i]
            || vpi_handle(vpiRhs, stmt) != rhs_handles[i]) {
            fail("assignment LHS/RHS handles changed");
            return;
        }
    }

    check_part(lhs_handles[0], "asc", SIGNAL_PARENT, 2, 5, asc_part, 1,
               "fixed ascending LHS select");
    check_signal(rhs_handles[0], "src", src_bin, "fixed ascending LHS RHS");

    check_part(lhs_handles[1], "mem[4]", 4, 3, 1, mem4_part, 1,
               "fixed array word LHS select");
    check_signal(rhs_handles[1], "src", src_bin, "fixed array word LHS RHS");

    check_part(lhs_handles[2], sel_name, sel_index, 7, 4, mem_hi, 1,
               "variable array word LHS select");
    check_signal(rhs_handles[2], "src", src_bin, "variable array word LHS RHS");

    check_indexed(lhs_handles[3], sel_name, sel_index, vpiPosIndexed,
                  idx_bin, 3, mem_idx, 1, "indexed array word LHS select");
    check_signal(rhs_handles[3], "src", src_bin, "indexed array word LHS RHS");

    check_concat(lhs_handles[4], sel_name, sel_index, desc_part, asc_bits,
                 mem_low, concat_bin, "mixed LHS concatenation");
    check_signal(rhs_handles[4], "src", src_bin, "mixed LHS RHS");

    check_signal(lhs_handles[5], "src", src_bin, "ascending RHS LHS");
    check_part(rhs_handles[5], "asc", SIGNAL_PARENT, 2, 5, asc_part, 0,
               "fixed ascending RHS select");

    check_signal(lhs_handles[6], "src", src_bin, "fixed array RHS LHS");
    check_part(rhs_handles[6], "mem[4]", 4, 3, 1, mem4_part, 0,
               "fixed array word RHS select");

    check_signal(lhs_handles[7], "src", src_bin, "variable array RHS LHS");
    check_part(rhs_handles[7], sel_name, sel_index, 7, 4, mem_hi, 0,
               "variable array word RHS select");

    check_signal(lhs_handles[8], "src", src_bin, "indexed array RHS LHS");
    check_indexed(rhs_handles[8], sel_name, sel_index, vpiPosIndexed,
                  idx_bin, 3, mem_idx, 0, "indexed array word RHS select");

    check_signal(lhs_handles[9], "src", src_bin, "mixed RHS LHS");
    check_concat(rhs_handles[9], sel_name, sel_index, desc_part, asc_bits,
                 mem_low, concat_bin, "mixed RHS concatenation");

    check_indexed(lhs_handles[10], "desc", SIGNAL_PARENT, vpiNegIndexed,
                  idx_bin, 2, desc_idx_part, 1, "indexed down LHS select");
    check_signal(rhs_handles[10], "src", src_bin, "indexed down LHS RHS");

    check_signal(lhs_handles[11], "src", src_bin, "indexed down RHS LHS");
    check_indexed(rhs_handles[11], "desc", SIGNAL_PARENT, vpiNegIndexed,
                  idx_bin, 2, desc_idx_part, 0, "indexed down RHS select");

    check_bit(lhs_handles[12], "desc", SIGNAL_PARENT, bit_value, bit_bin,
              desc_bit, "bit LHS select");
    check_signal(rhs_handles[12], "bitv", bitv_bin, "bit LHS RHS");

    check_signal(lhs_handles[13], "bitv", bitv_bin, "bit RHS LHS");
    check_bit(rhs_handles[13], "desc", SIGNAL_PARENT, bit_value, bit_bin,
              desc_bit, "bit RHS select");
}

static PLI_INT32 check_values(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle iter = vpi_iterate(vpiArgument, call);
    vpiHandle arg = iter ? vpi_scan(iter) : 0;
    s_vpi_value value;
    int stage;
    (void)user;

    if (iter) vpi_free_object(iter);
    if (!arg) {
        fail("missing stage argument");
        return 0;
    }
    value.format = vpiIntVal;
    vpi_get_value(arg, &value);
    stage = value.value.integer;
    if (stage < 1 || stage > 4) {
        fail("bad stage argument");
        return 0;
    }
    if (assignment_count != ASSIGNMENT_COUNT) {
        fail("statement tree does not expose fourteen source assignments");
        return 0;
    }
    check_stage(stage);
    ++check_count;
    return 0;
}

static PLI_INT32 before_run(p_cb_data cb)
{
    vpiHandle task = vpi_handle_by_name("top.run", 0);
    vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
    (void)cb;

    if (!task || !root) {
        fail("cannot resolve top.run task");
        return 0;
    }
    collect_assignments(root);
    if (assignment_count != ASSIGNMENT_COUNT) {
        fail("statement tree does not expose fourteen source assignments");
        return 0;
    }
    for (unsigned i = 0; i < ASSIGNMENT_COUNT; i += 1) {
        lhs_handles[i] = vpi_handle(vpiLhs, assignments[i]);
        rhs_handles[i] = vpi_handle(vpiRhs, assignments[i]);
        if (!lhs_handles[i] || !rhs_handles[i])
            fail("source assignment operand missing");
    }
    return 0;
}

static PLI_INT32 finish_check(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (check_count != 4) {
        vpi_printf("FAIL issue4292 checks=%u\n", check_count);
        failed = 1;
    }
    if (!failed)
        vpi_printf("issue4292 PASSED\n");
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
    tf.tfname = "$issue4292_check";
    tf.calltf = check_values;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4292_finish";
    tf.calltf = finish_check;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
