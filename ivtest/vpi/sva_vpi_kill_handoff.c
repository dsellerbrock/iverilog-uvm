/* IEEE 1800-2017/2023 39.5.1 / 39.5.3: vpiAssertionSysReset of a scope
   cancels the attempts of its assertions in every clock domain, a reset
   issued from cbAssertionStart cancels the attempt that just started, a
   reset never clears a completed verdict record awaiting Reactive
   dispatch, and a reset from the first start callback of a procedural
   batch stops the remaining iterations of that batch. */
# include  <string.h>
# include  <vpi_user.h>
# include  <sv_vpi_user.h>

static int sel_pass, sel_fail, sel_stale;
static int uns_pass, uns_fail, uns_at21;
static int rh_pass, rh_fail, rh_at21;
static int sr_early, sr_late, sr_late_fail;
static int pb_early, pb_at25, pb_late, pb_fail;
static int pb_start5, pb_start15;
static int mc_act, sr_act;
static int sr_reset_done, rh_reset_done, pb_reset_done;
static int ctrl_ok = 1;

static void sys_reset(const char*path)
{
      vpiHandle scope = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      if (!scope || vpi_control(vpiAssertionSysReset, scope) != 1) {
	    vpi_printf("ERROR: SysReset(%s) failed\n", path);
	    ctrl_ok = 0;
      }
}

static unsigned sim_time(void)
{
      s_vpi_time now;
      now.type = vpiSimTime;
      vpi_get_time(0, &now);
      return now.low;
}

static PLI_INT32 verdict_cb(PLI_INT32 reason, p_vpi_time t, vpiHandle a,
			    p_vpi_attempt_info info, PLI_BYTE8*ud)
{
      unsigned now = sim_time();
      const char*name = vpi_get_str(vpiFullName, a);
      int pass = reason == cbAssertionSuccess;
      (void)t; (void)info; (void)ud;
      if (strstr(name, "pb_u")) {
	    if (!pass) pb_fail += 1;
	    else if (now <= 15) pb_early += 1;
	    else if (now == 25) pb_at25 += 1;
	    else pb_late += 1;
      } else if (strstr(name, "sel_u")) {
	    if (now <= 21) sel_stale += 1;
	    else if (pass) sel_pass += 1;
	    else sel_fail += 1;
      } else if (strstr(name, "uns_u")) {
	    if (pass) { uns_pass += 1; if (now == 21) uns_at21 += 1; }
	    else uns_fail += 1;
      } else if (strstr(name, "rh_u")) {
	    if (pass) {
		  rh_pass += 1;
		  if (now == 21) {
			rh_at21 += 1;
			if (!rh_reset_done) {
			      rh_reset_done = 1;
			      sys_reset("sva_vpi_kill_handoff.rh_u");
			}
		  }
	    } else rh_fail += 1;
      } else {
	    if (now <= 15) sr_early += 1;
	    else if (pass) sr_late += 1;
	    else sr_late_fail += 1;
      }
      return 0;
}

static PLI_INT32 start_cb(PLI_INT32 reason, p_vpi_time t, vpiHandle a,
			  p_vpi_attempt_info info, PLI_BYTE8*ud)
{
      unsigned now = sim_time();
      const char*name = vpi_get_str(vpiFullName, a);
      (void)reason; (void)t; (void)info; (void)ud;
      if (strstr(name, "pb_u")) {
	    if (now == 5) pb_start5 += 1;
	    if (now == 15) pb_start15 += 1;
	    if (!pb_reset_done) {
		  pb_reset_done = 1;
		  sys_reset("sva_vpi_kill_handoff.pb_u");
	    }
	    return 0;
      }
      if (!sr_reset_done) {
	    sr_reset_done = 1;
	    sys_reset("sva_vpi_kill_handoff.sr_u");
      }
      return 0;
}

static void register_verdicts(const char*name)
{
      vpiHandle a = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      if (!a) {
	    vpi_printf("ERROR: no handle %s\n", name);
	    ctrl_ok = 0;
	    return;
      }
      vpi_register_assertion_cb(a, cbAssertionSuccess, verdict_cb, 0);
      vpi_register_assertion_cb(a, cbAssertionFailure, verdict_cb, 0);
}

static PLI_INT32 setup(PLI_BYTE8*ud)
{
      vpiHandle pb;
      (void)ud;
      register_verdicts("sva_vpi_kill_handoff.sel_u.chk");
      register_verdicts("sva_vpi_kill_handoff.uns_u.chk");
      register_verdicts("sva_vpi_kill_handoff.rh_u.chk");
      register_verdicts("sva_vpi_kill_handoff.sr_u.chk");
      vpi_register_assertion_cb(vpi_handle_by_name(
	  (PLI_BYTE8*)"sva_vpi_kill_handoff.sr_u.chk", 0),
	  cbAssertionStart, start_cb, 0);
      pb = vpi_handle_by_name((PLI_BYTE8*)"sva_vpi_kill_handoff.pb_u.chk", 0);
      if (!pb) {
	    vpi_printf("ERROR: no handle pb_u.chk\n");
	    ctrl_ok = 0;
      } else {
	    vpi_register_assertion_cb(pb, cbAssertionSuccess, verdict_cb, 0);
	    vpi_register_assertion_cb(pb, cbAssertionFailure, verdict_cb, 0);
	    vpi_register_assertion_cb(pb, cbAssertionStart, start_cb, 0);
      }
      return 0;
}

static PLI_INT32 reset(PLI_BYTE8*ud)
{
      (void)ud;
      sys_reset("sva_vpi_kill_handoff.sel_u");
      return 0;
}

/* Pass actions of the three multiclock checkers: a canceled attempt must
   not run one, and a Reactive-dispatched verdict must run exactly one.
   Expected: mc_act equals the total successes of sel_u, uns_u and rh_u;
   sr_act equals the number of sr_u successes. The start-reset checker
   counts both verdict polarities so a canceled failure cannot be missed. */
static PLI_INT32 act_mc(PLI_BYTE8*ud)
{
      (void)ud;
      mc_act += 1;
      return 0;
}

static PLI_INT32 act_sr(PLI_BYTE8*ud)
{
      (void)ud;
      sr_act += 1;
      return 0;
}

static PLI_INT32 check(PLI_BYTE8*ud)
{
      (void)ud;
      if (!ctrl_ok)
	    vpi_printf("ERROR: control call failure\n");
      else if (sel_stale != 0)
	    vpi_printf("ERROR: canceled handoff reported %d verdict(s)\n",
		       sel_stale);
      else if (sel_fail != 0)
	    vpi_printf("ERROR: sel_fail=%d\n", sel_fail);
      else if (sel_pass == 0)
	    vpi_printf("ERROR: fresh post-reset attempt never succeeded\n");
      else if (uns_fail != 0 || uns_at21 == 0)
	    vpi_printf("ERROR: unselected instance uns_pass=%d uns_at21=%d\n",
		       uns_pass, uns_at21);
      else if (sr_early != 0 || sr_late_fail != 0)
	    vpi_printf("ERROR: start-reset verdicts early=%d late_failure=%d\n",
		       sr_early, sr_late_fail);
      else if (sr_late == 0)
	    vpi_printf("ERROR: post-reset attempt never completed\n");
      else if (!rh_reset_done || rh_fail != 0 || rh_at21 != 1 || rh_pass < 2)
	    vpi_printf("ERROR: callback reset verdict lost: rh_pass=%d "
		       "rh_at21=%d\n", rh_pass, rh_at21);
      else if (pb_start5 != 1)
	    vpi_printf("ERROR: batch launched %d starts after in-batch reset\n",
		       pb_start5);
      else if (pb_early != 0 || pb_fail != 0)
	    vpi_printf("ERROR: canceled batch attempt reported: early=%d fail=%d\n",
		       pb_early, pb_fail);
      else if (pb_at25 != 2 || pb_start15 != 1 || pb_late == 0)
	    vpi_printf("ERROR: fresh batch attempt lost: at25=%d start15=%d late=%d\n",
		       pb_at25, pb_start15, pb_late);
      else if (mc_act != sel_pass + uns_pass + rh_pass)
	    vpi_printf("ERROR: multiclock actions=%d (expected %d)\n",
		       mc_act, sel_pass + uns_pass + rh_pass);
      else if (sr_act != sr_late)
	    vpi_printf("ERROR: start-reset actions=%d (expected %d)\n",
		       sr_act, sr_late);
      else
	    vpi_printf("VPI kill handoff OK\n");
      return 0;
}

static void reg(const char*name, PLI_INT32 (*f)(PLI_BYTE8*))
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = (PLI_BYTE8*)name;
      tf.calltf = f;
      vpi_register_systf(&tf);
}

static void sys_register(void)
{
      reg("$vh_setup", setup);
      reg("$vh_reset", reset);
      reg("$vh_check", check);
      reg("$vh_act_mc", act_mc);
      reg("$vh_act_sr", act_sr);
}

void (*vlog_startup_routines[])(void) = { sys_register, 0 };
