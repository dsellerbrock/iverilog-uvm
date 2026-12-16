/* Issue #4092: properties declared inside named clocking blocks are attached
   to the block handle and resolve in the block's VPI name space. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int errors;

static void fail(const char*what, const char*detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
      errors += 1;
}

static vpiHandle lookup(const char*name)
{
      return vpi_handle_by_name((PLI_BYTE8*)name, 0);
}

static void check_property(const char*path, vpiHandle cb)
{
      vpiHandle prop = lookup(path);
      if (!prop) {
	    fail(path, "null");
	    return;
      }
      if (vpi_get(vpiType, prop) != vpiPropertyDecl)
	    fail(path, "not vpiPropertyDecl");
      const char*name = vpi_get_str(vpiName, prop);
      const char*full = vpi_get_str(vpiFullName, prop);
      if (!name || strcmp(name, "p") != 0)
	    fail(path, "wrong name");
      if (!full || strcmp(full, path) != 0)
	    fail(path, "wrong full name");
      vpiHandle parent = vpi_handle(vpiParent, prop);
      if (!parent || !vpi_compare_objects(parent, cb))
	    fail(path, "parent is not the clocking block");
}

static vpiHandle find_block(vpiHandle scope, const char*name)
{
      vpiHandle iter = vpi_iterate(vpiClockingBlock, scope);
      vpiHandle item;
      while (iter && (item = vpi_scan(iter))) {
	    const char*nm = vpi_get_str(vpiName, item);
	    if (strcmp(nm ? nm : "", name) == 0) {
		  vpi_free_object(iter);
		  return item;
	    }
      }
      return 0;
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle i1 = lookup("issue4092_clocking_property.i1");
      vpiHandle i1_cb1 = lookup("issue4092_clocking_property.i1.cb1");
      vpiHandle i1_cb2 = lookup("issue4092_clocking_property.i1.cb2");
      vpiHandle prop_i1_cb1 = lookup("issue4092_clocking_property.i1.cb1.p");
      vpiHandle prop_i1_cb2 = lookup("issue4092_clocking_property.i1.cb2.p");
      vpiHandle prop_i2_cb1 = lookup("issue4092_clocking_property.i2.cb1.p");
      vpiHandle prop_i2_cb2 = lookup("issue4092_clocking_property.i2.cb2.p");
      vpiHandle prop_g_cb1 = lookup("issue4092_clocking_property.g.ig.cb1.p");
      vpiHandle prop_g_cb2 = lookup("issue4092_clocking_property.g.ig.cb2.p");

      if (!i1) fail("i1", "null");
      if (!i1_cb1) fail("i1.cb1", "null");
      if (!i1_cb2) fail("i1.cb2", "null");
      if (i1_cb1) check_property("issue4092_clocking_property.i1.cb1.p", i1_cb1);
      if (i1_cb2) check_property("issue4092_clocking_property.i1.cb2.p", i1_cb2);
      check_property("issue4092_clocking_property.i2.cb1.p", lookup(
	    "issue4092_clocking_property.i2.cb1"));
      check_property("issue4092_clocking_property.i2.cb2.p", lookup(
	    "issue4092_clocking_property.i2.cb2"));
      check_property("issue4092_clocking_property.g.ig.cb1.p", lookup(
	    "issue4092_clocking_property.g.ig.cb1"));
      check_property("issue4092_clocking_property.g.ig.cb2.p", lookup(
	    "issue4092_clocking_property.g.ig.cb2"));

      if (prop_i1_cb1 && prop_i1_cb2
	  && vpi_compare_objects(prop_i1_cb1, prop_i1_cb2))
	    fail("distinct blocks", "same property handle");
      if (prop_i1_cb1 && prop_i2_cb1
	  && vpi_compare_objects(prop_i1_cb1, prop_i2_cb1))
	    fail("distinct instances", "same property handle");
      if (prop_i2_cb1 && prop_i2_cb2
	  && vpi_compare_objects(prop_i2_cb1, prop_i2_cb2))
	    fail("distinct i2 blocks", "same property handle");
      if (prop_i1_cb1 && prop_g_cb1
	  && vpi_compare_objects(prop_i1_cb1, prop_g_cb1))
	    fail("distinct generate instance", "same property handle");

      if (i1_cb1) {
	    vpiHandle rel = vpi_handle_by_name((PLI_BYTE8*)"p", i1_cb1);
	    if (!rel || !prop_i1_cb1
		|| !vpi_compare_objects(rel, prop_i1_cb1))
		  fail("relative cb lookup", "p is not the block property");
	    vpiHandle iter = vpi_iterate(vpiPropertyDecl, i1_cb1);
	    vpiHandle item = iter ? vpi_scan(iter) : 0;
	    if (!item || strcmp(vpi_get_str(vpiName, item), "p") != 0)
		  fail("iterate cb1 property", "missing p");
	    if (iter && vpi_scan(iter))
		  fail("iterate cb1 property", "extra property");
      }

      if (lookup("issue4092_clocking_property.i1.p"))
	    fail("bare interface property", "top.i1.p must miss");
      if (lookup("issue4092_clocking_property.i1.q"))
	    fail("anonymous block property", "top.i1.q must miss");
      if (lookup("issue4092_clocking_property.dead.ig.cb1.p"))
	    fail("inactive generate arm", "must miss");
      if (i1) {
	    vpiHandle iter = vpi_iterate(vpiPropertyDecl, i1);
	    if (iter && vpi_scan(iter))
		  fail("interface scope properties", "clocking properties leaked");
	    vpiHandle anon = find_block(i1, "");
	    if (!anon)
		  fail("anonymous block", "not iterable");
	    else {
		  const char*nm = vpi_get_str(vpiName, anon);
		  if (nm && *nm)
			fail("anonymous block", "published a name");
		  vpiHandle piter = vpi_iterate(vpiPropertyDecl, anon);
		  vpiHandle item = piter ? vpi_scan(piter) : 0;
		  if (!item || strcmp(vpi_get_str(vpiName, item), "q") != 0)
			fail("anonymous block property", "missing q");
	    }
      }

      if (errors == 0) {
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
      d.tfname = "$prop4092_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
