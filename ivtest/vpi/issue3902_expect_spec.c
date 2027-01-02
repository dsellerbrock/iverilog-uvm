/* IEEE 1800-2017/2023 37.73: property specification links of a plain
   clocked Boolean expect statement.  Check the vpiPropertySpec object,
   its vpiClockingEvent graph (polarity, operand identity, iff guard),
   and its vpiPropertyExpr Boolean expression and operand order. */
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

#ifndef vpiPropertySpec
#define vpiPropertySpec 656
#endif
#ifndef vpiPropertyExpr
#define vpiPropertyExpr 657
#endif

static int errs = 0;

static void fail_(const char *where, const char *what)
{
      errs += 1;
      printf("PROPERTY SPEC FAIL: %s: %s\n", where, what);
}

static vpiHandle lookup_signal_(const char *name)
{
      return vpi_handle_by_name((PLI_BYTE8 *)name, 0);
}

static int is_signal_(vpiHandle handle, const char *name)
{
      vpiHandle sig = lookup_signal_(name);
      if (!handle || !sig) return 0;
      return handle == sig;
}

static vpiHandle expect_stmt_(const char *taskname)
{
      vpiHandle task = vpi_handle_by_name((PLI_BYTE8 *)taskname, 0);
      vpiHandle stmt = task ? vpi_handle(vpiStmt, task) : 0;
      if (!stmt || vpi_get(vpiType, stmt) != vpiExpectStmt) {
	    fail_(taskname, "missing vpiExpectStmt");
	    return 0;
      }
      return stmt;
}

static vpiHandle expect_spec_(const char *taskname)
{
      vpiHandle stmt = expect_stmt_(taskname);
      vpiHandle spec;
      if (!stmt) return 0;
      spec = vpi_handle(vpiPropertySpec, stmt);
      if (!spec) {
	    fail_(taskname, "no vpiPropertySpec relation");
	    return 0;
      }
      if (vpi_get(vpiType, spec) != vpiPropertySpec
	  || !vpi_get_str(vpiType, spec)
	  || strcmp(vpi_get_str(vpiType, spec), "vpiPropertySpec") != 0)
	    fail_(taskname, "wrong property spec type");
      return spec;
}

static int operands_(vpiHandle op, const char *where, vpiHandle *out,
		     int want)
{
      vpiHandle it = vpi_iterate(vpiOperand, op);
      vpiHandle item;
      int n = 0;
      if (!it) {
	    if (want != 0)
		  fail_(where, "missing operand iterator");
	    return 0;
      }
      while ((item = vpi_scan(it)) != 0) {
	    if (n < want) out[n] = item;
	    n += 1;
      }
      if (n != want) {
	    char msg[80];
	    snprintf(msg, sizeof msg, "got %d operands, want %d", n, want);
	    fail_(where, msg);
      }
      return n;
}

static void check_operation_(vpiHandle op, const char *where,
			     int want_op, int want_operands)
{
      vpiHandle ops[4];
      if (!op) {
	    fail_(where, "null operation");
	    return;
      }
      if (vpi_get(vpiType, op) != vpiOperation) {
	    fail_(where, "not a vpiOperation");
	    return;
      }
      if ((int)vpi_get(vpiOpType, op) != want_op) {
	    char msg[80];
	    snprintf(msg, sizeof msg, "op type %d, want %d",
		     (int)vpi_get(vpiOpType, op), want_op);
	    fail_(where, msg);
      }
      operands_(op, where, ops, want_operands);
}

static void check_clock_(const char *taskname, vpiHandle spec, int edge_op,
			 const char *clock_name)
{
      vpiHandle clock = vpi_handle(vpiClockingEvent, spec);
      vpiHandle ops[2];
      if (!clock) {
	    fail_(taskname, "no vpiClockingEvent");
	    return;
      }
      if (vpi_get(vpiType, clock) != vpiOperation
	  || (int)vpi_get(vpiOpType, clock) != edge_op) {
	    fail_(taskname, "wrong clock edge operation");
	    return;
      }
      if (operands_(clock, taskname, ops, 1) == 1
	  && !is_signal_(ops[0], clock_name))
	    fail_(taskname, "clock operand is not the scope signal");
}

static void check_plain_(const char *taskname, int edge_op,
			 const char *clock_name, const char *signal_name)
{
      vpiHandle spec = expect_spec_(taskname);
      vpiHandle expr;
      if (!spec) return;
      check_clock_(taskname, spec, edge_op, clock_name);
      expr = vpi_handle(vpiPropertyExpr, spec);
      if (!is_signal_(expr, signal_name))
	    fail_(taskname, "property expression is not the scope signal");
}

static void check_compound_(void)
{
      const char *taskname = "top.compound";
      vpiHandle spec = expect_spec_(taskname);
      vpiHandle expr;
      vpiHandle ops[2];
      if (!spec) return;
      check_clock_(taskname, spec, vpiPosedgeOp, "top.clk");
      expr = vpi_handle(vpiPropertyExpr, spec);
      check_operation_(expr, taskname, vpiLogAndOp, 2);
      if (expr && operands_(expr, taskname, ops, 2) == 2) {
	    if (!is_signal_(ops[0], "top.a"))
		  fail_(taskname, "left operand is not top.a");
	    if (!is_signal_(ops[1], "top.b"))
		  fail_(taskname, "right operand is not top.b");
      }
}

static void check_iff_(void)
{
      const char *taskname = "top.iff_guard";
      vpiHandle spec = expect_spec_(taskname);
      vpiHandle expr, clock;
      vpiHandle ops[2];
      if (!spec) return;
      clock = vpi_handle(vpiClockingEvent, spec);
      check_operation_(clock, taskname, vpiIffOp, 2);
      if (clock && operands_(clock, taskname, ops, 2) == 2) {
	    vpiHandle edge[2];
	    check_operation_(ops[0], taskname, vpiPosedgeOp, 1);
	    if (ops[0]
		&& operands_(ops[0], taskname, edge, 1) == 1
		&& !is_signal_(edge[0], "top.clk"))
		  fail_(taskname, "guarded clock operand is not top.clk");
	    if (!is_signal_(ops[1], "top.en"))
		  fail_(taskname, "iff guard is not top.en");
      }
      expr = vpi_handle(vpiPropertyExpr, spec);
      if (!is_signal_(expr, "top.b"))
	    fail_(taskname, "property expression is not top.b");
}

static PLI_INT32 probe_calltf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
      (void)name;
      check_plain_("top.plain", vpiPosedgeOp, "top.clk", "top.a");
      check_compound_();
      check_plain_("top.neg_edge", vpiNegedgeOp, "top.clk", "top.a");
      check_iff_();
      if (errs == 0)
	    printf("PROPERTY SPEC PASS\n");
      else
	    printf("PROPERTY SPEC FAIL: %d errors\n", errs);
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8 *)"$t3902_probe";
      d.calltf = probe_calltf;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
