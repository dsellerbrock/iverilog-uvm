/*
 * Preserve the source `wait (expr)` statement identity in VPI.
 *
 * IEEE 1800-2017 37.65 / IEEE 1800-2023 37.67 give a `wait (expr)` statement
 * the vpiWait type, while an `@` event control is vpiEventControl.  The
 * compiler lowers the source wait into an event control inside a retry loop,
 * so the two constructs are easy to confuse.
 */
#include <stdio.h>
#include <vpi_user.h>

static int nwait;
static int ncontrol;

static void scan_stmt(vpiHandle stmt)
{
      int type;
      vpiHandle iter, child;

      if (!stmt)
	    return;

      type = vpi_get(vpiType, stmt);
      if (type == vpiWait)
	    nwait += 1;
      if (type == vpiEventControl)
	    ncontrol += 1;

      iter = vpi_iterate(vpiStmt, stmt);
      while (iter && (child = vpi_scan(iter)))
	    scan_stmt(child);
}

static PLI_INT32 check_calltf(PLI_BYTE8 *ud)
{
      vpiHandle task = vpi_handle_by_name("top.work", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      int failures = 0;

      (void)ud;

      if (!root) {
	    vpi_printf("FAIL: cannot find top.work\n");
	    return 0;
      }

      scan_stmt(root);
      vpi_printf("waits=%d controls=%d\n", nwait, ncontrol);

      if (nwait != 1) {
	    vpi_printf("FAIL: expected one vpiWait statement, got %d\n", nwait);
	    failures += 1;
      }
      if (ncontrol != 1) {
	    vpi_printf("FAIL: expected one vpiEventControl for @, got %d\n",
		       ncontrol);
	    failures += 1;
      }
      if (failures == 0)
	    vpi_printf("PASS\n");

      return 0;
}

static void register_funcs(void)
{
      s_vpi_systf_data tf;

      tf.type = vpiSysTask;
      tf.tfname = "$check_wait_identity";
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
