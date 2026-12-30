/* Probe live VPI frame for automatic and static subroutine activations
   (IEEE 1800-2017 37.41/37.42, IEEE 1800-2023 37.43/37.44). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>
static int checks = 0, fails = 0;
static vpiHandle caller_frame, recurse_outer, disable_parent;
static s_vpi_time callback_time = { vpiSimTime, 0, 0, 0.0 };
static int stmt_hits, stmt_null, stmt_wrong;
static void check(int cond, const char* tag, const char* what) {
  checks++;
  if (!cond) { fails++; vpi_printf("FAIL %s: %s\n", tag, what); }
}
static void get_arg(vpiHandle call, unsigned n, char*out, size_t outsz) {
  out[0] = 0;
  vpiHandle it = vpi_iterate(vpiArgument, call), a;
  unsigned i = 0;
  while (it && (a = vpi_scan(it))) {
    if (i++ == n) {
      s_vpi_value v; v.format = vpiStringVal; vpi_get_value(a, &v);
      if (v.value.str) { strncpy(out, v.value.str, outsz-1); out[outsz-1] = 0; }
      return;
    }
  }
}
static PLI_INT32 probe(PLI_BYTE8* u) {
  (void)u;
  vpiHandle call = vpi_handle(vpiSysTfCall, 0);
  char tag[80], expected[160], name[160];
  get_arg(call, 0, tag, sizeof tag);
  get_arg(call, 1, expected, sizeof expected);
  vpiHandle f = vpi_handle(vpiFrame, 0);
  if (!expected[0]) {
    check(f == 0, tag, "frame should be null");
    if (f) vpi_printf("%s: unexpected frame %s\n", tag, vpi_get_str(vpiFullName, f));
    return 0;
  }
  check(f != 0, tag, "frame non-null");
  if (!f) return 0;
  check(vpi_get(vpiType, f) == vpiFrame, tag, "type vpiFrame");
  check(vpi_get_str(vpiType, f) && strcmp(vpi_get_str(vpiType, f), "vpiFrame") == 0,
        tag, "type string vpiFrame");
  check(vpi_get(vpiActive, f) == 1, tag, "vpiActive=1");
  const char* fn = vpi_get_str(vpiFullName, f);
  check(fn && strcmp(fn, expected) == 0, tag, "full name");
  if (fn && strcmp(fn, expected) != 0) vpi_printf("%s: got '%s' expected '%s'\n", tag, fn, expected);
  const char* nm = vpi_get_str(vpiName, f);
  if (nm) { strncpy(name, nm, sizeof name - 1); name[sizeof name - 1] = 0; }
  else name[0] = 0;
  check(vpi_handle(vpiScope, f) != 0, tag, "scope handle");
  if (!strcmp(tag, "automatic_task")) caller_frame = f;
  if (!strcmp(tag, "automatic_task_delay") && caller_frame)
    check(f == caller_frame, tag, "identity across delay");
  if (!strcmp(tag, "nested") && caller_frame) {
    check(f != caller_frame, tag, "nested frame unequal caller");
    check(vpi_get(vpiActive, caller_frame) == 1, tag, "caller active during nested");
  }
  if (!strcmp(tag, "automatic_task_after_nested") && caller_frame)
    check(f == caller_frame, tag, "caller restored after nested");
  if (!strcmp(tag, "child_disable") && caller_frame) {
    check(f != caller_frame, tag, "disable child frame unequal caller");
    disable_parent = caller_frame;
  }
  if (!strcmp(tag, "automatic_task_after_disable") && disable_parent)
    check(f == disable_parent, tag, "caller restored after disable");
  if (!strcmp(tag, "recurse_outer")) recurse_outer = f;
  if (!strcmp(tag, "recurse_inner") && recurse_outer) {
    check(f != recurse_outer, tag, "recursive frame unequal outer");
    check(vpi_get(vpiActive, recurse_outer) == 1, tag, "outer active during recursive");
  }
  if (!strcmp(tag, "recurse_outer_after") && recurse_outer)
    check(f == recurse_outer, tag, "outer restored after recursive");
  return 0;
}
static PLI_INT32 on_stmt(p_cb_data cb) {
  (void)cb;
  stmt_hits++;
  vpiHandle f = vpi_handle(vpiFrame, 0);
  if (!f) { stmt_null++; return 0; }
  const char* fn = vpi_get_str(vpiFullName, f);
  if (!fn || strcmp(fn, "issue4072_vpi_frame.atask") != 0
      || vpi_get(vpiType, f) != vpiFrame || vpi_get(vpiActive, f) != 1)
    stmt_wrong++;
  return 0;
}
static PLI_INT32 start_sim(p_cb_data cb) {
  (void)cb;
  vpiHandle task = vpi_handle_by_name((PLI_BYTE8*)"issue4072_vpi_frame.atask", 0);
  vpiHandle stmt = task ? vpi_handle(vpiStmt, task) : 0;
  if (stmt) {
    s_cb_data d; memset(&d, 0, sizeof d);
    d.reason = cbStmt; d.obj = stmt; d.cb_rtn = on_stmt; d.time = &callback_time;
    vpi_register_cb(&d);
  }
  return 0;
}
static PLI_INT32 report(PLI_BYTE8* u) {
  (void)u;
  check(stmt_hits > 0, "cbStmt", "statement callback ran");
  check(stmt_null == 0, "cbStmt", "statement callback saw frame");
  check(stmt_wrong == 0, "cbStmt", "statement callback frame metadata");
  if (fails) vpi_printf("FAILED (%d checks, %d failures)\n", checks, fails);
  else vpi_printf("PASSED (%d checks)\nPASSED\n", checks);
  return 0;
}
static void reg(void) {
  s_vpi_systf_data d; memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$frameprobe"; d.calltf = probe; vpi_register_systf(&d);
  memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$framereport"; d.calltf = report; vpi_register_systf(&d);
  s_cb_data cb; memset(&cb, 0, sizeof cb);
  cb.reason = cbStartOfSimulation; cb.cb_rtn = start_sim; vpi_register_cb(&cb);
}
void (*vlog_startup_routines[])(void) = { reg, 0 };
