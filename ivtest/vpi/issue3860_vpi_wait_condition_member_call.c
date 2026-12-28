/* Issue #3860: source wait conditions must expose member, named-event
   triggered, function-call and method-call expressions through VPI, with
   live values and without evaluating call conditions during inspection. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failed;
static vpiHandle saved_member;
static vpiHandle saved_vif;
static vpiHandle saved_ev;
static vpiHandle saved_call;
static vpiHandle saved_method;
static vpiHandle saved_constant;
static int auto_seen0, auto_seen1, auto_events, auto_metadata_ok;
static s_vpi_time auto_time;

static void fail(const char *name, const char *message)
{
      vpi_printf("FAIL %s: %s\n", name, message);
      failed = 1;
}

static vpiHandle wait_of(const char *name)
{
      vpiHandle task = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      vpiHandle stmt = task ? vpi_handle(vpiStmt, task) : 0;
      if (!stmt || vpi_get(vpiType, stmt) != vpiWait) {
            fail(name, "missing source vpiWait root");
            return 0;
      }
      return stmt;
}

static vpiHandle condition_of(const char *name)
{
      vpiHandle stmt = wait_of(name);
      vpiHandle cond = stmt ? vpi_handle(vpiCondition, stmt) : 0;
      if (!cond)
            fail(name, "missing vpiCondition");
      return cond;
}

static int get_int(vpiHandle expr)
{
      s_vpi_value value;
      if (!expr)
            return -99;
      value.format = vpiIntVal;
      vpi_get_value(expr, &value);
      return value.value.integer;
}

static int calls_now(void)
{
      return get_int(vpi_handle_by_name((PLI_BYTE8*)"top.calls", 0));
}

static int name_is(vpiHandle expr, const char *expected)
{
      char buf[128];
      const char *name;
      if (!expr)
            return 0;
      name = vpi_get_str(vpiName, expr);
      if (!name)
            return 0;
      strncpy(buf, name, sizeof buf - 1);
      buf[sizeof buf - 1] = 0;
      return !strcmp(buf, expected);
}

static int decompile_is(vpiHandle expr, const char *expected)
{
      char buf[256];
      const char *text;
      if (!expr)
            return 0;
      text = vpi_get_str(vpiDecompile, expr);
      if (!text)
            return 0;
      strncpy(buf, text, sizeof buf - 1);
      buf[sizeof buf - 1] = 0;
      return !strcmp(buf, expected);
}

static int parent_name_is(vpiHandle expr, const char *expected)
{
      vpiHandle parent = expr ? vpi_handle(vpiParent, expr) : 0;
      return name_is(parent, expected);
}

static int prefix_name_is(vpiHandle expr, const char *expected)
{
      vpiHandle prefix = expr ? vpi_handle(vpiPrefix, expr) : 0;
      return name_is(prefix, expected);
}

static int parent_matches(vpiHandle expr, const char *scope_name)
{
      vpiHandle parent = expr ? vpi_handle(vpiParent, expr) : 0;
      vpiHandle target = vpi_handle_by_name((PLI_BYTE8*)scope_name, 0);
      return parent && target && parent == target;
}

static int operand_count(vpiHandle expr)
{
      vpiHandle iter = expr ? vpi_iterate(vpiOperand, expr) : 0;
      vpiHandle op;
      int count = 0;
      if (!iter)
            return 0;
      while ((op = vpi_scan(iter)) != 0) {
            (void)op;
            count += 1;
      }
      return count;
}

static vpiHandle only_operand(vpiHandle expr)
{
      vpiHandle iter = expr ? vpi_iterate(vpiOperand, expr) : 0;
      vpiHandle first;
      if (!iter)
            return 0;
      first = vpi_scan(iter);
      if (vpi_scan(iter)) {
            vpi_free_object(iter);
            return 0;
      }
      return first;
}

static void check_member_metadata(void)
{
      vpiHandle cond = condition_of("top.wait_member");
      if (!cond)
            return;
      if (vpi_get(vpiType, cond) != vpiMember)
            fail("wait_member", "condition is not vpiMember");
      if (!name_is(cond, "p"))
            fail("wait_member", "condition name is not p");
      if (!decompile_is(cond, "obj.p"))
            fail("wait_member", "condition decompile is not obj.p");
      if (vpi_get(vpiSize, cond) != 1)
            fail("wait_member", "condition size is not 1");
      if (!parent_name_is(cond, "obj") || !prefix_name_is(cond, "obj"))
            fail("wait_member", "condition parent/prefix is not obj");
      if (!parent_matches(cond, "top.obj"))
            fail("wait_member", "condition parent is not the live obj handle");
      if (operand_count(cond) != 0)
            fail("wait_member", "member condition has operands");
      saved_member = cond;
}

static void check_vif_metadata(void)
{
      vpiHandle cond = condition_of("top.wait_vif");
      if (!cond)
            return;
      if (vpi_get(vpiType, cond) != vpiMember)
            fail("wait_vif", "condition is not vpiMember");
      if (!name_is(cond, "s"))
            fail("wait_vif", "condition name is not s");
      if (!decompile_is(cond, "vif.s"))
            fail("wait_vif", "condition decompile is not vif.s");
      if (!parent_name_is(cond, "vif") || !prefix_name_is(cond, "vif"))
            fail("wait_vif", "condition parent/prefix is not vif");
      saved_vif = cond;
}

static void check_ev_metadata(void)
{
      vpiHandle cond = condition_of("top.wait_ev");
      if (!cond)
            return;
      if (vpi_get(vpiType, cond) != vpiMember)
            fail("wait_ev", "condition is not vpiMember");
      if (!name_is(cond, "triggered"))
            fail("wait_ev", "condition name is not triggered");
      if (!decompile_is(cond, "ev.triggered"))
            fail("wait_ev", "condition decompile is not ev.triggered");
      if (!parent_name_is(cond, "ev") || !prefix_name_is(cond, "ev"))
            fail("wait_ev", "condition parent/prefix is not ev");
      saved_ev = cond;
}

static void check_call_metadata(void)
{
      vpiHandle cond = condition_of("top.wait_call");
      vpiHandle op;
      if (!cond)
            return;
      if (vpi_get(vpiType, cond) != vpiFuncCall)
            fail("wait_call", "condition is not vpiFuncCall");
      if (!name_is(cond, "pred"))
            fail("wait_call", "condition name is not pred");
      if (!decompile_is(cond, "pred(x)"))
            fail("wait_call", "condition decompile is not pred(x)");
      if (vpi_get(vpiSize, cond) != 32)
            fail("wait_call", "condition size is not 32");
      if (operand_count(cond) != 1)
            fail("wait_call", "call condition must have one operand");
      op = only_operand(cond);
      if (!name_is(op, "x"))
            fail("wait_call", "call operand is not x");
      saved_call = cond;
}

static void check_method_metadata(void)
{
      vpiHandle cond = condition_of("top.wait_method");
      vpiHandle op;
      if (!cond)
            return;
      if (vpi_get(vpiType, cond) != vpiFuncCall)
            fail("wait_method", "condition is not vpiFuncCall");
      if (!name_is(cond, "m"))
            fail("wait_method", "condition name is not m");
      if (!decompile_is(cond, "obj.m(x)"))
            fail("wait_method", "condition decompile is not obj.m(x)");
      if (!parent_name_is(cond, "obj") || !prefix_name_is(cond, "obj"))
            fail("wait_method", "method receiver is not obj");
      if (operand_count(cond) != 1)
            fail("wait_method", "method operands must exclude receiver");
      op = only_operand(cond);
      if (!name_is(op, "x"))
            fail("wait_method", "method operand is not x");
      saved_method = cond;
}

static void check_constant_metadata(void)
{
      vpiHandle cond = condition_of("top.wait_constant_call");
      vpiHandle op;
      if (!cond)
            return;
      if (vpi_get(vpiType, cond) != vpiFuncCall)
            fail("wait_constant_call", "condition is not vpiFuncCall");
      if (!name_is(cond, "pred"))
            fail("wait_constant_call", "condition name is not pred");
      if (!decompile_is(cond, "pred(0)"))
            fail("wait_constant_call", "condition decompile is not pred(0)");
      if (operand_count(cond) != 1)
            fail("wait_constant_call", "call condition must have one operand");
      op = only_operand(cond);
      if (!op || vpi_get(vpiType, op) != vpiConstant
          || get_int(op) != 0)
            fail("wait_constant_call", "call operand is not constant 0");
      saved_constant = cond;
}

static PLI_INT32 auto_cb(p_cb_data cb)
{
      vpiHandle cond = cb->obj ? vpi_handle(vpiCondition, cb->obj) : 0;
      int value;
      if (!cond) {
            fail("auto_wait", "callback missing condition");
            return 0;
      }
      if (vpi_get(vpiType, cond) != vpiFuncCall
          || !name_is(cond, "pred")
          || !decompile_is(cond, "pred(v)")
          || operand_count(cond) != 1
          || !name_is(only_operand(cond), "v"))
            fail("auto_wait", "callback condition metadata is wrong");
      else
            auto_metadata_ok = 1;
      value = get_int(cond);
      if (value == 0)
            auto_seen0 = 1;
      else if (value == 1)
            auto_seen1 = 1;
      else
            fail("auto_wait", "callback condition value is not 0 or 1");
      auto_events += 1;
      return 0;
}

static void register_auto_callback(void)
{
      vpiHandle stmt = wait_of("top.wait_arg");
      s_cb_data cb;
      if (!stmt)
            return;
      memset(&cb, 0, sizeof cb);
      memset(&auto_time, 0, sizeof auto_time);
      auto_time.type = vpiSimTime;
      cb.reason = cbStmt;
      cb.obj = stmt;
      cb.cb_rtn = auto_cb;
      cb.time = &auto_time;
      if (!vpi_register_cb(&cb))
            fail("auto_wait", "could not register cbStmt callback");
}

static PLI_INT32 check_before(PLI_BYTE8 *user)
{
      (void)user;
      check_member_metadata();
      check_vif_metadata();
      check_ev_metadata();
      check_call_metadata();
      check_method_metadata();
      check_constant_metadata();
      if (calls_now() != 0)
            fail("inspect", "metadata inspection evaluated pred");
      if (get_int(saved_call) != 0 || calls_now() != 1)
            fail("wait_call", "explicit evaluation did not call pred once");
      if (get_int(saved_constant) != 0 || calls_now() != 2)
            fail("wait_constant_call", "explicit evaluation did not call pred");
      register_auto_callback();
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static void check_live_values(void)
{
      if (condition_of("top.wait_member") != saved_member)
            fail("wait_member", "member condition identity changed");
      if (condition_of("top.wait_vif") != saved_vif)
            fail("wait_vif", "vif condition identity changed");
      if (condition_of("top.wait_ev") != saved_ev)
            fail("wait_ev", "event condition identity changed");
      if (condition_of("top.wait_call") != saved_call)
            fail("wait_call", "call condition identity changed");
      if (condition_of("top.wait_method") != saved_method)
            fail("wait_method", "method condition identity changed");
}

static PLI_INT32 check_phase1(PLI_BYTE8 *user)
{
      (void)user;
      check_live_values();
      if (get_int(saved_member) != 1)
            fail("wait_member", "obj.p live value did not become 1");
      if (get_int(saved_vif) != 0)
            fail("wait_vif", "vif.s changed before rebind");
      if (get_int(saved_ev) != 0)
            fail("wait_ev", "triggered was set before event");
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_phase2(PLI_BYTE8 *user)
{
      (void)user;
      check_live_values();
      if (get_int(saved_member) != 0)
            fail("wait_member", "obj rebind did not update member value");
      if (!parent_matches(saved_member, "top.obj")
          || !parent_name_is(saved_member, "obj"))
            fail("wait_member", "obj parent handle did not follow rebind");
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_phase3(PLI_BYTE8 *user)
{
      (void)user;
      check_live_values();
      if (get_int(saved_vif) != 1)
            fail("wait_vif", "vif rebind did not update member value");
      if (!parent_name_is(saved_vif, "vif"))
            fail("wait_vif", "vif parent is not vif after rebind");
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_phase4(PLI_BYTE8 *user)
{
      (void)user;
      check_live_values();
      if (get_int(saved_ev) != 1)
            fail("wait_ev", "triggered live value did not become 1");
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_phase5(PLI_BYTE8 *user)
{
      (void)user;
      check_live_values();
      if (get_int(saved_call) != 1)
            fail("wait_call", "call live value did not become 1");
      if (get_int(saved_method) != 1)
            fail("wait_method", "method live value did not become 1");
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_auto(PLI_BYTE8 *user)
{
      (void)user;
      if (!auto_metadata_ok)
            fail("auto_wait", "cbStmt condition metadata was not checked");
      if (!auto_seen0 || !auto_seen1 || auto_events < 2)
            fail("auto_wait", "cbStmt reads did not see both activations");
      if (failed) {
            vpi_printf("issue3860 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static void reg_task(const char *name, PLI_INT32 (*fn)(PLI_BYTE8*))
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8*)name;
      d.calltf = fn;
      vpi_register_systf(&d);
}

static void reg(void)
{
      reg_task("$issue3860_check_before", check_before);
      reg_task("$issue3860_check_phase1", check_phase1);
      reg_task("$issue3860_check_phase2", check_phase2);
      reg_task("$issue3860_check_phase3", check_phase3);
      reg_task("$issue3860_check_phase4", check_phase4);
      reg_task("$issue3860_check_phase5", check_phase5);
      reg_task("$issue3860_check_auto", check_auto);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
