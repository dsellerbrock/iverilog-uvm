#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

#define MAX_ALIASES 8u

static unsigned check_count;
static unsigned metadata_ok;
static int failed;

static void fail(const char *message)
{
    if (!failed)
        vpi_printf("FAIL issue4355 %s\n", message);
    failed = 1;
}

static const char *name_of(vpiHandle handle)
{
    const char *name = handle ? vpi_get_str(vpiName, handle) : 0;
    return name ? name : "<null>";
}

static int signal_name_is(vpiHandle handle, const char *expected)
{
    const char *name = handle ? vpi_get_str(vpiName, handle) : 0;
    return name && strcmp(name, expected) == 0;
}

static unsigned collect_aliases(vpiHandle scope, vpiHandle *out, unsigned cap)
{
    vpiHandle iter = vpi_iterate(vpiAliasStmt, scope);
    vpiHandle item;
    unsigned count = 0;

    while (iter && (item = vpi_scan(iter))) {
        if (out && count < cap)
            out[count] = item;
        ++count;
    }
    return count;
}

static void check_alias(vpiHandle alias, const char *lhs, const char *rhs,
                        vpiHandle ref_scope, vpiHandle module,
                        const char *file_part, int want_line)
{
    vpiHandle lhs_handle;
    vpiHandle rhs_handle;
    const char *file;

    if (!alias) {
        fail("missing alias statement handle");
        return;
    }
    if (vpi_get(vpiType, alias) != vpiAliasStmt) {
        fail("alias handle has wrong type");
        return;
    }
    lhs_handle = vpi_handle(vpiLhs, alias);
    rhs_handle = vpi_handle(vpiRhs, alias);
    if (!signal_name_is(lhs_handle, lhs) || strcmp(name_of(lhs_handle), lhs) != 0) {
        char msg[128];
        snprintf(msg, sizeof msg, "lhs expected %s, got %s", lhs,
                 name_of(lhs_handle));
        fail(msg);
    }
    if (!signal_name_is(rhs_handle, rhs)) {
        char msg[128];
        snprintf(msg, sizeof msg, "rhs expected %s, got %s", rhs,
                 name_of(rhs_handle));
        fail(msg);
    }
    if (!lhs_handle || !rhs_handle
        || vpi_get(vpiType, lhs_handle) != vpiNet
        || vpi_get(vpiType, rhs_handle) != vpiNet)
        fail("alias operands are not net handles");
    if (vpi_handle(vpiScope, alias) != ref_scope
        || vpi_handle(vpiParent, alias) != ref_scope
        || vpi_handle(vpiModule, alias) != module)
        fail("alias scope/module links are wrong");
    file = vpi_get_str(vpiFile, alias);
    if (!file || !strstr(file, file_part)) {
        char msg[160];
        snprintf(msg, sizeof msg, "alias file expected %s, got %s", file_part,
                 file ? file : "<null>");
        fail(msg);
    }
    if (want_line > 0 ? vpi_get(vpiLineNo, alias) != want_line
                      : vpi_get(vpiLineNo, alias) <= 0) {
        char msg[96];
        snprintf(msg, sizeof msg, "alias line unexpected: %d",
                 vpi_get(vpiLineNo, alias));
        fail(msg);
    }
}

static void check_metadata(void)
{
    vpiHandle top = vpi_handle_by_name("top", 0);
    vpiHandle aliases[MAX_ALIASES];
    vpiHandle rhs_f = 0;
    vpiHandle primitive;
    vpiHandle iter;
    unsigned count;
    unsigned seen_a = 0, seen_g = 0, seen_chain = 0;
    unsigned chain_lhs_c = 0, chain_lhs_d = 0, chain_lhs_e = 0;
    unsigned i;

    metadata_ok = 0;
    if (!top || vpi_get(vpiType, top) != vpiModule) {
        fail("cannot find top module");
        return;
    }
    count = collect_aliases(top, aliases, MAX_ALIASES);
    if (count != 6) {
        char msg[96];
        snprintf(msg, sizeof msg, "top alias count expected 6, got %u", count);
        fail(msg);
        return;
    }
    for (i = 0; i < count; i += 1) {
        vpiHandle alias = aliases[i];
        vpiHandle lhs = vpi_handle(vpiLhs, alias);
        vpiHandle rhs = vpi_handle(vpiRhs, alias);
        if (signal_name_is(lhs, "a")) {
            seen_a += 1;
            check_alias(alias, "a", "b", top, top,
                        "issue4355_vpi_alias_stmt.sv", 0);
        } else if (signal_name_is(rhs, "f")) {
            seen_chain += 1;
            if (signal_name_is(lhs, "c")) chain_lhs_c += 1;
            else if (signal_name_is(lhs, "d")) chain_lhs_d += 1;
            else if (signal_name_is(lhs, "e")) chain_lhs_e += 1;
            else fail("unexpected chain LHS operand");
            if (!rhs_f) rhs_f = rhs;
            else if (rhs_f != rhs) fail("chain aliases do not share RHS handle");
            check_alias(alias, name_of(lhs), "f", top, top,
                        "issue4355_vpi_alias_stmt.sv", 0);
        } else if (signal_name_is(lhs, "g")) {
            seen_g += 1;
            check_alias(alias, "g", "h", top, top, "alias_remap.sv", 123);
        } else if (signal_name_is(lhs, "da")) {
            check_alias(alias, "da", "db", top, top,
                        "issue4355_vpi_alias_stmt.sv", 0);
        } else {
            fail("unexpected alias statement in top");
        }
    }
    if (seen_a != 1 || seen_g != 1 || seen_chain != 3
        || !chain_lhs_c || !chain_lhs_d || !chain_lhs_e)
        fail("alias chain operands are incomplete");

    {
        vpiHandle free_scope = vpi_handle_by_name("top.u_free", 0);
        if (!free_scope || vpi_get(vpiType, free_scope) != vpiModule)
            fail("cannot find alias-free module instance");
        else if (vpi_iterate(vpiAliasStmt, free_scope) != 0)
            fail("alias-free scope exposes alias statements");
    }

    {
        vpiHandle gen_aliases[2] = { 0, 0 };
        vpiHandle gen_rhs[2] = { 0, 0 };
        for (i = 0; i < 2; i += 1) {
            char path[64];
            vpiHandle gen_scope;
            snprintf(path, sizeof path, "top.gen[%u]", i);
            gen_scope = vpi_handle_by_name(path, 0);
            if (!gen_scope || vpi_get(vpiType, gen_scope) != vpiGenScope) {
                fail("cannot find generated scope");
                continue;
            }
            if (collect_aliases(gen_scope, gen_aliases + i, 1) != 1) {
                fail("generated scope alias count is not one");
                continue;
            }
            check_alias(gen_aliases[i], "p", "q", gen_scope, top,
                        "issue4355_vpi_alias_stmt.sv", 0);
            gen_rhs[i] = vpi_handle(vpiRhs, gen_aliases[i]);
        }
        if (gen_aliases[0] && gen_aliases[1]
            && (gen_aliases[0] == gen_aliases[1] || gen_rhs[0] == gen_rhs[1]))
            fail("generated alias occurrences are not separate handles");
    }

    iter = vpi_iterate(vpiPrimitive, top);
    count = 0;
    primitive = 0;
    while (iter) {
        vpiHandle item = vpi_scan(iter);
        if (!item) break;
        count += 1;
        primitive = item;
    }
    if (count != 1) {
        char msg[96];
        snprintf(msg, sizeof msg, "top primitive count expected 1, got %u", count);
        fail(msg);
    } else {
        const char *pname = vpi_get_str(vpiName, primitive);
        if (!pname || strcmp(pname, "t1") != 0) {
            char msg[128];
            snprintf(msg, sizeof msg, "named tran expected t1, got %s",
                     pname ? pname : "<null>");
            fail(msg);
        }
        if (vpi_handle(vpiScope, primitive) != top)
            fail("named tran is not in its declaring scope");
    }

    metadata_ok = !failed;
}

static PLI_INT32 check_values(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (!metadata_ok)
        fail("alias metadata check did not run");
    check_count += 1;
    return 0;
}

static PLI_INT32 finish_check(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
    (void)user;
    if (check_count != 1) {
        char msg[96];
        snprintf(msg, sizeof msg, "check count expected 1, got %u", check_count);
        fail(msg);
    }
    if (!failed)
        vpi_printf("issue4355 PASSED\n");
    return 0;
}

static PLI_INT32 before_sim(p_cb_data cb)
{
    (void)cb;
    check_metadata();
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
    cb.cb_rtn = before_sim;
    vpi_register_cb(&cb);

    tf.type = vpiSysTask;
    tf.tfname = "$issue4355_check";
    tf.calltf = check_values;
    vpi_register_systf(&tf);
    tf.tfname = "$issue4355_finish";
    tf.calltf = finish_check;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
