#include <string.h>
#include <vpi_user.h>

static int failed;
static int process_count;
static int expect_roots;
static int named_expect_roots;
static int begin_roots;
static int named_begin_expect_roots;
static int folded_if_actions;
static int folded_else_actions;
static int repeat_actions;
static vpiHandle dead_if_action;
static vpiHandle dead_else_action;
static vpiHandle repeat_action;
static unsigned dead_if_hits;
static unsigned dead_else_hits;
static unsigned repeat_hits;
static s_vpi_time callback_time = {vpiSimTime, 0, 0, 0.0};

static void fail(const char *where, const char *message)
{
      vpi_printf("FAIL issue4549 %s: %s\n", where, message);
      failed = 1;
}

static const char *name_of(vpiHandle obj)
{
      return obj ? vpi_get_str(vpiName, obj) : 0;
}

static int expect_action_type(vpiHandle expect)
{
      vpiHandle action = vpi_handle(vpiStmt, expect);
      if (!action) return 0;
      if (vpi_handle(vpiStmt, expect) != action)
            fail("expect", "pass action handle is not stable");
      return vpi_get(vpiType, action);
}

static void check_expect(vpiHandle expect, const char *where,
                         const char *expected_name, int expected_action)
{
      const char *actual_name = name_of(expect);
      int action = expect_action_type(expect);

      if (expected_name) {
            if (!actual_name || strcmp(actual_name, expected_name) != 0) {
                  fail(where, "wrong expect label");
                  return;
            }
      } else if (actual_name && actual_name[0]) {
            fail(where, "unlabeled expect has a name");
      }
      if (action != expected_action) {
            vpi_printf("FAIL issue4549 %s: expected action %d, got %d\n",
                       where, expected_action, action);
            failed = 1;
      }
}

static PLI_INT32 on_action(p_cb_data cb);

static PLI_INT32 inspect(p_cb_data cb)
{
      vpiHandle top = vpi_handle_by_name((PLI_BYTE8 *)"top", 0);
      vpiHandle iter = top ? vpi_iterate(vpiProcess, top) : 0;
      vpiHandle process;
      (void)cb;

      while (iter && (process = vpi_scan(iter)) != 0) {
            vpiHandle root = vpi_handle(vpiStmt, process);
            int type;
            process_count += 1;
            if (!root) {
                  fail("process", "source process has no vpiStmt root");
                  continue;
            }
            type = vpi_get(vpiType, root);
            if (type == vpiExpectStmt) {
                  const char *name = name_of(root);
                  expect_roots += 1;
                  if (name && strcmp(name, "lbl1") == 0) {
                        named_expect_roots += 1;
                        check_expect(root, "initial label", "lbl1",
                                     vpiSysTaskCall);
                  } else if (name && strcmp(name, "lbl5") == 0) {
                        named_expect_roots += 1;
                        check_expect(root, "always label", "lbl5",
                                     vpiSysTaskCall);
                  } else if (name && strcmp(name, "lbl6") == 0) {
                        named_expect_roots += 1;
                        check_expect(root, "folded failing if action", "lbl6",
                                     vpiIf);
                        dead_if_action = vpi_handle(vpiStmt, root);
                  } else if (name && strcmp(name, "lbl7") == 0) {
                        vpiHandle otherwise = vpi_handle(vpiElseStmt, root);
                        named_expect_roots += 1;
                        check_expect(root, "folded else action", "lbl7",
                                     vpiNullStmt);
                        if (!otherwise || vpi_get(vpiType, otherwise) != vpiIf)
                              fail("expect", "folded else action is missing");
                        else {
                              folded_else_actions += 1;
                              dead_else_action = otherwise;
                        }
                  } else if (name && strcmp(name, "lbl8") == 0) {
                        named_expect_roots += 1;
                        check_expect(root, "repeat zero action", "lbl8",
                                     vpiRepeat);
                        repeat_action = vpi_handle(vpiStmt, root);
                        if (repeat_action) repeat_actions += 1;
                  } else if (name && name[0]) {
                        fail("expect", "unexpected expect label");
                  } else if (expect_action_type(root) == vpiNullStmt) {
                        check_expect(root, "always unlabeled", 0,
                                     vpiNullStmt);
                  } else {
                        check_expect(root, "initial unlabeled", 0,
                                     vpiSysTaskCall);
                  }
            } else if (type == vpiBegin || type == vpiNamedBegin) {
                  vpiHandle children = vpi_iterate(vpiStmt, root);
                  vpiHandle child = children ? vpi_scan(children) : 0;
                  if (!child || vpi_get(vpiType, child) != vpiExpectStmt) {
                        fail("begin process", "source begin does not contain expect");
                        if (child) vpi_free_object(children);
                        continue;
                  }
                  begin_roots += 1;
                  if (name_of(child) && strcmp(name_of(child), "lbl2") == 0) {
                        named_begin_expect_roots += 1;
                        check_expect(child, "labeled begin", "lbl2",
                                     vpiSysTaskCall);
                  } else if (expect_action_type(child) == vpiIf) {
                        folded_if_actions += 1;
                        check_expect(child, "folded if action", 0, vpiIf);
                  } else {
                        check_expect(child, "unlabeled begin", 0,
                                     vpiSysTaskCall);
                  }
                  if (vpi_scan(children)) {
                        fail("begin process", "extra source begin statement");
                        vpi_free_object(children);
                  }
            }
      }

      if (process_count != 12)
            fail("process", "wrong source process count");
      if (expect_roots != 7 || named_expect_roots != 5)
            fail("expect", "wrong direct expect process count");
      if (begin_roots != 3 || named_begin_expect_roots != 1)
            fail("begin", "wrong source begin process count");
      if (folded_if_actions != 1)
            fail("folded if action", "missing preserved conditional action");
      if (folded_else_actions != 1)
            fail("folded else action", "missing preserved else action");
      if (repeat_actions != 1)
            fail("repeat action", "missing preserved repeat action");
      if (!failed) {
            s_cb_data data = {0};
            vpiHandle handles[] = {dead_if_action, dead_else_action,
                                   repeat_action};
            data.reason = cbStmt;
            data.time = &callback_time;
            data.cb_rtn = on_action;
            for (unsigned i = 0; i < sizeof handles / sizeof handles[0]; ++i) {
                  data.obj = handles[i];
                  if (!data.obj || !vpi_register_cb(&data))
                        fail("cbStmt", "registration failed");
            }
            vpi_printf("issue4549 VPI PASSED\n");
      }
      return 0;
}

static PLI_INT32 on_action(p_cb_data cb)
{
      if (cb->obj == dead_if_action) dead_if_hits += 1;
      else if (cb->obj == dead_else_action) dead_else_hits += 1;
      else if (cb->obj == repeat_action) repeat_hits += 1;
      return 0;
}

static PLI_INT32 finish(p_cb_data cb)
{
      (void)cb;
      if (dead_if_hits != 0)
            fail("cbStmt", "unrun folded if pass action fired");
      if (dead_else_hits != 0)
            fail("cbStmt", "unrun folded else action fired");
      if (repeat_hits != 1)
            fail("cbStmt", "repeat zero action did not execute once");
      return 0;
}

static void register_probe(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = inspect;
      vpi_register_cb(&cb);
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = finish;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};
