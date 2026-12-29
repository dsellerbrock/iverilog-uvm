#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiRefObj
#define vpiRefObj 608
#endif
#ifndef vpiActual
#define vpiActual 700
#endif

#define RUN_ASSIGNMENTS 12
#define REF_ASSIGNMENTS 2

static vpiHandle run_assignments[RUN_ASSIGNMENTS];
static vpiHandle run_lhs[RUN_ASSIGNMENTS];
static vpiHandle run_rhs[RUN_ASSIGNMENTS];
static vpiHandle ref_assignments[REF_ASSIGNMENTS];
static vpiHandle ref_lhs[REF_ASSIGNMENTS];
static vpiHandle ref_rhs[REF_ASSIGNMENTS];
static unsigned check_count;
static int failed;

/* Handles whose identity must survive receiver and selector changes. */
static vpiHandle outer_parent, fixed_parent, fixed_index;
static vpiHandle darr_parent, darr_index;
static vpiHandle q_parent, q_index;
static vpiHandle aa_parent, aa_index;
static vpiHandle pair_parent;
static vpiHandle actual_a;

static void fail(const char *message)
{
    if (!failed)
        vpi_printf("FAIL issue4293 %s\n", message);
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

static void expect_int(vpiHandle handle, int expected, const char *what)
{
    int actual;
    char buf[96];
    if (!read_int(handle, &actual)) {
        snprintf(buf, sizeof buf, "%s: expected %d, got <unavailable>",
                 what, expected);
        fail(buf);
        return;
    }
    if (actual != expected) {
        snprintf(buf, sizeof buf, "%s: expected %d, got %d",
                 what, expected, actual);
        fail(buf);
    }
}

static void expect_prop(vpiHandle handle, int property, int expected,
                        const char *what)
{
    int actual;
    char buf[96];
    if (!handle) {
        fail(what);
        return;
    }
    actual = vpi_get(property, handle);
    if (actual != expected) {
        snprintf(buf, sizeof buf, "%s: got property %d", what, actual);
        fail(buf);
    }
}

static void expect_name(vpiHandle handle, const char *expected,
                        const char *what)
{
    const char *actual;
    if (!handle) {
        fail(what);
        return;
    }
    actual = vpi_get_str(vpiName, handle);
    if (!actual || strcmp(actual, expected) != 0)
        fail_value(what, expected, actual);
}

static void expect_actual(vpiHandle handle, const char *full_name,
                          const char *what)
{
    vpiHandle actual;
    const char *name;
    if (!handle) {
        fail(what);
        return;
    }
    expect_prop(handle, vpiType, vpiRefObj, what);
    actual = vpi_handle(vpiActual, handle);
    name = actual ? vpi_get_str(vpiFullName, actual) : 0;
    if (!actual || !name || strcmp(name, full_name) != 0)
        fail_value(what, full_name, name);
}

static void check_same(vpiHandle *saved, vpiHandle current, const char *what)
{
    if (!current || *saved != current)
        fail(what);
}

static void expect_string_handle(vpiHandle handle, const char *expected,
                                 const char *what)
{
    s_vpi_value value;
    if (!handle) {
        fail(what);
        return;
    }
    value.format = vpiStringVal;
    vpi_get_value(handle, &value);
    if (value.format != vpiStringVal || !value.value.str
        || strcmp(value.value.str, expected) != 0)
        fail_value(what, expected,
                   value.format == vpiStringVal ? value.value.str : 0);
}

static void check_property_pair(vpiHandle lhs, vpiHandle rhs, int expected,
                                const char *name, const char *parent_name,
                                const char *value_what)
{
    expect_prop(lhs, vpiType, vpiMember, value_what);
    expect_prop(rhs, vpiType, vpiMember, value_what);
    expect_name(lhs, name, value_what);
    expect_name(rhs, name, value_what);
    expect_int(lhs, expected, value_what);
    expect_int(rhs, expected, value_what);
    expect_prop(lhs, vpiSize, 32, value_what);
    expect_prop(rhs, vpiSize, 32, value_what);
    expect_prop(lhs, vpiSigned, 1, value_what);
    expect_prop(rhs, vpiSigned, 1, value_what);
    expect_name(vpi_handle(vpiParent, lhs), parent_name, value_what);
}

static void check_stage1(void)
{
    vpiHandle parent;
    unsigned i;

    for (i = 0; i < RUN_ASSIGNMENTS; i += 1) {
        vpiHandle stmt = run_assignments[i];
        if (!stmt || vpi_get(vpiType, stmt) != vpiAssignment
            || vpi_handle(vpiLhs, stmt) != run_lhs[i]
            || vpi_handle(vpiRhs, stmt) != run_rhs[i])
            fail("statement LHS/RHS handles changed");
    }

    /* Nested property o.in.v. */
    check_property_pair(run_lhs[0], run_rhs[1], 0x99, "v", "in",
                        "nested property");
    parent = vpi_handle(vpiParent, run_lhs[0]);
    expect_prop(parent, vpiType, vpiMember, "nested property parent");
    expect_name(vpi_handle(vpiParent, parent), "o",
                "nested property receiver");
    outer_parent = parent;

    /* Fixed-array property o.f[idx]. */
    check_property_pair(run_lhs[2], run_rhs[3], 0x99, "f", "o",
                        "fixed property element");
    expect_prop(run_lhs[2], vpiIndex, 1, "fixed property index");
    expect_prop(run_rhs[3], vpiIndex, 1, "fixed property index");
    fixed_index = vpi_handle(vpiIndex, run_lhs[2]);
    expect_int(fixed_index, 1, "fixed property selector value");
    fixed_parent = vpi_handle(vpiParent, run_lhs[2]);

    /* Dynamic array element darr[idx]. */
    expect_prop(run_lhs[4], vpiType, vpiMemoryWord, "darray element");
    expect_prop(run_rhs[5], vpiType, vpiMemoryWord, "darray element");
    expect_int(run_lhs[4], 0x99, "darray LHS element");
    expect_int(run_rhs[5], 0x99, "darray RHS element");
    expect_prop(run_lhs[4], vpiSize, 32, "darray element size");
    expect_prop(run_lhs[4], vpiSigned, 1, "darray element signed");
    expect_name(run_lhs[4], "darr[1]", "darray element name");
    expect_name(run_rhs[5], "darr[1]", "darray element name");
    expect_name(vpi_handle(vpiParent, run_lhs[4]), "darr",
                "darray parent");
    expect_prop(run_lhs[4], vpiIndex, 1, "darray index");
    darr_index = vpi_handle(vpiIndex, run_lhs[4]);
    expect_int(darr_index, 1, "darray selector value");
    darr_parent = vpi_handle(vpiParent, run_lhs[4]);

    /* Queue element q[idx]. */
    expect_prop(run_lhs[6], vpiType, vpiMemoryWord, "queue element");
    expect_prop(run_rhs[7], vpiType, vpiMemoryWord, "queue element");
    expect_int(run_lhs[6], 0x99, "queue LHS element");
    expect_int(run_rhs[7], 0x99, "queue RHS element");
    expect_name(run_lhs[6], "q[1]", "queue element name");
    expect_name(vpi_handle(vpiParent, run_lhs[6]), "q", "queue parent");
    expect_prop(run_lhs[6], vpiIndex, 1, "queue index");
    q_index = vpi_handle(vpiIndex, run_lhs[6]);
    expect_int(q_index, 1, "queue selector value");
    q_parent = vpi_handle(vpiParent, run_lhs[6]);

    /* String-keyed associative array element aa[key]. */
    expect_prop(run_lhs[8], vpiType, vpiMemoryWord, "assoc element");
    expect_prop(run_rhs[9], vpiType, vpiMemoryWord, "assoc element");
    expect_int(run_lhs[8], 0x99, "assoc LHS element");
    expect_int(run_rhs[9], 0x99, "assoc RHS element");
    expect_name(run_lhs[8], "a", "assoc element name");
    expect_name(vpi_handle(vpiParent, run_lhs[8]), "aa", "assoc parent");
    aa_index = vpi_handle(vpiIndex, run_lhs[8]);
    expect_string_handle(aa_index, "a", "assoc selector value");
    aa_parent = vpi_handle(vpiParent, run_lhs[8]);

    /* Struct property pair.y. */
    check_property_pair(run_lhs[10], run_rhs[11], 0x99, "y", "pair",
                        "struct property");
    pair_parent = vpi_handle(vpiParent, run_lhs[10]);
}

static void check_stage2(void)
{
    vpiHandle parent;

    /* Nested property now follows o2.in.v. */
    check_property_pair(run_lhs[0], run_rhs[1], 0x22, "v", "in",
                        "nested property new receiver");
    parent = vpi_handle(vpiParent, run_lhs[0]);
    check_same(&outer_parent, parent, "nested property parent changed");
    expect_name(vpi_handle(vpiParent, parent), "o",
                "nested property new receiver name");

    /* Fixed property follows o2.f[2]. */
    check_property_pair(run_lhs[2], run_rhs[3], 0x43, "f", "o",
                        "fixed property new receiver/index");
    expect_prop(run_lhs[2], vpiIndex, 2, "fixed property new index");
    check_same(&fixed_parent, vpi_handle(vpiParent, run_lhs[2]),
               "fixed property parent changed");
    check_same(&fixed_index, vpi_handle(vpiIndex, run_lhs[2]),
               "fixed property selector changed");
    expect_int(fixed_index, 2, "fixed property selector new value");

    /* Dynamic array follows darr[2]. */
    expect_int(run_lhs[4], 0x53, "darray LHS new element");
    expect_int(run_rhs[5], 0x53, "darray RHS new element");
    expect_name(run_lhs[4], "darr[2]", "darray new element name");
    expect_prop(run_lhs[4], vpiIndex, 2, "darray new index");
    check_same(&darr_parent, vpi_handle(vpiParent, run_lhs[4]),
               "darray parent changed");
    check_same(&darr_index, vpi_handle(vpiIndex, run_lhs[4]),
               "darray selector changed");
    expect_int(darr_index, 2, "darray selector new value");

    /* Queue follows q[2]. */
    expect_int(run_lhs[6], 0x63, "queue LHS new element");
    expect_int(run_rhs[7], 0x63, "queue RHS new element");
    expect_name(run_lhs[6], "q[2]", "queue new element name");
    expect_prop(run_lhs[6], vpiIndex, 2, "queue new index");
    check_same(&q_parent, vpi_handle(vpiParent, run_lhs[6]),
               "queue parent changed");
    check_same(&q_index, vpi_handle(vpiIndex, run_lhs[6]),
               "queue selector changed");
    expect_int(q_index, 2, "queue selector new value");

    /* Associative element follows key "b". */
    expect_int(run_lhs[8], 0x72, "assoc LHS new element");
    expect_int(run_rhs[9], 0x72, "assoc RHS new element");
    expect_name(run_lhs[8], "b", "assoc new element name");
    check_same(&aa_parent, vpi_handle(vpiParent, run_lhs[8]),
               "assoc parent changed");
    check_same(&aa_index, vpi_handle(vpiIndex, run_lhs[8]),
               "assoc selector changed");
    expect_string_handle(aa_index, "b", "assoc selector new value");

    /* Struct property follows pair2.y. */
    check_property_pair(run_lhs[10], run_rhs[11], 0x82, "y", "pair",
                        "struct property new value");
    check_same(&pair_parent, vpi_handle(vpiParent, run_lhs[10]),
               "struct property parent changed");
}

static void check_ref_stage(int stage)
{
    int expected = stage == 3 ? 0x1111 : 0x2222;
    const char *actual_name = stage == 3 ? "top.a" : "top.b";

    if (vpi_handle(vpiLhs, ref_assignments[0]) != ref_lhs[0]
        || vpi_handle(vpiRhs, ref_assignments[1]) != ref_rhs[1])
        fail("ref handles changed");
    expect_actual(ref_lhs[0], actual_name, "ref formal LHS actual");
    expect_actual(ref_rhs[1], actual_name, "ref formal RHS actual");
    expect_name(ref_lhs[0], "r", "ref formal LHS name");
    expect_name(ref_rhs[1], "r", "ref formal RHS name");
    expect_int(ref_lhs[0], expected, "ref formal LHS value");
    expect_int(ref_rhs[1], expected, "ref formal RHS value");
    expect_prop(ref_lhs[0], vpiSize, 32, "ref formal size");
    if (stage == 3) {
        actual_a = vpi_handle(vpiActual, ref_lhs[0]);
        if (!actual_a) fail("missing ref actual a");
    } else {
        vpiHandle actual_b = vpi_handle(vpiActual, ref_lhs[0]);
        if (!actual_b || actual_b == actual_a)
            fail("ref actual did not follow new binding");
        if (vpi_handle(vpiActual, ref_rhs[1]) != actual_b)
            fail("ref LHS/RHS actual disagree");
    }
}

static void check_stage(int stage)
{
    if (stage == 1) {
        check_stage1();
    } else if (stage == 2) {
        check_stage2();
    } else if (stage == 3 || stage == 4) {
        check_ref_stage(stage);
    } else {
        fail("bad stage");
    }
}

static PLI_INT32 check_values(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    vpiHandle call = vpi_handle(vpiSysTfCall, 0);
    vpiHandle iter = vpi_iterate(vpiArgument, call);
    vpiHandle arg = iter ? vpi_scan(iter) : 0;
    int stage;
    (void)user;
    if (iter) vpi_free_object(iter);
    if (!arg || !read_int(arg, &stage)) {
        fail("missing stage argument");
        return 0;
    }
    check_stage(stage);
    ++check_count;
    return 0;
}

static void collect_scope(const char *name, vpiHandle *assignments,
                          unsigned expected, vpiHandle *lhs, vpiHandle *rhs,
                          const char *what)
{
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
    vpiHandle root = scope ? vpi_handle(vpiStmt, scope) : 0;
    unsigned count = 0;
    unsigned i;
    if (!scope || !root) {
        fail(what);
        return;
    }
    collect_assignments(root, assignments, &count, expected);
    if (count != expected) {
        fail(what);
        return;
    }
    for (i = 0; i < expected; i += 1) {
        vpiHandle stmt = assignments[i];
        lhs[i] = vpi_handle(vpiLhs, stmt);
        rhs[i] = vpi_handle(vpiRhs, stmt);
        if (!lhs[i] || !rhs[i]) {
            fail("source assignment operand missing");
            return;
        }
    }
}

static PLI_INT32 before_run(p_cb_data cb)
{
    (void)cb;
    collect_scope("top.run", run_assignments, RUN_ASSIGNMENTS,
                  run_lhs, run_rhs, "top.run assignments");
    collect_scope("top.run_ref", ref_assignments, REF_ASSIGNMENTS,
                  ref_lhs, ref_rhs, "top.run_ref assignments");
    return 0;
}

static PLI_INT32 finish_check(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (check_count != 4) {
        vpi_printf("FAIL issue4293 checks=%u\n", check_count);
        failed = 1;
    }
    if (!failed)
        vpi_printf("issue4293 PASSED\n");
    return 0;
}

static void register_probe(void)
{
    static int registered;
    s_cb_data cb = { 0 };
    s_vpi_systf_data tf = { 0 };

    if (registered) return;
    registered = 1;

    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = before_run;
    vpi_register_cb(&cb);

    tf.type = vpiSysTask;
    tf.tfname = "$issue4293_check";
    tf.calltf = check_values;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4293_finish";
    tf.calltf = finish_check;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
