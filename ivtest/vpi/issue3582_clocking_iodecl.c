/* Issue #3582: clocking input/output declarations are VPI objects
   (vpiClockingIODecl, IEEE 1800-2017 37.46, 1800-2023 37.48). Checks
   lookup by hierarchical name, iteration from the clocking block, names,
   parent/scope, directions, and the referenced expression/net. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int errors;
static int checks;

static void fail(const char*what, const char*detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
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

static void check_io(vpiHandle h, const char*path, const char*name,
		     const char*full, int direction, const char*expr_path,
		     vpiHandle parent, vpiHandle scope)
{
      if (!h) return;
      checks += 1;
      if (vpi_get(vpiType, h) != vpiClockingIODecl) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "type=%d", vpi_get(vpiType, h));
	    fail(path, buf);
	    return;
      }
      const char*got = vpi_get_str(vpiName, h);
      if (!got || strcmp(got, name))
	    fail(path, "wrong vpiName");
      got = vpi_get_str(vpiFullName, h);
      if (!got || strcmp(got, full))
	    fail(path, "wrong vpiFullName");
      checks += 1;
      if (vpi_get(vpiDirection, h) != direction) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "direction=%d", vpi_get(vpiDirection, h));
	    fail(path, buf);
      }
      if (vpi_handle(vpiParent, h) != parent)
	    fail(path, "wrong vpiParent");
      if (vpi_handle(vpiScope, h) != scope)
	    fail(path, "wrong vpiScope");
      vpiHandle expr = vpi_handle(vpiExpr, h);
      vpiHandle target = expr_path
	    ? vpi_handle_by_name((PLI_BYTE8*)expr_path, 0) : 0;
      checks += 1;
      if (!expr)
	    fail(path, "missing vpiExpr");
      else if (!target || !vpi_compare_objects(expr, target))
	    fail(path, "vpiExpr does not resolve to the referenced net");
}

static void check_iter(vpiHandle block, int want_count)
{
      static const char*want_names[] = { "data", "ack", "bidir" };
      vpiHandle it = vpi_iterate(vpiClockingIODecl, block);
      vpiHandle h;
      int count = 0;
      checks += 1;
      while (it && (h = vpi_scan(it))) {
	    if (vpi_get(vpiType, h) != vpiClockingIODecl) {
		  fail("iteration", "yielded a non-clocking-io object");
		  continue;
	    }
	    const char*nm = vpi_get_str(vpiName, h);
	    if (count >= 3 || !nm || strcmp(nm, want_names[count]))
		  fail("iteration", "wrong io declaration order or name");
	    count += 1;
      }
      checks += 1;
      if (count != want_count) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "count=%d want=%d", count, want_count);
	    fail("iteration", buf);
      }
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle top = need("issue3582_clocking_iodecl");
      vpiHandle bif = need("issue3582_clocking_iodecl.bif");
      vpiHandle cb = need("issue3582_clocking_iodecl.bif.cb");
      vpiHandle data = need("issue3582_clocking_iodecl.bif.cb.data");
      vpiHandle ack = need("issue3582_clocking_iodecl.bif.cb.ack");
      vpiHandle bidir = need("issue3582_clocking_iodecl.bif.cb.bidir");
      if (top && bif && cb) {
	    check_io(data, "cb.data", "data",
		     "issue3582_clocking_iodecl.bif.cb.data", vpiInput,
		     "issue3582_clocking_iodecl.bif.data", cb, bif);
	    check_io(ack, "cb.ack", "ack",
		     "issue3582_clocking_iodecl.bif.cb.ack", vpiOutput,
		     "issue3582_clocking_iodecl.bif.ack", cb, bif);
	    check_io(bidir, "cb.bidir", "bidir",
		     "issue3582_clocking_iodecl.bif.cb.bidir", vpiInout,
		     "issue3582_clocking_iodecl.bif.bidir", cb, bif);
	    check_iter(cb, 3);
      }
      if (errors == 0) {
	    vpi_printf("PASSED (%d checks)\n", checks);
	    vpi_printf("PASSED\n");
      } else {
	    vpi_printf("FAILED: %d errors\n", errors);
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop3582_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
