/* Issue #3047: an assignment repeat-control object must be reachable from
   the assignment and expose its count expression and event control. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int errors;
static int checks;
static const char*top = "issue3047_vpi_assignment_repeat_control";

static void fail(const char*path, const char*what)
{
      vpi_printf("FAIL: %s: %s\n", path, what);
      errors += 1;
}

static vpiHandle need(const char*path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      checks += 1;
      if (!h)
	    fail(path, "not found");
      return h;
}

static vpiHandle find_assign(vpiHandle block, const char*name)
{
      vpiHandle it = vpi_iterate(vpiStmt, block), stmt;
      while (it && (stmt = vpi_scan(it))) {
	    vpiHandle lhs;
	    const char*lname;
	    if (vpi_get(vpiType, stmt) != vpiAssignment)
		  continue;
	    lhs = vpi_handle(vpiLhs, stmt);
	    lname = lhs ? vpi_get_str(vpiName, lhs) : 0;
	    if (lname && !strcmp(lname, name))
		  return stmt;
      }
      fail(name, "assignment not found");
      return 0;
}

static void check_repeat(vpiHandle block, const char*name, int count,
			 int variable_count, int expect_repeat)
{
      vpiHandle assign = find_assign(block, name);
      vpiHandle rc, ec, cnt;
      if (!assign)
	    return;
      rc = vpi_handle(vpiRepeatControl, assign);
      checks += 1;
      if (!expect_repeat) {
	    if (rc)
		  fail(name, "unexpected vpiRepeatControl");
	    return;
      }
      if (!rc) {
	    fail(name, "vpiRepeatControl is NULL");
	    return;
      }
      checks += 1;
      if (vpi_get(vpiType, rc) != vpiRepeatControl)
	    fail(name, "wrong vpiRepeatControl type");
      checks += 1;
      if (vpi_handle(vpiParent, rc) != assign)
	    fail(name, "repeat control has wrong vpiParent");
      ec = vpi_handle(vpiEventControl, rc);
      checks += 1;
      if (!ec) {
	    fail(name, "missing vpiEventControl");
      } else {
	    checks += 1;
	    if (vpi_get(vpiType, ec) != vpiEventControl)
		  fail(name, "wrong vpiEventControl type");
	    checks += 1;
	    if (vpi_handle(vpiParent, ec) != rc)
		  fail(name, "event control has wrong vpiParent");
	    checks += 1;
	    if (vpi_handle(vpiStmt, ec) != 0)
		  fail(name, "event control vpiStmt is not NULL");
      }
      cnt = vpi_handle(vpiExpr, rc);
      checks += 1;
      if (!cnt) {
	    fail(name, "missing repeat count expression");
      } else if (!variable_count) {
	    s_vpi_value v;
	    v.format = vpiIntVal;
	    vpi_get_value(cnt, &v);
	    checks += 1;
	    if (v.value.integer != count) {
		  char buf[64];
		  snprintf(buf, sizeof buf, "count=%d, want %d",
			   (int)v.value.integer, count);
		  fail(name, buf);
	    }
      }
}

static PLI_INT32 check_all(PLI_BYTE8 *user_data)
{
      char path[256];
      vpiHandle task, stmt;
      (void)user_data;
      snprintf(path, sizeof path, "%s.inspect_me", top);
      task = need(path);
      stmt = task ? vpi_handle(vpiStmt, task) : 0;
      checks += 1;
      if (!stmt) {
	    fail(path, "missing task statement");
      } else {
	    check_repeat(stmt, "x1", 2, 0, 1);
	    check_repeat(stmt, "x2", 3, 0, 1);
	    check_repeat(stmt, "x3", 0, 0, 0);
	    check_repeat(stmt, "x4", 0, 0, 0);
	    check_repeat(stmt, "x5", 1, 0, 1);
	    check_repeat(stmt, "x6", 0, 0, 1);
	    check_repeat(stmt, "x7", 0, 1, 1);
      }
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
      d.tfname = "$prop3047_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
