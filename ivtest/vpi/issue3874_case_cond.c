/*
 * Ordinary VPI case statements expose their source selector through the
 * vpiCondition relation (IEEE 1800-2017 37.70, IEEE 1800-2023 37.72).
 */
#include <string.h>
#include <vpi_user.h>

static int failed;

static void fail(const char *message)
{
      vpi_printf("FAIL issue3874 %s\n", message);
      failed = 1;
}

static vpiHandle find_stmt(vpiHandle parent, int type, unsigned *skip)
{
      vpiHandle iter = vpi_iterate(vpiStmt, parent);
      vpiHandle stmt, match;

      while (iter && (stmt = vpi_scan(iter))) {
	    if (vpi_get(vpiType, stmt) == type) {
		  if (!*skip) {
			vpi_free_object(iter);
			return stmt;
		  }
		  --*skip;
	    }
	    match = find_stmt(stmt, type, skip);
	    if (match) {
		  vpi_free_object(iter);
		  return match;
	    }
      }
      return 0;
}

static vpiHandle nth_stmt(vpiHandle parent, int type, unsigned index)
{
      return find_stmt(parent, type, &index);
}

static PLI_INT32 check_calltf(PLI_BYTE8 *ud)
{
      vpiHandle task = vpi_handle_by_name("top.work", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle x = vpi_handle_by_name("top.x", 0);
      vpiHandle stmt, cond;
      const char *name;
      s_vpi_value value;
      unsigned index;

      (void)ud;

      if (!root || !x) {
	    fail("missing task or selector variable");
	    return 0;
      }

      for (index = 0; index < 2; index += 1) {
	    stmt = nth_stmt(root, vpiCase, index);
	    if (!stmt) {
		  fail("case statement is missing");
		  continue;
	    }
	    cond = vpi_handle(vpiCondition, stmt);
	    if (!cond) {
		  fail("case selector is null");
		  continue;
	    }
	    if (vpi_get(vpiType, cond) != vpiReg) {
		  fail("case selector is not the selector variable");
		  continue;
	    }
	    name = vpi_get_str(vpiName, cond);
	    if (!name || strcmp(name, "x") != 0) {
		  fail("case selector has the wrong name");
		  continue;
	    }
	    value.format = vpiIntVal;
	    vpi_get_value(cond, &value);
	    if (value.value.integer != 1) {
		  fail("case selector does not read the live value");
		  continue;
	    }
      }

      vpi_printf("cases checked\n");
      if (!failed)
	    vpi_printf("PASS\n");
      return 0;
}

static void register_funcs(void)
{
      s_vpi_systf_data tf;

      tf.type = vpiSysTask;
      tf.tfname = "$check_case_cond";
      tf.calltf = check_calltf;
      tf.compiletf = 0;
      tf.sizetf = 0;
      tf.user_data = 0;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      register_funcs,
      0
};
