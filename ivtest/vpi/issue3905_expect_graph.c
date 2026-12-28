/*
 * #3905 (IEEE 1800-2017 37.52 / 1800-2023 37.54): inline compound expect
 * property graphs preserve the source operators, nested operands and their
 * order through the public VPI property-expression graph.
 */
#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void fail(const char *what, const char *msg)
{
    vpi_printf("FAIL %s: %s\n", what, msg);
    failures++;
}

static vpiHandle expect_assertion(const char *module)
{
    vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)module, 0);
    vpiHandle it = scope ? vpi_iterate(vpiAssertion, scope) : 0;
    vpiHandle obj = it ? vpi_scan(it) : 0;
    return obj;
}

static vpiHandle property_graph(const char *module)
{
    vpiHandle as = expect_assertion(module);
    vpiHandle graph;
    if (!as) {
        fail(module, "no expect assertion handle");
        return 0;
    }
    graph = vpi_handle(vpiPropertyGraph, as);
    if (!graph) {
        fail(module, "no property graph");
        return 0;
    }
    if (vpi_get(vpiOpType, graph) != vpiSequenceOp)
        fail(module, "graph root is not a vpiSequenceOp container");
    return graph;
}

static vpiHandle first_operand(vpiHandle node)
{
    vpiHandle it = vpi_iterate(vpiOperand, node);
    return it ? vpi_scan(it) : 0;
}

static int operand_count(vpiHandle node)
{
    vpiHandle it = vpi_iterate(vpiOperand, node);
    vpiHandle obj;
    int n = 0;
    while (it && (obj = vpi_scan(it)) != 0)
        n++;
    return n;
}

static void check_op(const char *what, vpiHandle node, int want)
{
    if (!node) {
        fail(what, "missing operation");
        return;
    }
    if (vpi_get(vpiOpType, node) != want) {
        vpi_printf("FAIL %s: op type %d, expected %d\n", what,
                   vpi_get(vpiOpType, node), want);
        failures++;
    }
}

static void check_delay(const char *what, vpiHandle node,
                        const char *left, const char *right)
{
    vpiHandle it, obj;
    const char *text;
    check_op(what, node, vpiCycleDelayOp);
    if (!node)
        return;
    it = vpi_iterate(vpiOperand, node);
    obj = it ? vpi_scan(it) : 0;
    text = obj ? vpi_get_str(vpiDecompile, obj) : 0;
    if (!text || strcmp(text, left) != 0) {
        vpi_printf("FAIL %s: left operand [%s], expected [%s]\n", what,
                   text ? text : "(null)", left);
        failures++;
    }
    obj = it ? vpi_scan(it) : 0;
    text = obj ? vpi_get_str(vpiDecompile, obj) : 0;
    if (!text || strcmp(text, right) != 0) {
        vpi_printf("FAIL %s: right operand [%s], expected [%s]\n", what,
                   text ? text : "(null)", right);
        failures++;
    }
}

static PLI_INT32 probe_calltf(PLI_BYTE8 *user_data)
{
    vpiHandle graph, root, op, it, a, b;
    (void)user_data;

    graph = property_graph("issue3905_expect_graph.ui");
    if (graph) {
        if (operand_count(graph) != 1)
            fail("intersect", "graph must hold one top-level operator");
        root = first_operand(graph);
        check_op("intersect", root, vpiIntersectOp);
        if (root) {
            it = vpi_iterate(vpiOperand, root);
            a = it ? vpi_scan(it) : 0;
            b = it ? vpi_scan(it) : 0;
            check_delay("intersect_lhs", a, "a", "b");
            check_delay("intersect_rhs", b, "b", "a");
        }
    }

    graph = property_graph("issue3905_expect_graph.uo");
    if (graph) {
        if (operand_count(graph) != 1)
            fail("or", "graph must hold one top-level operator");
        root = first_operand(graph);
        check_op("or", root, vpiCompOrOp);
        if (root) {
            it = vpi_iterate(vpiOperand, root);
            a = it ? vpi_scan(it) : 0;
            b = it ? vpi_scan(it) : 0;
            check_delay("or_lhs", a, "a", "b");
            check_delay("or_rhs", b, "c", "a");
        }
    }

    graph = property_graph("issue3905_expect_graph.ufm");
    if (graph) {
        if (operand_count(graph) != 1)
            fail("first_match", "graph must hold one top-level operator");
        root = first_operand(graph);
        check_op("first_match", root, vpiFirstMatchOp);
        if (root) {
            it = vpi_iterate(vpiOperand, root);
            op = it ? vpi_scan(it) : 0;
            check_op("first_match_operand", op, vpiCompOrOp);
            if (op) {
                it = vpi_iterate(vpiOperand, op);
                a = it ? vpi_scan(it) : 0;
                b = it ? vpi_scan(it) : 0;
                check_delay("first_match_lhs", a, "a", "b");
                check_delay("first_match_rhs", b, "c", "a");
            }
        }
    }

    vpi_printf(failures ? "FAILED\n" : "PASSED\n");
    return 0;
}

static void register_probe(void)
{
    s_vpi_systf_data data;
    memset(&data, 0, sizeof data);
    data.type = vpiSysTask;
    data.tfname = "$probe3905";
    data.calltf = probe_calltf;
    vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
