/* IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3903, part 3 of #3058):
   scan the preserved source cycle-delay operations of an expect
   property's assertion and read back the operator kinds, the source
   operands in written order, the bounds (vpiUnboundedConst for `$'),
   and the exact operand-iterator length. */
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

_Static_assert(vpiUnaryCycleDelayOp == 53, "vpiUnaryCycleDelayOp value");
_Static_assert(vpiCycleDelayOp == 54, "vpiCycleDelayOp value");
_Static_assert(vpiUnboundedConst == 10, "vpiUnboundedConst value");

static int errs = 0;
static int found_fix = 0, found_rng = 0, found_unb = 0, found_unary = 0;

/* The operand iterator of `op' must yield exactly want_n leaves with
   the given source texts, in order, and be exhausted right there. */
static void check_operands_(vpiHandle op, int seq_n,
			    const char*want0, const char*want1,
			    int lo, int hi)
{
      vpiHandle it = vpi_iterate(vpiOperand, op);
      vpiHandle obj;
      int n = 0;
      if (!it) {
	    errs += 1;
	    printf("VPI probe: no operand iterator\n");
	    return;
      }
      /* vpi_scan() frees an exhausted iterator by itself. */
      while ((obj = vpi_scan(it)) != 0) {
	    const char*want;
	    const char*txt;
	    if (vpi_get(vpiType, obj) != vpiConstant) {
		  errs += 1;
		  printf("VPI probe: operand %d is not a leaf constant\n",
			 n);
		  continue;
	    }
	    if (n < seq_n) {
		  want = n == 0 ? want0 : want1;
		  txt = vpi_get_str(vpiDecompile, obj);
		  if (!txt || strcmp(txt, want) != 0) {
			errs += 1;
			printf("VPI probe: sequence operand %d is [%s], want [%s]\n",
			       n, txt ? txt : "(null)", want);
		  }
	    } else {
		  s_vpi_value value;
		  int want_bound = n == seq_n ? lo : hi;
		  if (vpi_get(vpiConstType, obj) == vpiUnboundedConst) {
			if (want_bound != vpiUnboundedConst) errs += 1;
		  } else {
			value.format = vpiIntVal;
			vpi_get_value(obj, &value);
			if (want_bound == vpiUnboundedConst
			    || value.value.integer != want_bound) {
			      errs += 1;
			      printf("VPI probe: bound operand %d is %d, want %d\n",
				     n, value.value.integer, want_bound);
			}
		  }
	    }
	    n += 1;
      }
	if (n != seq_n + 1 + (hi != lo)) {
	    errs += 1;
	    printf("VPI probe: %d operands, want %d\n", n,
		   seq_n + 1 + (hi != lo));
      }
}

static void check_graph_(vpiHandle g, int index)
{
      int op = (int)vpi_get(vpiOpType, g);
      if (op == vpiUnaryCycleDelayOp) {
	    check_operands_(g, 1, "b", 0, 2, 2);
	    found_unary = 1;
      } else if (op == vpiCycleDelayOp) {
	    if (index == 0) {
		  /* `##2': the redundant right bound equals the left. */
		  check_operands_(g, 2, "a", "b", 2, 2);
		  found_fix = 1;
	    } else if (index == 1) {
		  check_operands_(g, 2, "a", "b", 1, 3);
		  found_rng = 1;
	    } else if (index == 3) {
		  check_operands_(g, 2, "a", "b", 1, vpiUnboundedConst);
		  found_unb = 1;
	    } else {
		  errs += 1;
		  printf("VPI probe: unexpected binary delay at assertion %d\n", index);
	    }
      } else {
	    errs += 1;
	    printf("VPI probe: graph root op %d is not a delay\n", op);
      }
}

static PLI_INT32 probe_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle top, it, obj;
      int n = 0;
      (void)name;
      top = vpi_handle_by_name((PLI_BYTE8*)"top", 0);
      if (!top) {
	    errs += 1;
	    printf("VPI probe: no top scope\n");
      } else {
	    it = vpi_iterate(vpiAssertion, top);
	    while (it && (obj = vpi_scan(it)) != 0) {
		  vpiHandle g = vpi_handle(vpiSourceGraph, obj);
		  if (!g) {
			errs += 1;
			printf("VPI probe: assertion %d has no graph\n",
			       n);
			continue;
		  }
		  check_graph_(g, n);
		  n += 1;
	    }
	    if (n != 4) {
		  errs += 1;
		  printf("VPI probe: %d assertions, want 4\n", n);
	    }
      }
      if (errs == 0 && found_fix && found_rng && found_unb
	  && found_unary)
	    printf("VPI DELAY GRAPH PASS\n");
      else {
	    printf("VPI DELAY GRAPH FAIL (fix=%d rng=%d unb=%d unary=%d)\n",
		   found_fix, found_rng, found_unb, found_unary);
	    errs += 1;
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8*)"$t3903_probe";
      d.calltf = probe_calltf;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
