/* Issue #4097: event and assertion-specific property formal defaults
   (IEEE 1800-2017 16.8/37.49, IEEE 1800-2023 16.8/37.51). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static unsigned failures;
static unsigned checks;

static void fail(const char *what)
{
      vpi_printf("FAIL %s\n", what);
      failures += 1;
}

static vpiHandle need(const char *path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      checks += 1;
      if (!h) fail(path);
      return h;
}

static int same_handle(vpiHandle a, vpiHandle b)
{
      return a && b && a == b;
}

static vpiHandle get_formal(vpiHandle prop, unsigned want)
{
      vpiHandle it = vpi_iterate(vpiPropFormalDecl, prop);
      vpiHandle formal = 0;
      unsigned idx;
      for (idx = 0; idx <= want && it; idx += 1)
            formal = vpi_scan(it);
      if (formal && it) vpi_free_object(it);
      return formal;
}

static vpiHandle get_seq_formal(vpiHandle seq, unsigned want)
{
      vpiHandle it = vpi_iterate(vpiSeqFormalDecl, seq);
      vpiHandle formal = 0;
      unsigned idx;
      for (idx = 0; idx <= want && it; idx += 1)
            formal = vpi_scan(it);
      if (formal && it) vpi_free_object(it);
      return formal;
}

static int operand_count(vpiHandle op, vpiHandle *out, int max)
{
      vpiHandle it = vpi_iterate(vpiOperand, op);
      vpiHandle cur;
      int n = 0;
      while (it && (cur = vpi_scan(it))) {
            if (n < max) out[n] = cur;
            n += 1;
      }
      return n;
}

static void check_operation(vpiHandle h, int want, const char *what)
{
      checks += 1;
      if (!h || vpi_get(vpiType, h) != vpiOperation ||
          vpi_get(vpiOpType, h) != want)
            fail(what);
}

static vpiHandle get_sysfunc_name(vpiHandle expr, const char *name)
{
      vpiHandle cond;
      const char *got;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiEventControl) {
            fail("inferred event control");
            return 0;
      }
      cond = vpi_handle(vpiCondition, expr);
      if (!cond || vpi_get(vpiType, cond) != vpiSysFuncCall) {
            fail("inferred condition not sysfunc");
            return 0;
      }
      got = vpi_get_str(vpiName, cond);
      checks += 1;
      if (!got || strcmp(got, name) != 0)
            fail(name);
      return cond;
}

static vpiHandle check_instance(const char *base, vpiHandle *ev_out)
{
      char path[96];
      vpiHandle wrap, formal, expr, again;
      vpiHandle tick, clk, en, pbase, inner;
      vpiHandle cond, ops[4], in[2];
      int n, m;

      snprintf(path, sizeof path, "%s.wrap", base);
      wrap = need(path);
      if (!wrap || vpi_get(vpiType, wrap) != vpiPropertyDecl) return 0;

      snprintf(path, sizeof path, "%s.tick", base); tick = need(path);
      snprintf(path, sizeof path, "%s.clk", base); clk = need(path);
      snprintf(path, sizeof path, "%s.en", base); en = need(path);
      snprintf(path, sizeof path, "%s.pbase", base); pbase = need(path);
      snprintf(path, sizeof path, "%s.inner", base); inner = need(path);

      /* A direct named event default is the declared event itself. */
      formal = get_formal(wrap, 0);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiNamedEvent ||
          !same_handle(expr, tick))
            fail("ev named event");
      again = formal ? vpi_handle(vpiExpr, formal) : 0;
      if (!same_handle(expr, again))
            fail("ev stable handle");
      if (ev_out) *ev_out = expr;

      /* A multi-term event default keeps its edges, guard and union. */
      formal = get_formal(wrap, 1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiEventControl) {
            fail("evm event control");
            return wrap;
      }
      cond = vpi_handle(vpiCondition, expr);
      check_operation(cond, vpiEventOrOp, "evm event or");
      n = cond ? operand_count(cond, ops, 4) : 0;
      checks += 1;
      if (n != 2) {
            fail("evm event or operand count");
            return wrap;
      }
      check_operation(ops[0], vpiPosedgeOp, "evm posedge");
      m = operand_count(ops[0], in, 2);
      checks += 1;
      if (m != 1 || !same_handle(in[0], clk))
            fail("evm posedge operand");
      check_operation(ops[1], vpiIffOp, "evm iff");
      m = operand_count(ops[1], in, 2);
      checks += 1;
      if (m != 2 || !same_handle(in[1], en)) {
            fail("evm iff operands");
      } else {
            vpiHandle edgeop[2];
            check_operation(in[0], vpiNegedgeOp, "evm negedge");
            m = operand_count(in[0], edgeop, 2);
            checks += 1;
            if (m != 1 || !same_handle(edgeop[0], clk))
                  fail("evm negedge operand");
      }

      /* Assertion-specific inferred defaults are metadata-only calls. */
      formal = get_formal(wrap, 2);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      get_sysfunc_name(expr, "$inferred_clock");

      formal = get_formal(wrap, 3);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiSysFuncCall) {
            fail("dis sysfunc");
      } else {
            const char *got = vpi_get_str(vpiName, expr);
            checks += 1;
            if (!got || strcmp(got, "$inferred_disable") != 0)
                  fail("dis name");
      }

      formal = get_formal(wrap, 4);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiSysFuncCall) {
            fail("restart sysfunc");
      } else {
            const char *got = vpi_get_str(vpiName, expr);
            checks += 1;
            if (!got || strcmp(got, "$inferred_restart") != 0)
                  fail("restart name");
      }

      /* Named temporal defaults resolve to the declarations. */
      formal = get_formal(wrap, 5);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiPropertyInst ||
          !same_handle(vpi_handle(vpiPropertyDecl, expr), pbase))
            fail("qp property default");

      formal = get_formal(wrap, 6);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiSequenceInst ||
          !same_handle(vpi_handle(vpiSequenceDecl, expr), inner))
            fail("qs sequence default");
      return wrap;
}

static void check_sequence(const char *base)
{
      char path[96];
      vpiHandle wrap, formal, expr;
      vpiHandle tick, clk, en, inner, cond, ops[4], in[2];
      int n, m;

      snprintf(path, sizeof path, "%s.seqwrap", base);
      wrap = need(path);
      if (!wrap || vpi_get(vpiType, wrap) != vpiSequenceDecl) return;

      snprintf(path, sizeof path, "%s.tick", base); tick = need(path);
      snprintf(path, sizeof path, "%s.clk", base); clk = need(path);
      snprintf(path, sizeof path, "%s.en", base); en = need(path);
      snprintf(path, sizeof path, "%s.inner", base); inner = need(path);

      formal = get_seq_formal(wrap, 0);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 1;
      if (!expr || vpi_get(vpiType, expr) != vpiNamedEvent ||
          !same_handle(expr, tick))
            fail("sev named event");

      formal = get_seq_formal(wrap, 1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 1;
      if (!expr || vpi_get(vpiType, expr) != vpiEventControl) {
            fail("sevm event control");
            return;
      }
      cond = vpi_handle(vpiCondition, expr);
      check_operation(cond, vpiEventOrOp, "sevm event or");
      n = cond ? operand_count(cond, ops, 4) : 0;
      checks += 1;
      if (n != 2) {
            fail("sevm event or operand count");
            return;
      }
      check_operation(ops[0], vpiPosedgeOp, "sevm posedge");
      m = operand_count(ops[0], in, 2);
      checks += 1;
      if (m != 1 || !same_handle(in[0], clk))
            fail("sevm posedge operand");
      check_operation(ops[1], vpiIffOp, "sevm iff");
      m = operand_count(ops[1], in, 2);
      checks += 1;
      if (m != 2 || !same_handle(in[1], en)) {
            fail("sevm iff operands");
      } else {
            vpiHandle edgeop[2];
            check_operation(in[0], vpiNegedgeOp, "sevm negedge");
            m = operand_count(in[0], edgeop, 2);
            checks += 1;
            if (m != 1 || !same_handle(edgeop[0], clk))
                  fail("sevm negedge operand");
      }

      formal = get_seq_formal(wrap, 2);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      get_sysfunc_name(expr, "$inferred_clock");

      formal = get_seq_formal(wrap, 3);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 1;
      if (!expr || vpi_get(vpiType, expr) != vpiSequenceInst ||
          !same_handle(vpi_handle(vpiSequenceDecl, expr), inner))
            fail("sqs sequence default");
}

static PLI_INT32 check_calltf(PLI_BYTE8 *ud)
{
      vpiHandle ev1 = 0, ev2 = 0;
      (void)ud;
      check_instance("top.u1", &ev1);
      check_instance("top.u1", 0);
      check_instance("top.u2", &ev2);
      check_sequence("top.u1");
      check_sequence("top.u2");
      checks += 1;
      if (!ev1 || !ev2 || vpi_compare_objects(ev1, ev2))
            fail("instances share named event default");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8 *)"$check_property_formal_events";
      d.calltf = check_calltf;
      vpi_register_systf(&d);
}

static PLI_INT32 finish_cb(p_cb_data cb)
{
      (void)cb;
      if (failures == 0)
            vpi_printf("PASSED\n");
      else
            vpi_printf("FAILED: %u errors\n", failures);
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = finish_cb;
      vpi_register_cb(&cb);
      reg();
}

void (*vlog_startup_routines[])(void) = {startup, 0};
