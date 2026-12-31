/* Issue #4081: clocking I/O declaration vpiExpr handles. Checks explicit
   implicit net/logic/inout bindings, a hierarchical alias, a constant part
   select, and a concatenation with a live indexed part select on two
   interface instances, including live values after the operands change. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int errors;
static int checks;

static void expect(int cond, const char*what)
{
      checks += 1;
      if (!cond) {
	    vpi_printf("FAIL: %s\n", what);
	    errors += 1;
      }
}

static vpiHandle must(const char*path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      checks += 1;
      if (!h) {
	    vpi_printf("FAIL: lookup %s\n", path);
	    errors += 1;
      }
      return h;
}

static int intval(vpiHandle h)
{
      s_vpi_value v;
      if (!h) return -9999;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static vpiHandle clocking_expr(const char*inst, const char*leaf,
			       vpiHandle*io_out)
{
      char path[160];
      vpiHandle io;
      snprintf(path, sizeof path, "issue4081_clocking_io_expr.%s.cb.%s", inst, leaf);
      io = must(path);
      if (io_out) *io_out = io;
      return io ? vpi_handle(vpiExpr, io) : 0;
}

static void check_direct(const char*inst, const char*leaf,
			 const char*orig, int want_val)
{
      char full[160], msg[200];
      vpiHandle expr = clocking_expr(inst, leaf, 0);
      vpiHandle target;
      snprintf(full, sizeof full, "issue4081_clocking_io_expr.%s.%s", inst, orig);
      target = must(full);
      snprintf(msg, sizeof msg, "%s.%s identity", inst, leaf);
      expect(expr && target && vpi_compare_objects(expr, target), msg);
      snprintf(msg, sizeof msg, "%s.%s live value", inst, leaf);
      expect(intval(expr) == want_val, msg);
}

static void check_part(const char*inst, int phase)
{
      char path[160], msg[200];
      vpiHandle io = 0;
      vpiHandle expr = clocking_expr(inst, "ps", &io);
      vpiHandle vec;
      const char *want = "vec[3:2]";
      const char*text;
      snprintf(path, sizeof path, "issue4081_clocking_io_expr.%s.vec", inst);
      vec = must(path);
      snprintf(msg, sizeof msg, "%s.ps type", inst);
      expect(expr && vpi_get(vpiType, expr) == vpiPartSelect, msg);
      snprintf(msg, sizeof msg, "%s.ps parent", inst);
      expect(expr && vec
	     && vpi_compare_objects(vpi_handle(vpiParent, expr), vec), msg);
      snprintf(msg, sizeof msg, "%s.ps bounds", inst);
      expect(expr && intval(vpi_handle(vpiLeftRange, expr)) == 3
	     && intval(vpi_handle(vpiRightRange, expr)) == 2, msg);
      snprintf(msg, sizeof msg, "%s.ps width", inst);
      expect(expr && vpi_get(vpiSize, expr) == 2, msg);
      snprintf(msg, sizeof msg, "%s.ps value", inst);
      expect(expr && intval(expr) == (!strcmp(inst, "i0")
				      ? (phase ? 0 : 3) : (phase ? 2 : 1)), msg);
      text = expr ? vpi_get_str(vpiDecompile, expr) : 0;
      snprintf(msg, sizeof msg, "%s.ps decompile", inst);
      expect(text && !strcmp(text, want), msg);
}

static void check_concat(const char*inst, int phase)
{
      char path[160], msg[200];
      vpiHandle io = 0;
      vpiHandle expr = clocking_expr(inst, "cc", &io);
      vpiHandle a, b, it, op0, op1, parent, base, width;
      const char*text;
      int bidx = !strcmp(inst, "i0") ? (phase ? 2 : 1) : (phase ? 1 : 0);
      int cc = !strcmp(inst, "i0") ? (phase ? 15 : 5) : (phase ? 3 : 8);
      snprintf(path, sizeof path, "issue4081_clocking_io_expr.%s.a", inst);
      a = must(path);
      snprintf(path, sizeof path, "issue4081_clocking_io_expr.%s.b", inst);
      b = must(path);
      snprintf(msg, sizeof msg, "%s.cc operation", inst);
      expect(expr && vpi_get(vpiType, expr) == vpiOperation, msg);
      snprintf(msg, sizeof msg, "%s.cc concat op", inst);
      expect(expr && vpi_get(vpiOpType, expr) == vpiConcatOp, msg);
      snprintf(msg, sizeof msg, "%s.cc width", inst);
      expect(expr && vpi_get(vpiSize, expr) == 4, msg);
      snprintf(msg, sizeof msg, "%s.cc value", inst);
      expect(expr && intval(expr) == cc, msg);
      text = expr ? vpi_get_str(vpiDecompile, expr) : 0;
      snprintf(msg, sizeof msg, "%s.cc decompile", inst);
      expect(text && !strcmp(text, "{a, b[bidx +: 2]}"), msg);
      it = expr ? vpi_iterate(vpiOperand, expr) : 0;
      op0 = it ? vpi_scan(it) : 0;
      op1 = it ? vpi_scan(it) : 0;
      snprintf(msg, sizeof msg, "%s.cc operands", inst);
      expect(it && op0 && op1 && !vpi_scan(it), msg);
      snprintf(msg, sizeof msg, "%s.cc operand0 signal", inst);
      expect(op0 && a && vpi_compare_objects(op0, a), msg);
      snprintf(msg, sizeof msg, "%s.cc operand1 select type", inst);
      expect(op1 && vpi_get(vpiType, op1) == vpiIndexedPartSelect, msg);
      snprintf(msg, sizeof msg, "%s.cc operand1 direction", inst);
      expect(op1 && vpi_get(vpiIndexedPartSelectType, op1) == vpiPosIndexed,
	     msg);
      parent = op1 ? vpi_handle(vpiParent, op1) : 0;
      snprintf(msg, sizeof msg, "%s.cc operand1 parent", inst);
      expect(parent && b && vpi_compare_objects(parent, b), msg);
      base = op1 ? vpi_handle(vpiBaseExpr, op1) : 0;
      snprintf(msg, sizeof msg, "%s.cc operand1 base", inst);
      expect(base && intval(base) == bidx
	     && vpi_get_str(vpiName, base)
	     && !strcmp(vpi_get_str(vpiName, base), "bidx"), msg);
      width = op1 ? vpi_handle(vpiWidthExpr, op1) : 0;
      snprintf(msg, sizeof msg, "%s.cc operand1 width", inst);
      expect(width && intval(width) == 2, msg);
      snprintf(msg, sizeof msg, "%s.cc operand1 value", inst);
      expect(op1 && intval(op1) == (cc & 3), msg);
}

static PLI_INT32 check_all(PLI_BYTE8*arg)
{
      int phase = arg ? (int)(long)arg : 0;
      vpiHandle e0, e1;
      if (phase == 0) {
	    check_direct("i0", "wn", "wn", 0);
	    check_direct("i0", "lv", "lv", 0);
	    check_direct("i0", "bidir", "bidir", 2);
	    check_direct("i0", "hs", "u_sub.sig", 3);
	    check_direct("i1", "wn", "wn", 1);
	    check_direct("i1", "lv", "lv", 1);
	    check_direct("i1", "bidir", "bidir", 1);
	    check_direct("i1", "hs", "u_sub.sig", 2);
      } else {
	    check_direct("i0", "wn", "wn", 1);
	    check_direct("i0", "lv", "lv", 1);
	    check_direct("i0", "bidir", "bidir", 1);
	    check_direct("i0", "hs", "u_sub.sig", 0);
	    check_direct("i1", "wn", "wn", 0);
	    check_direct("i1", "lv", "lv", 0);
	    check_direct("i1", "bidir", "bidir", 2);
	    check_direct("i1", "hs", "u_sub.sig", 1);
      }
      check_part("i0", phase);
      check_part("i1", phase);
      check_concat("i0", phase);
      check_concat("i1", phase);
      e0 = clocking_expr("i0", "cc", 0);
      e1 = clocking_expr("i1", "cc", 0);
      expect(e0 && e1 && !vpi_compare_objects(e0, e1),
	     "per-instance expression identity");
      return 0;
}

static PLI_INT32 dispatch(PLI_BYTE8*u)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle it = vpi_iterate(vpiArgument, call);
      vpiHandle arg = it ? vpi_scan(it) : 0;
      PLI_INT32 phase = arg ? intval(arg) : 0;
      check_all(phase ? (PLI_BYTE8*)1 : (PLI_BYTE8*)0);
      if (phase == 1) {
	    if (errors == 0) {
		  vpi_printf("CLOCKING IO EXPR PASS\n");
		  vpi_printf("PASSED (%d checks)\n", checks);
		  vpi_printf("PASSED\n");
	    } else {
		  vpi_printf("FAILED: %d errors\n", errors);
	    }
      }
      (void)u;
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$check4081";
      d.calltf = dispatch;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
