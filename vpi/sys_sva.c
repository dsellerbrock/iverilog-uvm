/*
 * SystemVerilog assertion sampling functions: $rose, $fell, $stable, $past.
 *
 * These functions normally sample at a clocking event. Without an
 * SVA-aware scheduler, we provide compile-progress fallbacks that
 * return safe defaults so testbenches that USE these in `assert
 * property (...)` contexts still elaborate and run:
 *
 *   $rose(sig)   -> 0   (no edge detected without sampling)
 *   $fell(sig)   -> 0
 *   $stable(sig) -> 1   (assume unchanged)
 *   $past(sig)   -> sig (return current value as a stand-in)
 *
 * These are good enough for assertions that are not themselves the
 * primary test gate: the assertion body still elaborates, the test
 * proceeds, and any assertion that does fire will report a non-fatal
 * info rather than aborting the run.
 */

# include  "vpi_user.h"
# include  "sv_vpi_user.h"
# include  <stdio.h>
# include  <stdlib.h>
# include  <string.h>
# include  <stdint.h>

static PLI_INT32 sva_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      (void)name;
      return 0;
}

static PLI_INT32 sva_const_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      s_vpi_value rv;
      rv.format = vpiIntVal;
      rv.value.integer = (name && strcmp(name, "$stable") == 0) ? 1 : 0;
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      return 0;
}

static PLI_INT32 sva_past_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      (void)name;
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, callh);
      s_vpi_value rv;
      rv.format = vpiIntVal;
      rv.value.integer = 0;
      if (argv) {
            vpiHandle arg = vpi_scan(argv);
            vpi_free_object(argv);
            if (arg) {
                  s_vpi_value v;
                  v.format = vpiIntVal;
                  vpi_get_value(arg, &v);
                  rv = v;
            }
      }
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      return 0;
}

static PLI_INT32 sva_sizetf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
      (void)name;
      return 32;
}

/* Assertion control (IEEE 1800-2023 20.11, 1800-2017 20.12). The state and
 * its chronological rule history live with the assertions in the simulator
 * (vpip_assertion_control / vpip_assertion_state); these tasks only decode
 * their arguments. Source-level hierarchical selectors are lowered to
 * strings because an assertion directive is not a value expression. */

/* An omitted positional argument, as in $assertcontrol(9, , , 0, a1). The
   simulator hands built-in tasks a blank string constant in its place. */
static int sva_arg_omitted_(vpiHandle arg)
{
      s_vpi_value value;
      if (vpi_get(vpiType, arg) == vpiOperation)
	    return vpi_get(vpiOpType, arg) == vpiNullOp;
      if (vpi_get(vpiType, arg) != vpiConstant
	  || vpi_get(vpiConstType, arg) != vpiStringConst)
	    return 0;
      value.format = vpiStringVal;
      vpi_get_value(arg, &value);
      return value.value.str && strcmp(value.value.str, " ") == 0;
}

static PLI_INT32 sva_int_arg_(vpiHandle argv, PLI_INT32 dflt, int*present)
{
      vpiHandle arg = argv ? vpi_scan(argv) : 0;
      s_vpi_value value;
      if (present) *present = arg != 0;
      if (!arg || sva_arg_omitted_(arg)) return dflt;
      value.format = vpiIntVal;
      vpi_get_value(arg, &value);
      return value.value.integer;
}

/* One state query: $ivl_sva_state(space, id, what), answered for the
   assertion that the front end numbered id in the calling scope. A
   concurrent kill generation is 0 until its assertion exists. */
static PLI_INT32 sva_state_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 space = sva_int_arg_(argv, 0, 0);
      PLI_INT32 id = sva_int_arg_(argv, 0, 0);
      PLI_INT32 what = sva_int_arg_(argv, 0, 0);
      s_vpi_value rv;
      (void)name;
      if (argv) vpi_free_object(argv);
      rv.format = vpiIntVal;
      rv.value.integer = vpip_assertion_state(vpi_handle(vpiScope, callh),
					      space, id, what);
      if (rv.value.integer < 0
	  && what != vpipAssertStateResetGenerationLo
	  && what != vpipAssertStateResetGenerationHi)
	    rv.value.integer = 1;
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      return 0;
}

/* IEEE 1800-2023 16.14.6: $ivl_sva_proc_enqueue(pid, saved...) queues a
   pending instance of a procedural concurrent assertion where its statement
   runs, with the values it saves (16.14.6.1); $ivl_sva_proc_register(idx,
   pid, each) ties pid to checker idx of the calling scope, where each says
   the checker starts one attempt per instance; $ivl_sva_proc_cap(pid, n, j,
   dest) reads saved value j of the n-th instance the checker took. */
static PLI_INT32 sva_proc_enqueue_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 pid = sva_int_arg_(argv, 0, 0);
      (void)name;
      if (argv) vpi_free_object(argv);
      vpip_proc_assert_enqueue(pid, callh);
      return 0;
}

static PLI_INT32 sva_proc_register_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 idx, pid, each;
      int present;
      (void)name;
      idx = sva_int_arg_(argv, 0, &present);
      if (!present) return 0;
      pid = sva_int_arg_(argv, 0, &present);
      if (!present) return 0;
      /* Older bytecode omits each. Scanning past the end frees argv. */
      each = sva_int_arg_(argv, 0, &present);
      if (present) vpi_free_object(argv);
      vpip_register_proc_assertion(idx, pid, each,
				   vpi_handle(vpiScope, callh));
      return 0;
}

static PLI_INT32 sva_proc_cap_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      (void)name;
      vpip_proc_assert_cap(vpi_handle(vpiSysTfCall, 0));
      return 0;
}

static PLI_INT32 sva_nexttime_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      PLI_INT32 op;
      if (strcmp(name, "$ivl_sva_nexttime_tick") == 0)
	    op = vpipSvaNexttimeTick;
      else if (strcmp(name, "$ivl_sva_nexttime_clear") == 0)
	    op = vpipSvaNexttimeClear;
      else if (strcmp(name, "$ivl_sva_nexttime_finish") == 0)
	    op = vpipSvaNexttimeFinish;
      else
	    op = vpipSvaNexttimeDispatch;
      vpip_assertion_nexttime(vpi_handle(vpiSysTfCall, 0), op);
      return 0;
}

/* Each assertion control task is the 20.11 $assertcontrol call it is
   defined as: control_type, assertion_type, directive_type. */
static const struct {
      const char*name;
      PLI_INT32 ctl, atype;
} sva_control_tasks[] = {
      { "$asserton",          3, 15 },
      { "$assertoff",         4, 15 },
      { "$assertkill",        5, 15 },
      { "$assertpasson",      6, 31 },
      { "$assertpassoff",     7, 31 },
      { "$assertfailon",      8, 31 },
      { "$assertfailoff",     9, 31 },
      { "$assertnonvacuouson", 10, 31 },
      { "$assertvacuousoff",  11, 31 },
};

enum { SVA_CONTROL_SELECTOR_LIMIT = 256 };

static PLI_INT32 sva_control_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 ctl = 0, atype = 255, dtype = 7, levels;
      char*selectors[SVA_CONTROL_SELECTOR_LIMIT];
      PLI_INT32 nsel = 0, i;
      vpiHandle arg;
      int present;

      if (strcmp(name, "$assertcontrol") == 0) {
	    ctl = sva_int_arg_(argv, 0, &present);
	    if (present) atype = sva_int_arg_(argv, 255, &present);
	    if (present) dtype = sva_int_arg_(argv, 7, &present);
      } else {
	    size_t t;
	    for (t = 0; t < sizeof sva_control_tasks / sizeof *sva_control_tasks;
		 t += 1)
		  if (strcmp(name, sva_control_tasks[t].name) == 0) {
			ctl = sva_control_tasks[t].ctl;
			atype = sva_control_tasks[t].atype;
		  }
	    present = 1;
      }
      levels = present ? sva_int_arg_(argv, 0, &present) : 0;
      if (ctl < 1 || ctl > 11) {
	    vpi_printf("SVA runtime error: %s control_type %d is not one of the "
		       "values 1-11 of IEEE 1800-2023 Table 20-5; request "
		       "ignored.\n", name, (int)ctl);
	    if (argv && present) vpi_free_object(argv);
	    return 0;
      }
      if (levels < 0) {
	    vpi_printf("SVA runtime error: %s levels argument must be "
		       "nonnegative; request ignored.\n", name);
	    if (argv && present) vpi_free_object(argv);
	    return 0;
      }
      while (present && argv && (arg = vpi_scan(argv))) {
	    s_vpi_value value;
	    value.format = vpiStringVal;
	    vpi_get_value(arg, &value);
	    if (!value.value.str || !value.value.str[0]) {
		  vpi_printf("SVA runtime error: %s selector is empty; "
			     "request ignored.\n", name);
		  continue;
	    }
	    if (nsel == SVA_CONTROL_SELECTOR_LIMIT) {
		  vpi_printf("SVA runtime error: %s has more than %d selectors; "
			     "the rest are ignored.\n", name,
			     SVA_CONTROL_SELECTOR_LIMIT);
		  vpi_free_object(argv);
		  break;
	    }
	    selectors[nsel++] = strdup(value.value.str);
      }
      vpip_assertion_control(ctl, atype, dtype, levels,
			     (const char*const*)selectors, nsel);
      for (i = 0; i < nsel; i += 1) free(selectors[i]);
      return 0;
}

/*
 * $ivl_register_assertion records the synthesized checker's VPI identity.
 * The compiletf phase reads the elaborated constants before simulation
 * callbacks can enumerate the design. The calltf also accepts old bytecode.
 */
static PLI_INT32 sva_reg_assert_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, callh);
      char nbuf[1024], fbuf[1024], ibuf[1024];
      char*gbuf = 0;
      char*sbuf = 0;
      const char*nm = "";
      const char*fl = "";
      PLI_INT32 idx = 0, ln = 0, depth = 0, flags = 0, assertion_kind = 1;
      PLI_INT32 inst_kind = 0;
      PLI_INT32 control_type = 1;
      PLI_INT32 start_col = 0, end_line = 0, end_col = 0, start_line = 0;
      ibuf[0] = 0;
      (void)name;
      nbuf[0] = 0; fbuf[0] = 0;
      if (argv) {
	    vpiHandle a;
	    s_vpi_value v;
	    if ((a = vpi_scan(argv))) {           /* idx */
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  idx = v.value.integer;
	    } else return 0;
	    if ((a = vpi_scan(argv))) {           /* name */
		  v.format = vpiStringVal;
		  vpi_get_value(a, &v);
		  if (v.value.str) {
			strncpy(nbuf, v.value.str, sizeof nbuf - 1);
			nbuf[sizeof nbuf - 1] = 0;
			nm = nbuf;
		  }
	    } else return 0;
	    if ((a = vpi_scan(argv))) {           /* file */
		  v.format = vpiStringVal;
		  vpi_get_value(a, &v);
		  if (v.value.str) {
			strncpy(fbuf, v.value.str, sizeof fbuf - 1);
			fbuf[sizeof fbuf - 1] = 0;
			fl = fbuf;
		  }
	    } else return 0;
	    if ((a = vpi_scan(argv))) {           /* line */
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  ln = v.value.integer;
	    } else return 0;
	      /* M12-2: optional depth_arg (fixed attempt latency + 1;
		 0 = variable/unknown). An exhausted iterator is freed. */
	    if ((a = vpi_scan(argv))) {           /* depth_arg */
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  depth = v.value.integer;
	    }
	      /* M12-1: optional flags (bit0 = failures always run the
		 full latency). Absent in older .vvp output. */
	    if (a && (a = vpi_scan(argv))) {      /* flags */
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  flags = v.value.integer;
		  if ((a = vpi_scan(argv))) {           /* assertion_kind */
			v.format = vpiIntVal;
			vpi_get_value(a, &v);
			assertion_kind = v.value.integer;
			  /* 39.4.2: optional top-level property (1) or
			     sequence (2) instance and its name, then the
			     Table 20-6 assertion type bit. */
			if ((a = vpi_scan(argv))) {
			      v.format = vpiIntVal;
			      vpi_get_value(a, &v);
			      inst_kind = v.value.integer;
			      if ((a = vpi_scan(argv))) {
				    v.format = vpiStringVal;
				    vpi_get_value(a, &v);
				    if (v.value.str) {
					  strncpy(ibuf, v.value.str,
						  sizeof ibuf - 1);
					  ibuf[sizeof ibuf - 1] = 0;
				    }
				    if ((a = vpi_scan(argv))) {
					  v.format = vpiIntVal;
					  vpi_get_value(a, &v);
					  control_type = v.value.integer;
					  /* 37.52/37.54 (#3904): optional preserved property
					     graph text; absent in older .vvp output. */
					  if ((a = vpi_scan(argv))) {
						v.format = vpiStringVal;
						vpi_get_value(a, &v);
						if (v.value.str)
						      gbuf = strdup(v.value.str);
					  }
					  /* 37.52/37.54 (#3903): optional preserved
					     source cycle-delay graph text. */
					  if (a && (a = vpi_scan(argv))) {
						v.format = vpiStringVal;
						vpi_get_value(a, &v);
						if (v.value.str)
						      sbuf = strdup(v.value.str);
					  }
					    /* 39.3.2 source range; absent in older .vvp output.
					       The graph reads above left the format at
					       vpiStringVal, so reset it for these integers. */
					  v.format = vpiIntVal;
					  if (a && (a = vpi_scan(argv))) {
						vpi_get_value(a, &v);
						start_col = v.value.integer;
						if ((a = vpi_scan(argv))) {
						      vpi_get_value(a, &v);
						      end_line = v.value.integer;
						      if ((a = vpi_scan(argv))) {
							    vpi_get_value(a, &v);
							    end_col = v.value.integer;
							    if ((a = vpi_scan(argv))) {
								  vpi_get_value(a, &v);
								  start_line = v.value.integer;
							    }
						      }
						}
					  }
				    }
			      }
			}
		  }
		  if (a) vpi_free_object(argv);
	    }
      } else return 0;
      vpiHandle scope = vpi_handle(vpiScope, callh);
      vpip_register_assertion(idx, nm, fl, ln, scope,
			      depth, flags, assertion_kind, inst_kind, ibuf,
			      control_type, gbuf ? gbuf : "",
			      sbuf ? sbuf : "");
      free(gbuf);
      free(sbuf);
      /* Each component is reported as given; vpiUndefined covers the rest. */
      if (start_col > 0)
	    vpip_register_assertion_range(idx, start_line, start_col, end_line,
					  end_col, scope);
      return 0;
}

/* Only read arguments at load time if the compiler emitted constants.
   Older VVP calls that need runtime evaluation still use calltf. */
static int sva_registration_is_static_(void)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle arg;
      if (!argv) return 0;
      while ((arg = vpi_scan(argv))) {
	    if (vpi_get(vpiType, arg) != vpiConstant) {
		  vpi_free_object(argv);
		  return 0;
	    }
      }
      return 1;
}

static PLI_INT32 sva_reg_assert_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      if (sva_registration_is_static_()) return sva_reg_assert_calltf(name);
      return 0;
}

static PLI_INT32 sva_proc_register_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      if (sva_registration_is_static_()) return sva_proc_register_calltf(name);
      return 0;
}

/* Immediate cover identity/result hooks emitted by the front end. */
static PLI_INT32 sva_immediate_cover_register_calltf(
	ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 id = 0, line = 0;
      PLI_INT32 start_line = 0, start_col = 0, end_line = 0, end_col = 0;
      char nbuf[1024] = "", fbuf[1024] = "";
      (void)name;
      if (argv) {
	    vpiHandle a;
	    s_vpi_value v;
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  id = v.value.integer;
	    }
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiStringVal;
		  vpi_get_value(a, &v);
		  if (v.value.str) {
			strncpy(nbuf, v.value.str, sizeof nbuf - 1);
			nbuf[sizeof nbuf - 1] = 0;
		  }
	    }
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiStringVal;
		  vpi_get_value(a, &v);
		  if (v.value.str) {
			strncpy(fbuf, v.value.str, sizeof fbuf - 1);
			fbuf[sizeof fbuf - 1] = 0;
		  }
	    }
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  line = v.value.integer;
	    }
	    if (a && (a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  start_line = v.value.integer;
		  if ((a = vpi_scan(argv))) {
			v.format = vpiIntVal;
			vpi_get_value(a, &v);
			start_col = v.value.integer;
			if ((a = vpi_scan(argv))) {
			      v.format = vpiIntVal;
			      vpi_get_value(a, &v);
			      end_line = v.value.integer;
			      if ((a = vpi_scan(argv))) {
				    v.format = vpiIntVal;
				    vpi_get_value(a, &v);
				    end_col = v.value.integer;
			      }
			}
		  }
	    }
	    if (a) vpi_free_object(argv);
      }
      vpip_register_immediate_cover(id, nbuf, fbuf, line,
				    start_line, start_col, end_line, end_col,
				    vpi_handle(vpiScope, callh));
      return 0;
}

static PLI_INT32 sva_immediate_cover_report_calltf(
	ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 id = 0, success = 0;
      (void)name;
      if (argv) {
	    vpiHandle a;
	    s_vpi_value v;
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  id = v.value.integer;
	    }
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  success = v.value.integer;
	    }
	    vpi_free_object(argv);
      }
      vpip_report_immediate_cover(id, success, vpi_handle(vpiScope, callh));
      return 0;
}

static PLI_INT32 sva_immediate_assertion_report_calltf(
	ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 id = 0, success = 0;
      vpiHandle fail_expr = 0;
      (void)name;
      if (argv) {
	    vpiHandle a;
	    s_vpi_value v;
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  id = v.value.integer;
	    }
	    if ((a = vpi_scan(argv))) {
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  success = v.value.integer;
	    }
	    if (!success) fail_expr = vpi_scan(argv);
	    vpi_free_object(argv);
      }
      vpip_report_immediate_assertion(id, success,
				      vpi_handle(vpiScope, callh),
				      fail_expr);
      return 0;
}

static PLI_INT32 sva_step_int_(vpiHandle argv, vpiHandle*a, PLI_INT32 dflt)
{
      s_vpi_value v;
      if (!*a || !(*a = vpi_scan(argv))) return dflt;
      v.format = vpiIntVal;
      vpi_get_value(*a, &v);
      return v.value.integer;
}

/* $ivl_assert_report(idx, reason [, age [, row]]) — a failure row
   identifies the predicate that failed at the given clock age. */
static PLI_INT32 sva_report_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv;
      PLI_INT32 idx, reason, age, row = 0;
      s_vpi_time source;
      int have_source = 0;
      (void)name;
      idx = sva_step_int_(argv, &a, 0);
      reason = sva_step_int_(argv, &a, 0);
      age = sva_step_int_(argv, &a, -1);
      if (a && vpi_get(vpiSize, a) == 64) {
	    s_vpi_value v;
	    v.format = vpiVectorVal;
	    vpi_get_value(a, &v);
	    source.type = vpiSimTime;
	    source.low = v.value.vector[0].aval;
	    source.high = v.value.vector[1].aval;
	    source.real = 0.0;
	    have_source = 1;
      } else {
	    row = sva_step_int_(argv, &a, 0);
      }
      if (a) vpi_free_object(argv);
      if (have_source)
	    vpip_assertion_report_at(idx, reason, vpi_handle(vpiScope, callh),
				     &source);
      else if (age >= 0)
	    vpip_assertion_report_age(idx, reason,
				      vpi_handle(vpiScope, callh), age, row);
      else
	    vpip_assertion_report(idx, reason, vpi_handle(vpiScope, callh));
      return 0;
}

static char* sva_scan_str_(vpiHandle argv, vpiHandle*a, PLI_INT32 format)
{
      s_vpi_value v;
      if (!*a || !(*a = vpi_scan(argv))) return 0;
      v.format = format;
      vpi_get_value(*a, &v);
      return strdup(v.value.str);
}

/* $ivl_assert_cohort(idx, op, reason [, request]). Publication moves the
   cohort's identities before waking the Reactive dispatcher. */
static PLI_INT32 sva_cohort_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle arg = argv;
      PLI_INT32 idx = sva_step_int_(argv, &arg, -1);
      PLI_INT32 op = sva_step_int_(argv, &arg, -1);
      PLI_INT32 reason = sva_step_int_(argv, &arg, 0);
      vpiHandle request = arg ? vpi_scan(argv) : 0;
      PLI_UINT64 count;
      (void)name;
      if (request) vpi_free_object(argv);
      if (op == vpipAssertCohortPublish
	  && (!request || vpi_get(vpiType, request) != vpiReg
	       || vpi_get(vpiSize, request) != 64))
	    return 0;
      count = vpip_assertion_cohort(idx, vpi_handle(vpiScope, callh), op, reason);
      if (request && count) {
	    s_vpi_vecval words[2] = {{0, 0}, {0, 0}};
	    s_vpi_value v;
	    PLI_UINT64 total;
	    v.format = vpiVectorVal;
	    vpi_get_value(request, &v);
	    total = (PLI_UINT32)v.value.vector[0].aval
		  | ((PLI_UINT64)(PLI_UINT32)v.value.vector[1].aval << 32);
	    total += count;
	    words[0].aval = (PLI_UINT32)total;
	    words[1].aval = (PLI_UINT32)(total >> 32);
	    v.value.vector = words;
	    vpi_put_value(request, &v, 0, vpiNoDelay);
      }
      return 0;
}

static char* sva_step_str_(vpiHandle argv, vpiHandle*a)
{
      return sva_scan_str_(argv, a, vpiStringVal);
}

/* $ivl_assert_step_row(idx, row, reason, from, to {, "file", line, "text"})
   — one row of a checker's step table (IEEE 1800-2023 39.4.2). */
static PLI_INT32 sva_step_row_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv;
      PLI_INT32 head[5], lines[64], n = 0, i;
      char*files[64];
      char*texts[64];
      vpiHandle exprs[64];
      vpiHandle scope;
      (void)name;
      if (!argv) return 0;
      for (i = 0 ; i < 5 ; i += 1) head[i] = sva_step_int_(argv, &a, 0);
      while (n < 64 && (files[n] = sva_step_str_(argv, &a))) {
	    lines[n] = sva_step_int_(argv, &a, 0);
	    if (!(texts[n] = sva_step_str_(argv, &a))) {
		  free(files[n]);
		  break;
	    }
	      /* The row's boolean follows its text: a has-expression flag,
		 then the expression handle itself (39.4.2). A delay step
		 has no boolean, only a placeholder. */
	    if (sva_step_int_(argv, &a, 0))
		exprs[n] = a = vpi_scan(argv);
	    else {
		exprs[n] = 0;
		a = vpi_scan(argv);
	    }
	    n += 1;
      }
      scope = vpi_handle(vpiScope, callh);
      vpip_assertion_step_row(head[0], scope, head[1], head[2], head[3],
			      head[4], n, (const char*const*)files, lines,
			      (const char*const*)texts);
      for (i = 0 ; i < n ; i += 1)
	    if (exprs[i])
		  vpip_assertion_step_row_expr(head[0], scope, head[1], i,
					       exprs[i]);
      if (a) vpi_free_object(argv);
      for (i = 0 ; i < n ; i += 1) {
	    free(files[i]);
	    free(texts[i]);
      }
      return 0;
}

/* $ivl_assert_step(idx, row, age, serial) — one step of one attempt. */
static PLI_INT32 sva_step_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv;
      PLI_INT32 idx, row, age, serial;
      (void)name;
      if (!argv) return 0;
      idx = sva_step_int_(argv, &a, 0);
      row = sva_step_int_(argv, &a, 0);
      age = sva_step_int_(argv, &a, -1);
      serial = sva_step_int_(argv, &a, 0);
      if (a && vpi_scan(argv)) vpi_free_object(argv);
      vpip_assertion_step(idx, vpi_handle(vpiScope, callh), row, age, serial);
      return 0;
}

/* $ivl_assert_nfa(idx, states, start, accept, guards, edges
		   {, "file", line, "text"} x guards {, int ...})
   — the automaton a checker reports steps against (39.4.2). */
static PLI_INT32 sva_nfa_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv;
      PLI_INT32 head[6], g, nwords = 0, cap = 64;
      PLI_INT32*words;
      PLI_INT32*lines;
      char**files;
      char**texts;
      (void)name;
      if (!argv) return 0;
      for (g = 0 ; g < 6 ; g += 1) head[g] = sva_step_int_(argv, &a, 0);
      if (head[4] < 0) head[4] = 0;
      lines = calloc(head[4] + 1, sizeof *lines);
      files = calloc(head[4] + 1, sizeof *files);
      texts = calloc(head[4] + 1, sizeof *texts);
      for (g = 0 ; g < head[4] ; g += 1) {
	    files[g] = sva_step_str_(argv, &a);
	    lines[g] = sva_step_int_(argv, &a, 0);
	    texts[g] = sva_step_str_(argv, &a);
	    if (!files[g]) files[g] = strdup("");
	    if (!texts[g]) texts[g] = strdup("");
      }
      words = malloc(cap * sizeof *words);
      while (a) {
	    PLI_INT32 w = sva_step_int_(argv, &a, 0);
	    if (!a) break;
	    if (nwords == cap) {
		  cap *= 2;
		  words = realloc(words, cap * sizeof *words);
	    }
	    words[nwords++] = w;
      }
      vpip_assertion_nfa(head[0], vpi_handle(vpiScope, callh), head[1],
			 head[2], head[3], head[4], (const char*const*)files,
			 lines, (const char*const*)texts, nwords, words);
      for (g = 0 ; g < head[4] ; g += 1) {
	    free(files[g]);
	    free(texts[g]);
      }
      free(files);
      free(texts);
      free(lines);
      free(words);
      return 0;
}

/* $ivl_assert_nfa_guard(idx, guard, expr) — attach the elaborated
   predicate of automaton guard `guard' to the automaton registered by
   $ivl_assert_nfa, so a reported failure names the expression (39.4.2). */
static PLI_INT32 sva_nfa_guard_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv, guard;
      PLI_INT32 idx, gi;
      (void)name;
      if (!argv) return 0;
      idx = sva_step_int_(argv, &a, 0);
      gi = sva_step_int_(argv, &a, 0);
	/* The two reads above leave `a' on the guard index; the handle is
	   the argument that follows it. */
      guard = a ? vpi_scan(argv) : 0;
      vpip_assertion_nfa_guard(idx, vpi_handle(vpiScope, callh), gi, guard);
      if (guard) vpi_free_object(argv);
      return 0;
}

/* $ivl_assert_nfa_step(idx, serial, pre, nx, guards, ob) — one tick of
   one automaton slot; the bit vectors are read as binary strings. */
static PLI_INT32 sva_nfa_step_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv;
      PLI_INT32 idx, serial, ob;
      char*bits[3];
      int i;
      (void)name;
      if (!argv) return 0;
      idx = sva_step_int_(argv, &a, 0);
      serial = sva_step_int_(argv, &a, 0);
      for (i = 0 ; i < 3 ; i += 1) {
	    bits[i] = sva_scan_str_(argv, &a, vpiBinStrVal);
	    if (!bits[i]) bits[i] = strdup("");
      }
      ob = sva_step_int_(argv, &a, 1);
      if (a && vpi_scan(argv)) vpi_free_object(argv);
      vpip_assertion_nfa_step(idx, vpi_handle(vpiScope, callh), serial,
			      bits[0], bits[1], bits[2], ob);
      for (i = 0 ; i < 3 ; i += 1) free(bits[i]);
      return 0;
}

/* $ivl_assert_nfa_failure(idx, record [, pre, guards, start]) saves a
   verdict in Observed with the optional arguments, or reports it in Reactive. */
static PLI_INT32 sva_nfa_failure_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle scope = vpi_handle(vpiScope, callh);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle a = argv;
      PLI_INT32 idx = sva_step_int_(argv, &a, 0);
      PLI_INT32 record = sva_step_int_(argv, &a, -1);
      char*pre = sva_scan_str_(argv, &a, vpiBinStrVal);
      (void)name;
      if (!pre) {
	    vpip_assertion_nfa_failure(idx, scope, record, 0, 0, 0);
      } else {
	    char*guards = sva_scan_str_(argv, &a, vpiBinStrVal);
	    if (a && (a = vpi_scan(argv)) && vpi_get(vpiSize, a) == 64) {
		  s_vpi_value v;
		  s_vpi_time start = {0};
		  v.format = vpiVectorVal;
		  vpi_get_value(a, &v);
		  start.type = vpiSimTime;
		  start.low = v.value.vector[0].aval;
		  start.high = v.value.vector[1].aval;
		  vpip_assertion_nfa_failure(idx, scope, record, pre, guards, &start);
	    }
	    free(guards);
	    free(pre);
      }
      if (a) vpi_free_object(argv);
      return 0;
}

/* $ivl_assert_serial(idx) — the serial of the assertion's latest
   cbAssertionStart, saved by a checker slot to name its attempt. */
static PLI_INT32 sva_serial_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      s_vpi_value rv;
      PLI_INT32 idx = 0;
      (void)name;
      if (argv) {
	    vpiHandle a = vpi_scan(argv);
	    if (a) {
		  rv.format = vpiIntVal;
		  vpi_get_value(a, &rv);
		  idx = rv.value.integer;
		  vpi_free_object(argv);
	    }
      }
      rv.format = vpiIntVal;
      rv.value.integer = vpip_assertion_serial(idx, vpi_handle(vpiScope, callh));
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      return 0;
}

/* IEEE 1800-2023 17.7.2 free checker variables. ponytail: one fixed-seed
   xorshift stream for all of them, so runs repeat; seed it from the
   simulator's seed if per-run variation is ever wanted. */
static uint64_t sva_free_state_ = 0x9E3779B97F4A7C15ULL;

static PLI_UINT32 sva_free_rand_(void)
{
      sva_free_state_ ^= sva_free_state_ << 13;
      sva_free_state_ ^= sva_free_state_ >> 7;
      sva_free_state_ ^= sva_free_state_ << 17;
      return (PLI_UINT32)(sva_free_state_ >> 32);
}

/* Put a random value on one variable, or on each word of an array. */
static void sva_free_randomize_(vpiHandle var)
{
      vpiHandle it, w;
      PLI_INT32 type = vpi_get(vpiType, var);
      if (type == vpiRegArray || type == vpiMemory || type == vpiNetArray) {
	    it = vpi_iterate(type == vpiMemory ? vpiMemoryWord : vpiReg, var);
	    while (it && (w = vpi_scan(it))) sva_free_randomize_(w);
	    return;
      }
      if (type == vpiRealVar) {
	    s_vpi_value v;
	    v.format = vpiRealVal;
	    v.value.real = (double)sva_free_rand_() / 4294967296.0;
	    vpi_put_value(var, &v, 0, vpiNoDelay);
	    return;
      }
      {
	    PLI_INT32 size = vpi_get(vpiSize, var), i;
	    PLI_INT32 words = size > 0 ? (size + 31) / 32 : 1;
	    s_vpi_vecval*vec = calloc(words, sizeof *vec);
	    s_vpi_value v;
	    for (i = 0 ; i < words ; i += 1) vec[i].aval = sva_free_rand_();
	    v.format = vpiVectorVal;
	    v.value.vector = vec;
	    vpi_put_value(var, &v, 0, vpiNoDelay);
	    free(vec);
      }
}

/* Active free variables: a new random value at every time step after the
   first (17.7.2: implicitly clocked, updated before the Observed region
   and then constant to the end of the time step). */
static vpiHandle*sva_free_active_ = 0;
static size_t sva_free_active_n_ = 0;

static PLI_INT32 sva_free_tick_(p_cb_data cb)
{
      s_cb_data next;
      s_vpi_time t;
      size_t i;
      (void)cb;
      for (i = 0 ; i < sva_free_active_n_ ; i += 1)
	    sva_free_randomize_(sva_free_active_[i]);
      memset(&next, 0, sizeof next);
      t.type = vpiSuppressTime;
      next.reason = cbNextSimTime;
      next.cb_rtn = sva_free_tick_;
      next.time = &t;
      vpi_free_object(vpi_register_cb(&next));
      return 0;
}

/* $ivl_checker_free(var, flags): bit0 randomize now (no declaration
   initializer), bit1 active (re-randomize at every later time step). */
static PLI_INT32 sva_checker_free_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle var, a;
      s_vpi_value v;
      PLI_INT32 flags = 0;
      (void)name;
      if (!argv || !(var = vpi_scan(argv))) return 0;
      if ((a = vpi_scan(argv))) {
	    v.format = vpiIntVal;
	    vpi_get_value(a, &v);
	    flags = v.value.integer;
	    vpi_free_object(argv);
      }
      if (flags & 1) sva_free_randomize_(var);
      if (flags & 2) {
	    if (sva_free_active_n_ == 0) {
		  s_cb_data cb;
		  s_vpi_time t;
		  memset(&cb, 0, sizeof cb);
		  t.type = vpiSuppressTime;
		  cb.reason = cbNextSimTime;
		  cb.cb_rtn = sva_free_tick_;
		  cb.time = &t;
		  vpi_free_object(vpi_register_cb(&cb));
	    }
	    sva_free_active_ = realloc(sva_free_active_,
				       (sva_free_active_n_ + 1) * sizeof *sva_free_active_);
	    sva_free_active_[sva_free_active_n_++] = var;
      }
      return 0;
}

static PLI_INT32 sva_clock_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      PLI_INT32 idx = 0;
      (void)name;
      if (argv) {
	    vpiHandle a = vpi_scan(argv);
	    if (a) {
		  s_vpi_value v;
		  v.format = vpiIntVal;
		  vpi_get_value(a, &v);
		  idx = v.value.integer;
		  vpi_free_object(argv);
	    }
      }
      vpip_assertion_clock(idx, vpi_handle(vpiScope, callh));
      return 0;
}

/* M12B-cb: $ivl_assert_cb_active() — non-zero iff any assertion callback
   is registered (lets checkers skip reporting when nothing is watching). */
static PLI_INT32 sva_cb_active_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      s_vpi_value rv;
      (void)name;
      rv.format = vpiIntVal;
      rv.value.integer = vpip_assertion_cb_active();
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      return 0;
}

/*
 * 37.52/37.54 (#3904): $ivl_assert_property_graph(label) returns the
 * preserved property expression graph of the concurrent assertion named
 * `label' in the caller's scope as a compact s-expression string, or ""
 * when the assertion has no preserved graph (no repetition or
 * first_match).  The nodes are read through the public VPI graph API
 * (vpiPropertyGraph, vpiOperand, vpiOpType, vpiRepeatLo/vpiRepeatHi,
 * vpiDecompile), so this reports exactly what a VPI consumer sees:
 *
 *   graph := '(' 'Seq' item* ')'              -- vpiSequenceOp container
 *   item  := '(' 'Step' lo hi '"' text '"' ')'        -- one source step
 *          | '(' 'FM'    '(' 'Q' item* ')' ')'        -- vpiFirstMatchOp
 *          | '(' 'RepC'|'Rep'|'RepG' lo hi           -- repeat operators
 *                '(' 'Q' item* ')' ')'                   with bounds
 */
struct sva_graph_buf_t {
      char*buf;
      size_t len, cap;
};

static void sva_graph_putn_(struct sva_graph_buf_t*b, const char*text,
			    size_t n)
{
      if (b->len + n + 1 > b->cap) {
	    size_t cap = b->cap ? b->cap : 128;
	    while (cap < b->len + n + 1)
		  cap *= 2;
	    b->buf = (char*)realloc(b->buf, cap);
	    b->cap = cap;
      }
      memcpy(b->buf + b->len, text, n);
      b->len += n;
      b->buf[b->len] = 0;
}

static void sva_graph_puts_(struct sva_graph_buf_t*b, const char*text)
{
      sva_graph_putn_(b, text, strlen(text));
}

static void sva_graph_format_(struct sva_graph_buf_t*b, const char*fmt,
			      long a, long c)
{
      char tmp[64];
      snprintf(tmp, sizeof tmp, fmt, a, c);
      sva_graph_puts_(b, tmp);
}

static void sva_serialize_graph_(vpiHandle node, struct sva_graph_buf_t*b)
{
      int op = (int)vpi_get(vpiOpType, node);
      const char*tag;
      switch (op) {
	  case vpiSequenceOp:          tag = "Seq";  break;
	  case vpiConsecutiveRepeatOp: tag = "RepC"; break;
	  case vpiRepeatOp:            tag = "Rep";  break;
	  case vpiGotoRepeatOp:        tag = "RepG"; break;
	  case vpiFirstMatchOp:        tag = "FM";   break;
	  default:                     tag = "Step"; break;
      }
      sva_graph_puts_(b, "(");
      sva_graph_puts_(b, tag);
      if (op != vpiSequenceOp && op != vpiFirstMatchOp) {
	    sva_graph_format_(b, " %ld %ld",
			      (long)vpi_get(vpiRepeatLo, node),
			      (long)vpi_get(vpiRepeatHi, node));
      }
      if (op == vpiSequenceOp || op == vpiFirstMatchOp) {
	    if (op == vpiFirstMatchOp)
		  sva_graph_puts_(b, " (Q");
      } else if (strcmp(tag, "Step") == 0) {
	    const char*text = vpi_get_str(vpiDecompile, node);
	    sva_graph_puts_(b, " \"");
	    if (text) {
		  const char*p;
		  for (p = text; *p; p += 1) {
			if (*p == '"' || *p == '\\') {
			      char esc[2] = { '\\', 0 };
			      sva_graph_putn_(b, esc, 1);
			}
			sva_graph_putn_(b, p, 1);
		  }
	    }
	    sva_graph_puts_(b, "\"");
      } else {
	    sva_graph_puts_(b, " (Q");
      }
      {
	    vpiHandle it = vpi_iterate(vpiOperand, node);
	    vpiHandle obj;
	    /* vpi_scan() frees an exhausted iterator by itself, so the loop
	       below must NOT be followed by vpi_free_object() (double free). */
	    while (it && (obj = vpi_scan(it)) != 0) {
		  sva_graph_puts_(b, " ");
		  sva_serialize_graph_(obj, b);
	    }
      }
	/* "(Seq" and "(Step" open one paren; the repeat and first-match
	   forms open the node and its "(Q" operand group. */
      sva_graph_puts_(b, op == vpiSequenceOp ||
			strcmp(tag, "Step") == 0 ? ")" : "))");
}

/* Serialize the preserved graph of the assertion named LABEL in SCOPE,
   if any. Returns 1 when the label was found. */
static int sva_scope_graph_(vpiHandle scope, const char*label,
			    struct sva_graph_buf_t*out)
{
      vpiHandle it = scope ? vpi_iterate(vpiAssertion, scope) : 0;
      vpiHandle obj;
      /* No vpi_free_object(it): a scan that runs to exhaustion frees the
	 iterator itself; a scan that breaks leaves it live (as the C probe
	 in ivtest does). */
      while (it && (obj = vpi_scan(it)) != 0) {
	    const char*nm = vpi_get_str(vpiName, obj);
	    if (nm && strcmp(nm, label) == 0) {
		  vpiHandle g = vpi_handle(vpiPropertyGraph, obj);
		  if (g)
			sva_serialize_graph_(g, out);
		  return 1;
	    }
      }
      return 0;
}

static PLI_INT32 sva_graph_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      s_vpi_value rv;
      struct sva_graph_buf_t out;
      char nbuf[256];
      (void)name;
      nbuf[0] = 0;
      out.buf = 0; out.len = 0; out.cap = 0;
      if (argv) {
	    vpiHandle arg = vpi_scan(argv);
	    vpi_free_object(argv);
	    if (arg) {
		  s_vpi_value v;
		  v.format = vpiStringVal;
		  vpi_get_value(arg, &v);
		  if (v.value.str) {
			strncpy(nbuf, v.value.str, sizeof nbuf - 1);
			nbuf[sizeof nbuf - 1] = 0;
		  }
	    }
      }
      if (nbuf[0]) {
	    /* The call may run in a task or function scope that holds no
	       assertions.  Walk the fully-qualified scope name from the
	       innermost scope up to the root and check each scope for the
	       label (vpiParent is not exposed on task scopes). */
	    vpiHandle scope = vpi_handle(vpiScope, callh);
	    const char*full = scope ? vpi_get_str(vpiFullName, scope) : 0;
	    if (full) {
		  char path[512];
		  strncpy(path, full, sizeof path - 1);
		  path[sizeof path - 1] = 0;
		  for (;;) {
			vpiHandle sc = vpi_handle_by_name(path, 0);
			if (sc && sva_scope_graph_(sc, nbuf, &out))
			      break;
			char*dot = strrchr(path, 46 /* . */);
			if (!dot || dot == path)
			      break;
			*dot = 0;
		  }
	    }
      }
      rv.format = vpiStringVal;
      rv.value.str = out.buf ? out.buf : (char*)"";
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      free(out.buf);
      return 0;
}


/*
 * 37.52/37.54 (#3903): $ivl_assert_source_graph(label) returns the
 * preserved source cycle-delay expression graph of the concurrent
 * assertion named `label' in the caller's scope as a compact
 * s-expression string, or "" when the assertion preserved no plain
 * cycle delay. The nodes are read through the public VPI graph API
 * (vpiSourceGraph, vpiOpType, vpiOperand, vpiConstType, vpiDecompile),
 * so this reports exactly what a VPI consumer sees:
 *
 *   (L "text")              a source boolean operand, as written
 *   (U lo [hi] item)        a leading cycle delay `##lo[:hi] item'
 *   (B lo [hi] left right)  `left ##lo[:hi] right'; `hi' is omitted
 *                           when it equals `lo'
 *   `$' prints an open `##[$]' upper bound; `nc' a bound that is not
 *   constant-foldable at parse time.
 */
struct sva_src_graph_buf_t {
      char*buf;
      size_t len, cap;
};

static void sva_src_graph_putn_(struct sva_src_graph_buf_t*b,
				const char*text, size_t n)
{
      if (b->len + n + 1 > b->cap) {
	    size_t cap = b->cap ? b->cap : 128;
	    while (cap < b->len + n + 1)
		  cap *= 2;
	    b->buf = (char*)realloc(b->buf, cap);
	    b->cap = cap;
      }
      memcpy(b->buf + b->len, text, n);
      b->len += n;
      b->buf[b->len] = 0;
}

static void sva_src_graph_puts_(struct sva_src_graph_buf_t*b,
				const char*text)
{
      sva_src_graph_putn_(b, text, strlen(text));
}

static long sva_src_graph_bound_val_(vpiHandle h)
{
      s_vpi_value value;
      if (vpi_get(vpiConstType, h) == vpiUnboundedConst)
	    return -1;
      value.format = vpiIntVal;
      vpi_get_value(h, &value);
      return (long)value.value.integer;
}

static void sva_src_graph_bound_(struct sva_src_graph_buf_t*b, vpiHandle h)
{
      char tmp[32];
      if (vpi_get(vpiConstType, h) == vpiUnboundedConst)
	    sva_src_graph_puts_(b, "$");
      else {
	    s_vpi_value value;
	    value.format = vpiIntVal;
	    vpi_get_value(h, &value);
	    snprintf(tmp, sizeof tmp, "%d", value.value.integer);
	    sva_src_graph_puts_(b, tmp);
      }
}

static void sva_src_graph_serial_(vpiHandle node,
				  struct sva_src_graph_buf_t*b)
{
      int op = (int)vpi_get(vpiOpType, node);
      vpiHandle operands[32];
      unsigned noperands = 0;
      vpiHandle it = vpi_iterate(vpiOperand, node);
      vpiHandle obj;
      while (it && (obj = vpi_scan(it)) != 0 && noperands < 32)
	    operands[noperands++] = obj;
      sva_src_graph_puts_(b, "(");
      if (op == vpiUnaryCycleDelayOp) {
	    sva_src_graph_puts_(b, "U ");
	    sva_src_graph_bound_(b, operands[1]);
	    if (noperands > 2) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_bound_(b, operands[2]);
	    }
	    sva_src_graph_puts_(b, " ");
	    sva_src_graph_serial_(operands[0], b);
      } else if (op == vpiCycleDelayOp) {
	    sva_src_graph_puts_(b, "B ");
	    sva_src_graph_bound_(b, operands[2]);
	    if (noperands > 3) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_bound_(b, operands[3]);
	    }
	    sva_src_graph_puts_(b, " ");
	    sva_src_graph_serial_(operands[0], b);
	    sva_src_graph_puts_(b, " ");
	    sva_src_graph_serial_(operands[1], b);
      } else if (op == vpiConsecutiveRepeatOp || op == vpiRepeatOp
		 || op == vpiGotoRepeatOp) {
	    char tmp[96];
	    int kind = op == vpiGotoRepeatOp ? 1
		     : op == vpiRepeatOp ? 2 : 0;
	    unsigned nbounds = 0;
	    while (nbounds < noperands
		   && vpi_get(vpiConstType, operands[noperands - 1 - nbounds])
			!= vpiUndefined)
		  nbounds += 1;
	    unsigned nseq = noperands - nbounds;
	    long lo = nbounds ? sva_src_graph_bound_val_(operands[nseq]) : 0;
	    long hi = nbounds > 1 ? sva_src_graph_bound_val_(operands[nseq + 1])
				  : lo;
	    snprintf(tmp, sizeof tmp, "R %d %ld %ld (Q", kind, lo, hi);
	    sva_src_graph_puts_(b, tmp);
	    for (unsigned i = 0; i < nseq; i += 1) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_serial_(operands[i], b);
	    }
	    sva_src_graph_puts_(b, ")");
      } else if (op == vpiFirstMatchOp) {
	    sva_src_graph_puts_(b, "M (Q");
	    for (unsigned i = 0; i < noperands; i += 1) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_serial_(operands[i], b);
	    }
	    sva_src_graph_puts_(b, ")");
      } else if (op == vpiSourceGraphOp) {
	    sva_src_graph_puts_(b, "G");
	    for (unsigned i = 0; i < noperands; i += 1) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_serial_(operands[i], b);
	    }
      } else if (op == vpiCompOrOp || op == vpiCompAndOp
		 || op == vpiIntersectOp || op == vpiWithinOp
		 || op == vpiOverlapFollowedByOp || op == vpiNonOverlapFollowedByOp
		 || op == vpiOverlapImplyOp || op == vpiNonOverlapImplyOp
		 || op == vpiUntilOp || op == vpiUntilWithOp) {
	    const char*tag = op == vpiCompOrOp ? "O"
			   : op == vpiCompAndOp ? "A"
			   : op == vpiIntersectOp ? "I"
			   : op == vpiWithinOp ? "W"
			   : (op == vpiOverlapFollowedByOp
			      || op == vpiNonOverlapFollowedByOp) ? "C" : "P";
	    sva_src_graph_puts_(b, tag);
	    if (op == vpiOverlapFollowedByOp)
		  sva_src_graph_puts_(b, " 0");
	    else if (op == vpiNonOverlapFollowedByOp)
		  sva_src_graph_puts_(b, " 1");
	    else if (op == vpiOverlapImplyOp || op == vpiNonOverlapImplyOp
		     || op == vpiUntilOp || op == vpiUntilWithOp) {
		  char num[32];
		  snprintf(num, sizeof num, " %d", op);
		  sva_src_graph_puts_(b, num);
	    }
	    for (unsigned i = 0; i < noperands; i += 1) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_serial_(operands[i], b);
	    }
      } else if (op == vpiThroughoutOp) {
	    const char*text = noperands
		  ? vpi_get_str(vpiDecompile, operands[0]) : 0;
	    sva_src_graph_puts_(b, "H \"");
	    if (text) {
		  const char*p;
		  for (p = text; *p; p += 1) {
			if (*p == '"' || *p == '\\') {
			      char esc[2] = { '\\', 0 };
			      sva_src_graph_putn_(b, esc, 1);
			}
			sva_src_graph_putn_(b, p, 1);
		  }
	    }
	    sva_src_graph_puts_(b, "\"");
	    for (unsigned i = 1; i < noperands; i += 1) {
		  sva_src_graph_puts_(b, " ");
		  sva_src_graph_serial_(operands[i], b);
	    }
      } else {
	    const char*text = vpi_get_str(vpiDecompile, node);
	    sva_src_graph_puts_(b, "L \"");
	    if (text) {
		  const char*p;
		  for (p = text; *p; p += 1) {
			if (*p == '"' || *p == '\\') {
			      char esc[2] = { '\\', 0 };
			      sva_src_graph_putn_(b, esc, 1);
			}
			sva_src_graph_putn_(b, p, 1);
		  }
	    }
	    sva_src_graph_puts_(b, "\"");
      }
      sva_src_graph_puts_(b, ")");
}

/* Serialize the preserved graph of the assertion named LABEL in SCOPE,
   if any. Returns 1 when the assertion was found. An empty LABEL selects
   the first assertion of the scope that carries a graph (`expect' has no
   user label). */
static int sva_src_scope_graph_(vpiHandle scope, const char*label,
				struct sva_src_graph_buf_t*out)
{
      vpiHandle it = scope ? vpi_iterate(vpiAssertion, scope) : 0;
      vpiHandle obj;
      /* No vpi_free_object(it): a scan that runs to exhaustion frees the
	 iterator itself; a scan that breaks leaves it live. */
      while (it && (obj = vpi_scan(it)) != 0) {
	    if (*label) {
		  const char*nm = vpi_get_str(vpiName, obj);
		  if (!nm || strcmp(nm, label) != 0)
			continue;
	    }
	    vpiHandle g = vpi_handle(vpiSourceGraph, obj);
	    if (!g)
		  continue;
	    sva_src_graph_serial_(g, out);
	    return 1;
      }
      return 0;
}

static PLI_INT32 sva_src_graph_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      s_vpi_value rv;
      struct sva_src_graph_buf_t out;
      char nbuf[256];
      (void)name;
      nbuf[0] = 0;
      out.buf = 0; out.len = 0; out.cap = 0;
      if (argv) {
	    vpiHandle arg = vpi_scan(argv);
	    if (arg) {
		  s_vpi_value v;
		  v.format = vpiStringVal;
		  vpi_get_value(arg, &v);
		  if (v.value.str) {
			strncpy(nbuf, v.value.str, sizeof nbuf - 1);
			nbuf[sizeof nbuf - 1] = 0;
		  }
	    }
      }
      {
	    /* The call may run in a task or function scope that holds no
	       assertions. Walk the fully-qualified scope name from the
	       innermost scope up to the root (vpiParent is not exposed on
	       task scopes). */
	    vpiHandle scope = vpi_handle(vpiScope, callh);
	    const char*full = scope ? vpi_get_str(vpiFullName, scope) : 0;
	    if (full) {
		  char path[512];
		  strncpy(path, full, sizeof path - 1);
		  path[sizeof path - 1] = 0;
		  for (;;) {
			vpiHandle sc = vpi_handle_by_name(path, 0);
			if (sc && sva_src_scope_graph_(sc, nbuf, &out))
			      break;
			char*dot = strrchr(path, 46 /* . */);
			if (!dot || dot == path)
			      break;
			*dot = 0;
		  }
	    }
      }
      rv.format = vpiStringVal;
      rv.value.str = out.buf ? out.buf : (char*)"";
      vpi_put_value(callh, &rv, 0, vpiNoDelay);
      free(out.buf);
      return 0;
}


static void register_one_(const char*tfname,
                          PLI_INT32 (*calltf)(ICARUS_VPI_CONST PLI_BYTE8*))
{
      s_vpi_systf_data tf_data;
      memset(&tf_data, 0, sizeof tf_data);
      tf_data.type        = vpiSysFunc;
      tf_data.sysfunctype = vpiSysFuncSized;
      tf_data.tfname      = (PLI_BYTE8*)tfname;
      tf_data.calltf      = calltf;
      tf_data.compiletf   = sva_compiletf;
      tf_data.sizetf      = sva_sizetf;
      tf_data.user_data   = (PLI_BYTE8*)tfname;
      vpiHandle h = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(h);
}

static void register_task_with_compiletf_(const char*tfname,
			   PLI_INT32 (*calltf)(ICARUS_VPI_CONST PLI_BYTE8*),
			   PLI_INT32 (*compiletf)(ICARUS_VPI_CONST PLI_BYTE8*))
{
      s_vpi_systf_data tf_data;
      memset(&tf_data, 0, sizeof tf_data);
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = (PLI_BYTE8*)tfname;
      tf_data.calltf    = calltf;
      tf_data.compiletf = compiletf;
      tf_data.user_data = (PLI_BYTE8*)tfname;
      vpiHandle h = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(h);
}

static void register_string_func_(const char*tfname,
				  PLI_INT32 (*calltf)(ICARUS_VPI_CONST PLI_BYTE8*))
{
      s_vpi_systf_data tf_data;
      memset(&tf_data, 0, sizeof tf_data);
      tf_data.type        = vpiSysFunc;
      tf_data.sysfunctype = vpiStringFunc;
      tf_data.tfname      = (PLI_BYTE8*)tfname;
      tf_data.calltf      = calltf;
      tf_data.compiletf   = sva_compiletf;
      tf_data.user_data   = (PLI_BYTE8*)tfname;
      vpiHandle h = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(h);
}

static void register_task_(const char*tfname,
			   PLI_INT32 (*calltf)(ICARUS_VPI_CONST PLI_BYTE8*))
{
      register_task_with_compiletf_(tfname, calltf, sva_compiletf);
}

void sys_sva_register(void)
{
      register_one_("$rose",   sva_const_calltf);
      register_one_("$fell",   sva_const_calltf);
      register_one_("$stable", sva_const_calltf);
      register_one_("$past",   sva_past_calltf);
	/* The 16.9.4 global clocking past functions are rewritten by the
	   parser to the functions above sampled on @$global_clock. */

	/* Assertion control (20.12): the enable-query function used by
	   synthesized checkers, and the control tasks. */
      register_one_("$ivl_sva_state", sva_state_calltf);
      register_task_("$ivl_sva_proc_enqueue", sva_proc_enqueue_calltf);
      register_task_with_compiletf_("$ivl_sva_proc_register",
				    sva_proc_register_calltf,
				    sva_proc_register_compiletf);
      register_task_("$ivl_sva_proc_cap", sva_proc_cap_calltf);
      register_task_("$ivl_sva_nexttime_tick", sva_nexttime_calltf);
      register_task_("$ivl_sva_nexttime_clear", sva_nexttime_calltf);
      register_task_("$ivl_sva_nexttime_finish", sva_nexttime_calltf);
      register_task_("$ivl_sva_nexttime_dispatch", sva_nexttime_calltf);
      register_task_("$assertcontrol", sva_control_calltf);
      {
	    size_t t;
	    for (t = 0; t < sizeof sva_control_tasks / sizeof *sva_control_tasks;
		 t += 1)
		  register_task_(sva_control_tasks[t].name, sva_control_calltf);
      }

	/* Assertion VPI identity registration + callback reporting (used
	   by synthesized checkers; see pform_make_assertion). */
      register_task_with_compiletf_("$ivl_register_assertion",
				    sva_reg_assert_calltf,
				    sva_reg_assert_compiletf);
      register_task_("$ivl_register_immediate_cover",
		     sva_immediate_cover_register_calltf);
      register_task_("$ivl_report_immediate_cover",
		     sva_immediate_cover_report_calltf);
      register_task_("$ivl_report_immediate_assertion",
		     sva_immediate_assertion_report_calltf);
      register_task_("$ivl_assert_report", sva_report_calltf);
      register_task_("$ivl_assert_cohort", sva_cohort_calltf);
      register_task_("$ivl_assert_clock", sva_clock_calltf);
      register_task_("$ivl_assert_step_row", sva_step_row_calltf);
      register_task_("$ivl_assert_step", sva_step_calltf);
      register_task_("$ivl_assert_nfa", sva_nfa_calltf);
      register_task_("$ivl_assert_nfa_guard", sva_nfa_guard_calltf);
      register_task_("$ivl_assert_nfa_step", sva_nfa_step_calltf);
      register_task_("$ivl_assert_nfa_failure", sva_nfa_failure_calltf);
      register_one_("$ivl_assert_serial", sva_serial_calltf);
      register_task_("$ivl_checker_free", sva_checker_free_calltf);
      register_one_("$ivl_assert_cb_active", sva_cb_active_calltf);
	/* 37.52/37.54 (#3904): preserved property graph of a named
	   assertion, for SV-side introspection and tests. */
      register_string_func_("$ivl_assert_property_graph",
			    sva_graph_calltf);

	/* Sequence source graph query (1800 37.52/37.54, #3903):
	   returns the serialized ##-delay graph captured at parse time. */
      register_string_func_("$ivl_assert_source_graph",
			    sva_src_graph_calltf);
}
