/* Issue #4579: check complete clocking-event VPI condition graphs for
   child-instance operands, array elements, mixed or-lists, and decompile
   text for or and iff operations. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int errors;
static int checks;

static void fail(const char*what, const char*detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
      errors += 1;
}

static vpiHandle need(const char*path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      checks += 1;
      if (!h)
            fail(path, "not found");
      return h;
}

static int operand_count(vpiHandle op, vpiHandle*out, int max)
{
      vpiHandle it = vpi_iterate(vpiOperand, op);
      vpiHandle h;
      int n = 0;
      while (it && (h = vpi_scan(it))) {
            if (n < max) out[n] = h;
            n += 1;
      }
      return n;
}

static void check_operation(vpiHandle h, int want, const char*what)
{
      checks += 1;
      if (!h || vpi_get(vpiType, h) != vpiOperation
          || vpi_get(vpiOpType, h) != want) {
            char buf[80];
            snprintf(buf, sizeof buf, "type=%d op=%d want=%d",
                     h ? vpi_get(vpiType, h) : -1,
                     (h && vpi_get(vpiType, h) == vpiOperation)
                           ? vpi_get(vpiOpType, h) : -1,
                     want);
            fail(what, buf);
      }
}

static void check_decompile(vpiHandle h, const char*want, const char*what)
{
      checks += 1;
      if (!h) {
            fail(what, "null handle");
            return;
      }
      const char*got = vpi_get_str(vpiDecompile, h);
      if (!got || strcmp(got, want) != 0) {
            char buf[256];
            snprintf(buf, sizeof buf, "got %s want %s",
                     got ? got : "(null)", want);
            fail(what, buf);
      }
}

static vpiHandle check_event(vpiHandle cb, const char*what)
{
      vpiHandle ev = vpi_handle(vpiClockingEvent, cb);
      vpiHandle cond;
      checks += 2;
      if (!ev) {
            fail(what, "null vpiClockingEvent");
            return 0;
      }
      if (vpi_get(vpiType, ev) != vpiEventControl)
            fail(what, "clocking event is not vpiEventControl");
      checks += 2;
      if (vpi_handle(vpiParent, ev) != cb)
            fail(what, "clocking event parent is not the block");
      if (vpi_handle(vpiScope, ev) != vpi_handle(vpiScope, cb))
            fail(what, "clocking event scope differs from block");
      cond = vpi_handle(vpiCondition, ev);
      checks += 1;
      if (!cond)
            fail(what, "null vpiCondition");
      return cond;
}

static void check_no_event(vpiHandle cb, const char*what)
{
      checks += 1;
      if (cb && vpi_handle(vpiClockingEvent, cb))
            fail(what, "unexpected vpiClockingEvent");
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle cbs = need("issue4579_clocking_event.cb_child_sig");
      vpiHandle cs = cbs ? check_event(cbs, "cb_child_sig") : 0;
      checks += 1;
      if (cs != need("issue4579_clocking_event.u.clk"))
            fail("cb_child_sig", "condition is not child clk handle");

      vpiHandle cbe = need("issue4579_clocking_event.cb_child_ev");
      vpiHandle ce = cbe ? check_event(cbe, "cb_child_ev") : 0;
      checks += 2;
      if (!ce || vpi_get(vpiType, ce) != vpiNamedEvent)
            fail("cb_child_ev", "condition is not a named event");
      if (ce != need("issue4579_clocking_event.u.ev"))
            fail("cb_child_ev", "condition is not child event handle");

      vpiHandle cba = need("issue4579_clocking_event.cb_arr");
      vpiHandle ca = cba ? check_event(cba, "cb_arr") : 0;
      if (ca) {
            checks += 5;
            if (vpi_get(vpiType, ca) != vpiReg)
                  fail("cb_arr", "condition is not an array-word reg");
            if (vpi_get(vpiIndex, ca) != 0)
                  fail("cb_arr", "condition index is not 0");
            if (vpi_get(vpiSize, ca) != 1)
                  fail("cb_arr", "condition width is not 1");
            if (vpi_handle(vpiParent, ca)
                != need("issue4579_clocking_event.clk_a"))
                  fail("cb_arr", "condition parent is not the array");
            check_decompile(ca, "clk_a[0]", "array-word decompile");
      }

      vpiHandle cbo = need("issue4579_clocking_event.cb_or");
      vpiHandle co = cbo ? check_event(cbo, "cb_or") : 0;
      check_operation(co, vpiEventOrOp, "or root");
      check_decompile(co,
            "negedge clk or posedge g or negedge g or (d iff en)",
            "or root decompile");
      vpiHandle ops[4];
      int n = co ? operand_count(co, ops, 4) : 0;
      checks += 1;
      if (n != 3) {
            fail("or root", "wrong operand count");
      } else {
            vpiHandle inner[4];
            int m;
            check_operation(ops[0], vpiNegedgeOp, "or negedge term");
            check_decompile(ops[0], "negedge clk", "negedge decompile");

            check_operation(ops[1], vpiEventOrOp, "explicit-edge union");
            check_decompile(ops[1], "posedge g or negedge g",
                            "explicit-edge union decompile");
            m = operand_count(ops[1], inner, 4);
            checks += 2;
            if (m != 2) {
                  fail("explicit-edge union", "wrong operand count");
            } else {
                  check_operation(inner[0], vpiPosedgeOp, "edge posedge");
                  check_operation(inner[1], vpiNegedgeOp, "edge negedge");
                  check_decompile(inner[0], "posedge g",
                                  "posedge decompile");
                  check_decompile(inner[1], "negedge g",
                                  "negedge decompile");
            }

            check_operation(ops[2], vpiIffOp, "or guarded term");
            check_decompile(ops[2], "d iff en", "guarded term decompile");
            m = operand_count(ops[2], inner, 4);
            checks += 2;
            if (m != 2) {
                  fail("or guarded term", "wrong operand count");
            } else {
                  checks += 2;
                  if (inner[0] != need("issue4579_clocking_event.d"))
                        fail("or guarded term", "wrong event operand");
                  if (inner[1] != need("issue4579_clocking_event.en"))
                        fail("or guarded term", "wrong guard operand");
            }
      }

      check_no_event(need("issue4579_clocking_event.cb_mixed_skip"),
                     "cb_mixed_skip");
      check_no_event(need("issue4579_clocking_event.cb_ref"), "cb_ref");
      check_no_event(need("issue4579_clocking_event.cb_handle"),
                     "cb_handle");

      if (errors == 0) {
            vpi_printf("PASSED (%d checks)\n", checks);
            vpi_printf("PASSED\n");
      } else {
            vpi_printf("FAILED: %d errors\n", errors);
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop4579_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
