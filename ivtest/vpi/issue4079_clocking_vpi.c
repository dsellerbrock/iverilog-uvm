/* Issue #4079: clocking block declarations are scope-owned VPI objects
   (vpiClockingBlock, IEEE 1800-2017 14.3/37.46, 1800-2023 37.48). Checks
   named and unnamed declarations, per-instance identity in two interface
   instances, a generate-arm instance, absence of the untaken arm, and that
   an event with an internal-looking name is not a clocking object. */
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

static void check_block(vpiHandle h, const char*path, const char*name,
			const char*full, vpiHandle scope)
{
      if (!h) return;
      checks += 1;
      if (vpi_get(vpiType, h) != vpiClockingBlock) {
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
      if (vpi_handle(vpiScope, h) != scope)
	    fail(path, "wrong vpiScope");
}

/* Iterate the clocking blocks of one scope and report the named and
   unnamed counts; every object must have the expected type. */
static void check_iter(vpiHandle scope, const char*owner,
		       int want_named, int want_unnamed, const char*name)
{
      vpiHandle it = vpi_iterate(vpiClockingBlock, scope);
      vpiHandle h;
      int named = 0;
      int unnamed = 0;
      int found = 0;
      checks += 1;
      while (it && (h = vpi_scan(it))) {
	    if (vpi_get(vpiType, h) != vpiClockingBlock) {
		  fail(owner, "iteration yielded a non-clocking object");
		  continue;
	    }
	    const char*nm = vpi_get_str(vpiName, h);
	    if (nm && *nm) {
		  named += 1;
		  if (name && strcmp(nm, name) == 0) found = 1;
	    } else {
		  unnamed += 1;
	    }
      }
      if (name && !found)
	    fail(owner, name);
      checks += 1;
      if (named != want_named || unnamed != want_unnamed) {
	    char buf[80];
	    snprintf(buf, sizeof buf, "named=%d unnamed=%d want %d/%d",
		     named, unnamed, want_named, want_unnamed);
	    fail(owner, buf);
      }
}

static int has_named_child(vpiHandle scope, const char*name)
{
      vpiHandle it = vpi_iterate(vpiClockingBlock, scope);
      vpiHandle h;
      int found = 0;
      while (it && (h = vpi_scan(it))) {
	    const char*nm = vpi_get_str(vpiName, h);
	    if (nm && strcmp(nm, name) == 0) found = 1;
      }
      return found;
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle top = need("issue4079_clocking_vpi");
      vpiHandle i1 = need("issue4079_clocking_vpi.i1");
      vpiHandle i2 = need("issue4079_clocking_vpi.i2");
      vpiHandle gen_i = need("issue4079_clocking_vpi.gen.gi");

	/* Named module-scope declaration. */
      if (top) {
	    check_block(need("issue4079_clocking_vpi.mcb"), "mcb", "mcb",
			"issue4079_clocking_vpi.mcb", top);
	    check_iter(top, "module", 1, 1, "mcb");
	    checks += 3;
	    if (has_named_child(top, "$default_clocking"))
		  fail("module", "internal default key exposed as a name");
	    if (has_named_child(top, "_ivl_cbtrig$decoy"))
		  fail("module", "decoy event became a clocking object");
	    vpiHandle decoy = vpi_handle_by_name((PLI_BYTE8*)
				    "issue4079_clocking_vpi._ivl_cbtrig$decoy", 0);
	    if (decoy && vpi_get(vpiType, decoy) == vpiClockingBlock)
		  fail("decoy", "event resolved as a clocking block");
      }

	/* Per-instance identity: two instances of one interface. */
      if (i1) {
	    check_block(need("issue4079_clocking_vpi.i1.cb"), "i1.cb", "cb",
			"issue4079_clocking_vpi.i1.cb", i1);
	    check_iter(i1, "instance i1", 1, 0, "cb");
      }
      if (i2) {
	    check_block(need("issue4079_clocking_vpi.i2.cb"), "i2.cb", "cb",
			"issue4079_clocking_vpi.i2.cb", i2);
	    check_iter(i2, "instance i2", 1, 0, "cb");
      }
      if (i1 && i2) {
	    vpiHandle b1 = vpi_handle_by_name((PLI_BYTE8*)
				    "issue4079_clocking_vpi.i1.cb", 0);
	    vpiHandle b2 = vpi_handle_by_name((PLI_BYTE8*)
				    "issue4079_clocking_vpi.i2.cb", 0);
	    checks += 3;
	    if (!b1 || !b2)
		  fail("instances", "missing per-instance block handle");
	    else {
		  if (vpi_compare_objects(b1, b2))
			fail("instances", "instance blocks share one handle");
		  if (vpi_handle(vpiScope, b1) == vpi_handle(vpiScope, b2))
			fail("instances", "instance scopes are not distinct");
	    }
      }

	/* Instance inside a taken generate arm; the untaken arm has no
	   scope and publishes nothing. */
      if (gen_i) {
	    check_block(need("issue4079_clocking_vpi.gen.gi.cb"),
			"gen.gi.cb", "cb",
			"issue4079_clocking_vpi.gen.gi.cb", gen_i);
	    check_iter(gen_i, "generated instance", 1, 0, "cb");
      }
      checks += 2;
      if (vpi_handle_by_name((PLI_BYTE8*)"issue4079_clocking_vpi.dead",
			     0) != 0)
	    fail("issue4079_clocking_vpi.dead", "untaken arm elaborated");
      if (vpi_handle_by_name((PLI_BYTE8*)
			     "issue4079_clocking_vpi.dead.di.cb", 0) != 0)
	    fail("dead.di.cb", "untaken arm clocking block published");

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
      d.tfname = "$prop4079_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
