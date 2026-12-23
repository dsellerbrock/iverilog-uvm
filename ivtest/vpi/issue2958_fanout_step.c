/* IEEE 1800-2023 39.4.2 step callbacks for endpoint fan-out implications. */
# include  <stdio.h>
# include  <string.h>
# include  <vpi_user.h>
# include  <sv_vpi_user.h>

#define IEEE_vpiDecompile 54

static char events[16][160];
static int event_count;
static int enable_failures;

static const char*const expected[] = {
      "STEP_OK t=5 start=5 0->3 [a]",
      "STEP_OK t=15 start=5 3->5 [b]",
      "STEP_OK t=15 start=15 0->1 [a]",
      "STEP_OK t=25 start=5 6->1 [c]",
      "STEP_OK t=25 start=25 0->1 [a]",
      "STEP_OK t=35 start=35 0->1 [a]"
};

static PLI_INT32 step_cb(PLI_INT32 reason, p_vpi_time t, vpiHandle a,
			 p_vpi_attempt_info info, PLI_BYTE8 *ud)
{
      p_vpi_assertion_step_info st = info->detail.step;
      char *buf;
      size_t used;
      int i;
      (void)ud;
      if (event_count >= 16) return 0;
      buf = events[event_count++];
      used = (size_t)snprintf(buf, 160, "%s t=%d start=%d %d->%d [",
			      reason == cbAssertionStepSuccess ? "STEP_OK"
							       : "STEP_FAIL",
			      (int)t->low, (int)info->attemptStartTime.low,
			      (int)st->stateFrom, (int)st->stateTo);
      for (i = 0 ; i < st->matched_expression_count && used < 150 ; i += 1) {
	    const char *text = vpi_get_str(IEEE_vpiDecompile,
					   st->matched_exprs[i]);
	    used += (size_t)snprintf(buf + used, 160 - used, "%s%s",
				     i ? " " : "", text ? text : "?");
      }
      if (used < 159) snprintf(buf + used, 160 - used, "]");
      (void)a;
      return 0;
}

static PLI_INT32 start_cb(PLI_INT32 reason, p_vpi_time t, vpiHandle a,
			  p_vpi_attempt_info info, PLI_BYTE8 *ud)
{
      (void)reason; (void)t; (void)ud;
      if (!vpi_control(vpiAssertionEnableStep, a, &info->attemptStartTime,
		       vpiAssertionClockSteps))
	    enable_failures += 1;
      return 0;
}

static PLI_INT32 finish_cb(p_cb_data cb)
{
      int i;
      int ok = enable_failures == 0
	    && event_count == (int)(sizeof(expected) / sizeof(expected[0]));
      (void)cb;
      for (i = 0 ; i < event_count ; i += 1)
	    vpi_printf("%s\n", events[i]);
      if (ok)
	    for (i = 0 ; i < event_count ; i += 1)
		  if (strcmp(events[i], expected[i]) != 0) ok = 0;
      if (ok)
	    vpi_printf("PASSED\n");
      else
	    vpi_printf("FAILED: enable_failures=%d steps=%d\n",
		       enable_failures, event_count);
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = finish_cb;
      vpi_register_cb(&cb);
}

static PLI_INT32 setup(PLI_BYTE8 *ud)
{
      vpiHandle it = vpi_iterate(vpiAssertion, 0), a;
      (void)ud;
      while (it && (a = vpi_scan(it))) {
	    vpi_register_assertion_cb(a, cbAssertionStart, start_cb, 0);
	    vpi_register_assertion_cb(a, cbAssertionStepSuccess, step_cb, 0);
	    vpi_register_assertion_cb(a, cbAssertionStepFailure, step_cb, 0);
      }
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$steps";
      tf.calltf = setup;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, startup, 0 };
