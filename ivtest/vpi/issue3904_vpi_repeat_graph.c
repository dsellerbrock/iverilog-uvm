/*
 * #3904 (IEEE 1800-2017 37.52 / 1800-2023 37.54): sequence repetition and
 * first_match must stay queryable through the VPI property expression
 * graph. The design asserts each form with inputs held true, so the only
 * output is this probe's report plus the run-time completion marker.
 */
#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void fail(const char *what, const char *fmt, long got, long want)
{
    vpi_printf("FAIL %s: %s got %ld, expected %ld\n", what, fmt, got, want);
    failures++;
}

static void failstr(const char *what, const char *msg)
{
    vpi_printf("FAIL %s: %s\n", what, msg);
    failures++;
}

/* The assertion instance declared as LABEL in top. */
static vpiHandle find_assertion(const char *label)
{
    vpiHandle top = vpi_handle_by_name("top", 0);
    vpiHandle it = top ? vpi_iterate(vpiAssertion, top) : 0;
    vpiHandle obj;
    if (!it) return 0;
    while ((obj = vpi_scan(it)) != 0) {
        const char *nm = vpi_get_str(vpiName, obj);
        if (nm && strcmp(nm, label) == 0) return obj;
    }
    return 0;
}

/* The vpiSequenceOp graph container of an assertion (0 when absent). */
static vpiHandle find_graph(vpiHandle as, const char *what)
{
    vpiHandle graph = vpi_handle(vpiPropertyGraph, as);
    if (!graph) {
        failstr(what, "no property graph");
        return 0;
    }
    if (vpi_get(vpiOpType, graph) != vpiSequenceOp)
        failstr(what, "graph root is not a vpiSequenceOp container");
    return graph;
}

static int count_operands(vpiHandle node)
{
    vpiHandle it = vpi_iterate(vpiOperand, node);
    int n = 0;
    vpiHandle obj;
    if (!it) return -1;
    while ((obj = vpi_scan(it)) != 0) n++;
    return n;
}

/* Operands of NODE, each item's leaf text into TEXT[] (up to 8 items). */
static int operand_texts(vpiHandle node, char texts[8][64])
{
    vpiHandle it = vpi_iterate(vpiOperand, node);
    int n = 0;
    vpiHandle obj;
    if (!it) return 0;
    while ((obj = vpi_scan(it)) != 0 && n < 8) {
        const char *t = vpi_get_str(vpiDecompile, obj);
        strcpy(texts[n], t ? t : "");
        n++;
    }
    return n;
}

/* LABEL's graph root must hold exactly one operator of OPTYPE with the
   given bounds (checked only when CHECK_BOUNDS) and operand leaf texts. */
static void check_op(const char *label, int optype, long lo, long hi,
                     int check_bounds, const char *texts[], int ntexts)
{
    char got[8][64];
    vpiHandle as = find_assertion(label);
    if (!as) { failstr(label, "no assertion handle"); return; }
    vpiHandle graph = find_graph(as, label);
    if (!graph) return;
    if (count_operands(graph) != 1) {
        failstr(label, "graph must hold exactly one top-level operator");
        return;
    }
    vpiHandle it = vpi_iterate(vpiOperand, graph);
    vpiHandle op = vpi_scan(it);
    if (vpi_get(vpiOpType, op) != optype) {
        fail(label, "op type", vpi_get(vpiOpType, op), optype);
        return;
    }
    if (check_bounds) {
        long g = (long)vpi_get(vpiRepeatLo, op);
        if (g != lo) fail(label, "repeat lo", g, lo);
        g = (long)vpi_get(vpiRepeatHi, op);
        if (g != hi) fail(label, "repeat hi", g, hi);
    }
    int n = operand_texts(op, got);
    if (n != ntexts) {
        fail(label, "operand count", n, ntexts);
        return;
    }
    for (int i = 0; i < ntexts; i++)
        if (strcmp(got[i], texts[i]) != 0) {
            vpi_printf("FAIL %s: operand %d text '%s', expected '%s'\n",
                       label, i, got[i], texts[i]);
            failures++;
        }
}

static void check_ab(const char *label, int optype, long lo, long hi)
{
    static const char *ab[2] = {"a", "b"};
    check_op(label, optype, lo, hi, 1, ab, 2);
}

static PLI_INT32 probe_calltf(PLI_BYTE8 *user_data)
{
    static const char *a_only[1] = {"a"};
    (void)user_data;

    /* a[*2] is ONE repetition operator over ONE operand -- never two
       plain steps (that would be `a ##1 a', checked by c_seq below). */
    check_op("c_rep", vpiConsecutiveRepeatOp, 2, 2, 1, a_only, 1);
    check_op("c_rng", vpiConsecutiveRepeatOp, 2, 3, 1, a_only, 1);
    /* (a ##1 b)[*2]: the repeated group stays grouped -- two operands
       in order under the operator. */
    check_ab("c_grp", vpiConsecutiveRepeatOp, 2, 2);
    /* Nonconsecutive repetition uses the generic repetition op. */
    check_op("c_nc", vpiRepeatOp, 2, 2, 1, a_only, 1);
    /* The procedural expect is registered with a generated assertion name. */
    {
        vpiHandle top = vpi_handle_by_name("top", 0);
        vpiHandle it = top ? vpi_iterate(vpiAssertion, top) : 0;
        vpiHandle obj;
        int found = 0;
        while (it && (obj = vpi_scan(it)) != 0) {
            const char *name = vpi_get_str(vpiName, obj);
            if (name && strncmp(name, "assert_L", 8) == 0) {
                char saved[128];
                snprintf(saved, sizeof saved, "%s", name);
                check_op(saved, vpiConsecutiveRepeatOp, 2, 2, 1, a_only, 1);
                found++;
            }
        }
        if (found != 1) failstr("expect", "expected one procedural expect");
    }
    /* first_match(a ##1 b) ##0 b: the first_match node is followed by
       the trailing step, both operands of it nested and in order. */
    {
        vpiHandle as = find_assertion("c_fm");
        if (!as) {
            failstr("c_fm", "no assertion handle");
        } else {
            vpiHandle graph = find_graph(as, "c_fm");
            if (graph && count_operands(graph) == 2) {
                vpiHandle it = vpi_iterate(vpiOperand, graph);
                vpiHandle op = vpi_scan(it);
                if (vpi_get(vpiOpType, op) != vpiFirstMatchOp)
                    fail("c_fm", "op type",
                         vpi_get(vpiOpType, op), vpiFirstMatchOp);
                char got[8][64];
                int n = operand_texts(op, got);
                if (n != 2 || strcmp(got[0], "a") != 0
                    || strcmp(got[1], "b") != 0)
                    failstr("c_fm",
                            "first_match operands must be 'a' then 'b'");
                vpiHandle tail = vpi_scan(it);
                const char *t = tail
                    ? vpi_get_str(vpiDecompile, tail) : 0;
                if (!t || strcmp(t, "b") != 0)
                    failstr("c_fm", "suffix operand must be 'b'");
            } else
                failstr("c_fm", "graph must hold the operator and its "
                        "suffix operand");
        }
    }

    /* a[->2] ##1 b: the goto operator is followed by a plain operand. */
    {
        vpiHandle as = find_assertion("c_got");
        if (!as) {
            failstr("c_got", "no assertion handle");
        } else {
            vpiHandle graph = find_graph(as, "c_got");
            if (graph && count_operands(graph) == 2) {
                vpiHandle it = vpi_iterate(vpiOperand, graph);
                vpiHandle op = vpi_scan(it);
                if (vpi_get(vpiOpType, op) != vpiGotoRepeatOp)
                    fail("c_got", "op type",
                         vpi_get(vpiOpType, op), vpiGotoRepeatOp);
                else if ((long)vpi_get(vpiRepeatLo, op) != 2
                         || (long)vpi_get(vpiRepeatHi, op) != 2) {
                    fail("c_got", "repeat bounds",
                         (long)vpi_get(vpiRepeatHi, op), 2);
                }
                vpiHandle tail = vpi_scan(it);
                const char *t = tail
                    ? vpi_get_str(vpiDecompile, tail) : 0;
                if (!t || strcmp(t, "b") != 0)
                    failstr("c_got", "suffix operand must be 'b'");
            } else
                failstr("c_got", "graph must hold the operator and its "
                        "suffix operand");
        }
    }

    /* a ##1 a: plain steps, NO operator -- the negative control that
       distinguishes it from a[*2]. */
    {
        vpiHandle as = find_assertion("c_seq");
        if (!as) {
            failstr("c_seq", "no assertion handle");
        } else {
            vpiHandle graph = find_graph(as, "c_seq");
            if (graph && count_operands(graph) == 2) {
                vpiHandle it = vpi_iterate(vpiOperand, graph);
                vpiHandle obj;
                while ((obj = vpi_scan(it)) != 0) {
                    if (vpi_get(vpiOpType, obj) != vpiUndefined)
                        failstr("c_seq",
                                "plain steps carry no operator type");
                }
            } else
                failstr("c_seq", "graph must hold both plain steps");
        }
    }

    vpi_printf(failures ? "FAILED\n" : "PASSED\n");
    return 0;
}

static void register_probe(void)
{
    s_vpi_systf_data data = {0};
    data.type = vpiSysTask;
    data.tfname = "$probe_repeat_graph";
    data.calltf = probe_calltf;
    vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
