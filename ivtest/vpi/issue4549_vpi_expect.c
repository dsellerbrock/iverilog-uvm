#include <string.h>
#include <vpi_user.h>

static int failed;
static int process_count;
static int expect_roots;
static int named_expect_roots;
static int begin_roots;
static int named_begin_expect_roots;
static int folded_if_actions;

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

      if (process_count != 9)
            fail("process", "wrong source process count");
      if (expect_roots != 4 || named_expect_roots != 2)
            fail("expect", "wrong direct expect process count");
      if (begin_roots != 3 || named_begin_expect_roots != 1)
            fail("begin", "wrong source begin process count");
      if (folded_if_actions != 1)
            fail("folded if action", "missing preserved conditional action");
      if (!failed)
            vpi_printf("issue4549 VPI PASSED\n");
      return 0;
}

static void register_probe(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = inspect;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};
