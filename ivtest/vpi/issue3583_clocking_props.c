/* Issue #3583: clocking block default skews, edges, and event through VPI
   (IEEE 1800-2017 37.46, 1800-2023 37.48). Checks vpiClockingEvent,
   vpiInputSkew, vpiOutputSkew, vpiInputEdge, and vpiOutputEdge. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int errors;

static void fail(const char*what, const char*detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
      errors += 1;
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle cb = vpi_handle_by_name(
	    (PLI_BYTE8*)"issue3583_clocking_props.bif.cb", 0);
      if (!cb) {
	    fail("cb", "not found");
      } else {
	    vpiHandle event = vpi_handle(vpiClockingEvent, cb);
	    if (!event) fail("vpiClockingEvent", "null");
	    else if (vpi_get(vpiType, event) != vpiEventControl)
		  fail("vpiClockingEvent", "not a vpiEventControl");
	    else if (vpi_handle(vpiParent, event) != cb)
		  fail("vpiClockingEvent", "parent is not the clocking block");
	    else {
		  vpiHandle cond = vpi_handle(vpiCondition, event);
		  vpiHandle clk = vpi_handle_by_name(
			(PLI_BYTE8*)"issue3583_clocking_props.bif.clk", 0);
		  vpiHandle it = cond ? vpi_iterate(vpiOperand, cond) : 0;
		  vpiHandle op = it ? vpi_scan(it) : 0;
		  if (!cond || vpi_get(vpiType, cond) != vpiOperation
		      || vpi_get(vpiOpType, cond) != vpiPosedgeOp)
			fail("vpiCondition", "not a posedge operation");
		  else if (!op || !clk || op != clk)
			fail("vpiCondition", "posedge operand is not clk");
	    }
	    vpiHandle in_skew = vpi_handle(vpiInputSkew, cb);
	    if (!in_skew) fail("vpiInputSkew", "null");
	    else if (vpi_get(vpiType, in_skew) != vpiDelayControl)
		  fail("vpiInputSkew", "not a delay control");
	    vpiHandle out_skew = vpi_handle(vpiOutputSkew, cb);
	    if (!out_skew) fail("vpiOutputSkew", "null");
	    else if (vpi_get(vpiType, out_skew) != vpiDelayControl)
		  fail("vpiOutputSkew", "not a delay control");
	    if (vpi_get(vpiInputEdge, cb) != vpiNoEdge)
		  fail("vpiInputEdge", "expected vpiNoEdge");
	    if (vpi_get(vpiOutputEdge, cb) != vpiNoEdge)
		  fail("vpiOutputEdge", "expected vpiNoEdge");
      }
      if (errors == 0) {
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
      d.tfname = "$prop3583_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
