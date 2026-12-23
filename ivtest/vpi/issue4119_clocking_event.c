/* Issue #4119: expose the declared event control of VPI clocking blocks
   (IEEE 1800-2017 14.3/37.46, 1800-2023 37.48). Checks the stable
   vpiEventControl object, parent/scope, vpiCondition operation graph,
   edge/iff/or operations, named-event and value-change operands, actual
   per-instance operand identity, and a generated clocking block. */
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

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle cb0 = need("issue4119_clocking_event.i0.cb_pos");
      vpiHandle cb1 = need("issue4119_clocking_event.i1.cb_pos");
      vpiHandle c0 = cb0 ? check_event(cb0, "i0.cb_pos") : 0;
      vpiHandle c1 = cb1 ? check_event(cb1, "i1.cb_pos") : 0;
      vpiHandle ops[4];
      int n;

      if (c0 && c1) {
            checks += 1;
            if (vpi_compare_objects(c0, c1))
                  fail("instances", "conditions share one handle");
      }

      check_operation(c0, vpiIffOp, "posedge iff");
      n = c0 ? operand_count(c0, ops, 4) : 0;
      checks += 1;
      if (n != 2)
            fail("posedge iff", "wrong operand count");
      else {
            vpiHandle inner[2];
            int m;
            check_operation(ops[0], vpiPosedgeOp, "posedge op");
            m = operand_count(ops[0], inner, 2);
            checks += 2;
            if (m != 1)
                  fail("posedge op", "wrong operand count");
            else if (inner[0] != need("issue4119_clocking_event.i0.clk"))
                  fail("posedge op", "wrong instance clock operand");
            if (ops[1] != need("issue4119_clocking_event.i0.en"))
                  fail("posedge iff", "wrong instance guard operand");
      }
      check_operation(c1, vpiIffOp, "instance 2 posedge iff");
      n = c1 ? operand_count(c1, ops, 4) : 0;
      checks += 2;
      if (n != 2) {
            fail("instance 2 posedge iff", "wrong operand count");
      } else {
            vpiHandle inner[2];
            int m = operand_count(ops[0], inner, 2);
            if (vpi_get(vpiType, ops[0]) != vpiOperation
                || vpi_get(vpiOpType, ops[0]) != vpiPosedgeOp || m != 1
                || inner[0] != need("issue4119_clocking_event.i1.clk"))
                  fail("instance 2 posedge op", "wrong clock operand");
            if (ops[1] != need("issue4119_clocking_event.i1.en"))
                  fail("instance 2 posedge iff", "wrong guard operand");
      }

      vpiHandle cbn = need("issue4119_clocking_event.i0.cb_named");
      vpiHandle cn = cbn ? check_event(cbn, "i0.cb_named") : 0;
      check_operation(cn, vpiIffOp, "named iff");
      n = cn ? operand_count(cn, ops, 4) : 0;
      checks += 1;
      if (n != 2)
            fail("named iff", "wrong operand count");
      else {
            checks += 2;
            if (vpi_get(vpiType, ops[0]) != vpiNamedEvent)
                  fail("named event", "operand is not a named event");
            if (ops[1] != need("issue4119_clocking_event.i0.g"))
                  fail("named iff", "wrong guard operand");
      }

      vpiHandle cbv = need("issue4119_clocking_event.i0.cb_val");
      vpiHandle cv = cbv ? check_event(cbv, "i0.cb_val") : 0;
      checks += 1;
      if (cv != need("issue4119_clocking_event.i0.d"))
            fail("value-change event", "condition is not the signal operand");

      vpiHandle cbo = need("issue4119_clocking_event.i0.cb_or");
      vpiHandle co = cbo ? check_event(cbo, "i0.cb_or") : 0;
      check_operation(co, vpiEventOrOp, "or root");
      n = co ? operand_count(co, ops, 4) : 0;
      checks += 1;
      if (n != 3)
            fail("or root", "wrong operand count");
      else {
            vpiHandle inner[4];
            int m;
            check_operation(ops[0], vpiNegedgeOp, "or negedge term");
            m = operand_count(ops[0], inner, 2);
            checks += 2;
            if (m != 1 || inner[0] != need("issue4119_clocking_event.i0.clk"))
                  fail("or negedge term", "wrong clock operand");

            check_operation(ops[1], vpiEventOrOp, "explicit-edge union");
            m = operand_count(ops[1], inner, 4);
            checks += 3;
            if (m != 2) {
                  fail("explicit-edge union", "wrong operand count");
            } else {
                  vpiHandle edgeop[2];
                  int k;
                  check_operation(inner[0], vpiPosedgeOp, "edge posedge");
                  check_operation(inner[1], vpiNegedgeOp, "edge negedge");
                  k = operand_count(inner[0], edgeop, 2);
                  if (k != 1
                      || edgeop[0] != need("issue4119_clocking_event.i0.g"))
                        fail("edge posedge", "wrong operand");
                  k = operand_count(inner[1], edgeop, 2);
                  if (k != 1
                      || edgeop[0] != need("issue4119_clocking_event.i0.g"))
                        fail("edge negedge", "wrong operand");
            }

            check_operation(ops[2], vpiIffOp, "or guarded term");
            m = operand_count(ops[2], inner, 4);
            checks += 3;
            if (m != 2)
                  fail("or guarded term", "wrong operand count");
            else {
                  checks += 2;
                  if (inner[0] != need("issue4119_clocking_event.i0.d"))
                        fail("or guarded term", "wrong event operand");
                  if (inner[1] != need("issue4119_clocking_event.i0.en"))
                        fail("or guarded term", "wrong guard operand");
            }
      }

      vpiHandle gcb = need("issue4119_clocking_event.gen.gcb");
      vpiHandle gc = gcb ? check_event(gcb, "gen.gcb") : 0;
      check_operation(gc, vpiPosedgeOp, "generated posedge");
      n = gc ? operand_count(gc, ops, 4) : 0;
      checks += 1;
      if (n != 1 || ops[0] != need("issue4119_clocking_event.clk"))
            fail("generated posedge", "wrong clock operand");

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
      d.tfname = "$prop4119_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
