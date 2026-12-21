/* Issue #3044: a source wait statement must be exposed as vpiWait with its
   condition expression and body, not as a lowered begin/while wrapper. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int errors;
static int checks;

static void fail(const char*path, const char*what)
{
      vpi_printf("FAIL: %s: %s\n", path, what);
      errors += 1;
}

static PLI_INT32 check_all(PLI_BYTE8 *user_data)
{
      vpiHandle task, block, iter, stmt, cond, body, body_iter;
      const char*name;
      int children;
      (void)user_data;

      task = vpi_handle_by_name((PLI_BYTE8*)"top.inspect_me", 0);
      checks += 1;
      if (!task) {
	    fail("top.inspect_me", "task not found");
	    vpi_printf("FAILED: %d errors\n", errors);
	    return 0;
      }
      block = vpi_handle(vpiStmt, task);
      checks += 1;
      if (!block) {
	    fail("top.inspect_me", "task statement not found");
	    vpi_printf("FAILED: %d errors\n", errors);
	    return 0;
      }
      iter = vpi_iterate(vpiStmt, block);
      checks += 1;
      stmt = iter ? vpi_scan(iter) : 0;
      if (!stmt) {
	    fail("top.inspect_me", "wait statement not found");
	    vpi_printf("FAILED: %d errors\n", errors);
	    return 0;
      }
      checks += 1;
      if (vpi_get(vpiType, stmt) != vpiWait) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "type=%d, want vpiWait",
		     (int)vpi_get(vpiType, stmt));
	    fail("wait", buf);
      }
      checks += 1;
      if (vpi_handle(vpiParent, stmt) != block)
	    fail("wait", "wrong vpiParent");

      cond = vpi_handle(vpiCondition, stmt);
      checks += 1;
      if (!cond) {
	    fail("wait", "missing vpiCondition");
      } else {
	    name = vpi_get_str(vpiName, cond);
	    checks += 1;
	    if (!name || strcmp(name, "go"))
		  fail("wait", "condition is not go");
      }

      body = vpi_handle(vpiStmt, stmt);
      checks += 1;
      if (!body) {
	    fail("wait", "missing vpiStmt body");
      } else {
	    checks += 1;
	    if (vpi_get(vpiType, body) != vpiSysTaskCall)
		  fail("wait", "body is not $display");
	    checks += 1;
	    if (vpi_handle(vpiParent, body) != stmt)
		  fail("wait", "body has wrong vpiParent");
	    name = vpi_get_str(vpiName, body);
	    checks += 1;
	    if (!name || strcmp(name, "$display"))
		  fail("wait", "body name is not $display");
      }

      children = 0;
      body_iter = vpi_iterate(vpiStmt, stmt);
      while (body_iter && (cond = vpi_scan(body_iter))) {
	    checks += 1;
	    if (vpi_get(vpiType, cond) != vpiSysTaskCall)
		  fail("wait", "unexpected lowered child under wait");
	    children += 1;
      }
      checks += 1;
      if (children != 1)
	    fail("wait", "wait must expose only its body child");

      if (errors == 0)
	    vpi_printf("PASSED\n");
      else
	    vpi_printf("FAILED: %d errors\n", errors);
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop3044_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
