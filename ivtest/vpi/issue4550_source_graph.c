/*
 * #4550 (IEEE 1800-2017 37.52 / 1800-2023 37.54): check the preserved
 * source property expression graph through the public VPI API: standard
 * vpiOpType values and operand layout (including repetition bounds).
 */
#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void fail(const char *label, const char *msg)
{
    vpi_printf("FAIL %s: %s\n", label, msg);
    failures++;
}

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

static vpiHandle get_graph(const char *label)
{
    vpiHandle as = find_assertion(label);
    vpiHandle g;
    if (!as) {
        vpi_printf("FAIL %s: no assertion handle\n", label);
        failures++;
        return 0;
    }
    g = vpi_handle(vpiSourceGraph, as);
    if (!g) {
        vpi_printf("FAIL %s: no source graph\n", label);
        failures++;
    }
    return g;
}

static int get_operands(vpiHandle node, vpiHandle ops[8])
{
    vpiHandle it = vpi_iterate(vpiOperand, node);
    vpiHandle obj;
    int n = 0;
    while (it && (obj = vpi_scan(it)) != 0) {
        if (n < 8) ops[n] = obj;
        n++;
    }
    return n;
}

static void check_op(const char *label, vpiHandle node, int want_op,
                     int want_n)
{
    int got_op = (int)vpi_get(vpiOpType, node);
    vpiHandle ops[8];
    int n;
    if (got_op != want_op) {
        vpi_printf("FAIL %s: op type %d, expected %d\n",
                   label, got_op, want_op);
        failures++;
    }
    n = get_operands(node, ops);
    if (n != want_n) {
        vpi_printf("FAIL %s: operand count %d, expected %d\n",
                   label, n, want_n);
        failures++;
    }
}

static void check_leaf(const char *label, vpiHandle node, const char *want)
{
    const char *text = vpi_get_str(vpiDecompile, node);
    if (!text || strcmp(text, want) != 0) {
        vpi_printf("FAIL %s: leaf text [%s], expected [%s]\n",
                   label, text ? text : "(null)", want);
        failures++;
    }
}

static long bound_value(vpiHandle node)
{
    s_vpi_value v;
    if (vpi_get(vpiConstType, node) == vpiUnboundedConst)
        return -1;
    v.format = vpiIntVal;
    vpi_get_value(node, &v);
    return (long)v.value.integer;
}

static void check_delay(const char *label, vpiHandle node, long lo, long hi,
                        const char *ltext, const char *rtext)
{
    vpiHandle ops[8];
    int n = get_operands(node, ops);
    int want_n = (lo == hi ? 3 : 4);
    if ((int)vpi_get(vpiOpType, node) != vpiCycleDelayOp) {
        vpi_printf("FAIL %s: expected vpiCycleDelayOp\n", label);
        failures++;
        return;
    }
    if (n != want_n) {
        vpi_printf("FAIL %s: delay operand count %d, expected %d\n",
                   label, n, want_n);
        failures++;
        return;
    }
    check_leaf(label, ops[0], ltext);
    check_leaf(label, ops[1], rtext);
    if (bound_value(ops[2]) != lo) {
        vpi_printf("FAIL %s: delay lo %ld, expected %ld\n",
                   label, bound_value(ops[2]), lo);
        failures++;
    }
    if (lo != hi && bound_value(ops[3]) != hi) {
        vpi_printf("FAIL %s: delay hi %ld, expected %ld\n",
                   label, bound_value(ops[3]), hi);
        failures++;
    }
}

static void check_binary(const char *label, const char *name, int want_op)
{
    vpiHandle g = get_graph(name);
    if (g) check_op(label, g, want_op, 2);
}

static void check_binary_delays(const char *label, const char *name,
                                int want_op, long lo1, const char *l1,
                                const char *r1, long lo2, const char *l2,
                                const char *r2)
{
    vpiHandle g = get_graph(name);
    vpiHandle ops[8];
    if (!g) return;
    check_op(label, g, want_op, 2);
    if (get_operands(g, ops) < 2) return;
    check_delay(label, ops[0], lo1, lo1, l1, r1);
    check_delay(label, ops[1], lo2, lo2, l2, r2);
}

static void check_strong(const char *label, vpiHandle node, int want)
{
    int got = (int)vpi_get(vpiOpStrong, node);
    if (got != want) {
        vpi_printf("FAIL %s: strong flag %d, expected %d\n",
                   label, got, want);
        failures++;
    }
}

static void check_repeat(const char *label, const char *name, int want_op)
{
    vpiHandle g = get_graph(name);
    vpiHandle ops[8];
    int n;
    if (!g) return;
    check_op(label, g, want_op, 2);
    n = get_operands(g, ops);
    if (n < 2) return;
    check_leaf(label, ops[0], "a");
    if (vpi_get(vpiConstType, ops[1]) == vpiUndefined) {
        fail(label, "repetition bound is not a constant operand");
        return;
    }
    if (bound_value(ops[1]) != 2) {
        vpi_printf("FAIL %s: repeat bound %ld, expected 2\n",
                   label, bound_value(ops[1]));
        failures++;
    }
}

static PLI_INT32 probe_calltf(p_cb_data user_data)
{
    (void)user_data;

    check_binary_delays("ap_ov", "ap_ov", vpiOverlapImplyOp,
                        2, "a", "b", 3, "c", "d");
    check_binary_delays("ap_nov", "ap_nov", vpiNonOverlapImplyOp,
                        2, "a", "b", 3, "c", "d");
    check_binary("ap_follow_ov", "ap_follow_ov", vpiOverlapFollowedByOp);
    check_binary("ap_follow_nov", "ap_follow_nov",
                 vpiNonOverlapFollowedByOp);
    check_binary_delays("ap_and", "ap_and", vpiCompAndOp,
                        1, "a", "b", 1, "c", "d");
    check_binary_delays("ap_intersect", "ap_intersect", vpiIntersectOp,
                        1, "a", "b", 1, "c", "d");
    check_binary_delays("ap_within", "ap_within", vpiWithinOp,
                        1, "a", "b", 2, "c", "d");

    {
        vpiHandle g = get_graph("ap_throughout");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_throughout", g, vpiThroughoutOp, 2);
            if (get_operands(g, ops) >= 2) {
                check_leaf("ap_throughout", ops[0], "a");
                check_delay("ap_throughout", ops[1], 1, 1, "b", "c");
            }
        }
    }
    {
        vpiHandle g = get_graph("ap_until");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_until", g, vpiUntilOp, 2);
            check_strong("ap_until", g, 0);
            if (get_operands(g, ops) >= 2) {
                check_leaf("ap_until", ops[0], "a");
                check_leaf("ap_until", ops[1], "b");
            }
        }
    }
    {
        vpiHandle g = get_graph("ap_s_until");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_s_until", g, vpiUntilOp, 2);
            check_strong("ap_s_until", g, 1);
            if (get_operands(g, ops) >= 2) {
                check_leaf("ap_s_until", ops[0], "a");
                check_leaf("ap_s_until", ops[1], "b");
            }
        }
    }
    {
        vpiHandle g = get_graph("ap_s_until_with");
        vpiHandle g2 = get_graph("ap_until_with");
        if (g) {
            check_op("ap_s_until_with", g, vpiUntilWithOp, 2);
            check_strong("ap_s_until_with", g, 1);
        }
        if (g2) {
            check_op("ap_until_with", g2, vpiUntilWithOp, 2);
            check_strong("ap_until_with", g2, 0);
        }
    }
    {
        vpiHandle g = get_graph("ap_nested");
        vpiHandle g2 = get_graph("ap_nested2");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_nested", g, vpiOverlapImplyOp, 2);
            if (get_operands(g, ops) >= 2) {
                check_leaf("ap_nested.left", ops[0], "a");
                check_op("ap_nested.right", ops[1],
                         vpiNonOverlapImplyOp, 2);
                if (get_operands(ops[1], ops) >= 2) {
                    check_leaf("ap_nested.b", ops[0], "b");
                    check_leaf("ap_nested.c", ops[1], "c");
                }
            }
        }
        if (g2) {
            check_op("ap_nested2", g2, vpiNonOverlapImplyOp, 2);
            if (get_operands(g2, ops) >= 2) {
                check_leaf("ap_nested2.left", ops[0], "a");
                check_op("ap_nested2.right", ops[1],
                         vpiOverlapImplyOp, 2);
                if (get_operands(ops[1], ops) >= 2) {
                    check_leaf("ap_nested2.b", ops[0], "b");
                    check_leaf("ap_nested2.c", ops[1], "c");
                }
            }
        }
    }
    {
        const char *names[2] = { "ap_se", "ap_se_nov" };
        int outer[2] = { vpiOverlapImplyOp, vpiNonOverlapImplyOp };
        int i;
        for (i = 0; i < 2; i++) {
            vpiHandle g = get_graph(names[i]);
            vpiHandle ops[8];
            if (!g) continue;
            check_op(names[i], g, outer[i], 2);
            if (get_operands(g, ops) >= 2) {
                check_leaf(names[i], ops[0], "a");
                check_op(names[i], ops[1], vpiEventuallyOp, 1);
                check_strong(names[i], ops[1], 1);
                if (get_operands(ops[1], ops) >= 1)
                    check_leaf(names[i], ops[0], "b");
            }
        }
    }
    {
        vpiHandle g = get_graph("ap_prop_follow");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_prop_follow", g, vpiOverlapFollowedByOp, 2);
            if (get_operands(g, ops) >= 2) {
                check_delay("ap_prop_follow.left", ops[0], 1, 1, "a", "b");
                check_op("ap_prop_follow.right", ops[1],
                         vpiOverlapImplyOp, 2);
                if (get_operands(ops[1], ops) >= 2) {
                    check_leaf("ap_prop_follow.c", ops[0], "c");
                    check_leaf("ap_prop_follow.d", ops[1], "d");
                }
            }
        }
    }
    check_repeat("ap_goto", "ap_goto", vpiGotoRepeatOp);
    check_repeat("ap_nc", "ap_nc", vpiRepeatOp);

    {
        vpiHandle g = get_graph("ap_named");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_named", g, vpiCycleDelayOp, 3);
            if (get_operands(g, ops) >= 3) {
                check_op("ap_named.or", ops[0], vpiCompOrOp, 2);
                check_leaf("ap_named.right", ops[1], "c");
                if (bound_value(ops[2]) != 2) {
                    fail("ap_named", "delay bound is not 2");
                }
            }
        }
    }
    {
        vpiHandle g = get_graph("ap_named_args");
        vpiHandle ops[8];
        if (g) {
            check_op("ap_named_args", g, vpiCycleDelayOp, 3);
            if (get_operands(g, ops) >= 3) {
                vpiHandle ors[8];
                check_op("ap_named_args.or", ops[0], vpiCompOrOp, 2);
                if (get_operands(ops[0], ors) >= 2) {
                    check_leaf("ap_named_args.x", ors[0], "a");
                    check_leaf("ap_named_args.y", ors[1], "b");
                }
                check_leaf("ap_named_args.right", ops[1], "c");
                if (bound_value(ops[2]) != 2)
                    fail("ap_named_args", "delay bound is not 2");
            }
        }
        g = get_graph("ap_named_plain");
        if (g) {
            check_delay("ap_named_plain", g, 2, 2, "a", "b");
        }
    }

    vpi_printf(failures ? "ISSUE4550 VPI FAIL\n"
                        : "ISSUE4550 VPI PASS\n");
    return 0;
}

static void register_probe(void)
{
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = probe_calltf;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
