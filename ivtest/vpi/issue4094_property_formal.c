/* Issue #4094: property formal declarations are ordered VPI children of their
   property declaration. */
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

static void check_property(const char*path, const char*const*expected,
			   int nformal)
{
      vpiHandle prop = lookup(path);
      if (!prop) {
	    fail(path, "null property");
	    return;
      }
      if (vpi_get(vpiType, prop) != vpiPropertyDecl)
	    fail(path, "not vpiPropertyDecl");

      /* Release a first iterator after one scan; the saved child handle and
	 the next full iteration must stay valid and ordered. */
      vpiHandle early = vpi_iterate(vpiPropFormalDecl, prop);
      vpiHandle saved_first = early ? vpi_scan(early) : 0;
      if (early) vpi_free_object(early);
      if (nformal == 0 && saved_first)
	    fail(path, "unexpected formal");

      vpiHandle iter = vpi_iterate(vpiPropFormalDecl, prop);
      int count = 0;
      vpiHandle item;
      while (iter && (item = vpi_scan(iter))) {
	    if (count == 0 && saved_first
		&& !vpi_compare_objects(item, saved_first))
		  fail(path, "first formal handle changed after iterator release");
	    if (vpi_get(vpiType, item) != vpiPropFormalDecl)
		  fail(path, "formal has wrong type");
	    const char*name = vpi_get_str(vpiName, item);
	    if (count >= nformal || !name || strcmp(name, expected[count]) != 0)
		  fail(path, "formal order or name mismatch");
	    if (vpi_get(vpiDirection, item) != vpiInput)
		  fail(path, "formal direction is not vpiInput");
	    vpiHandle parent = vpi_handle(vpiParent, item);
	    if (!parent || !vpi_compare_objects(parent, prop))
		  fail(path, "formal parent is not the property");
	    count += 1;
      }
      if (count != nformal)
	    fail(path, "formal count mismatch");
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      static const char*const order[] = {"zeta", "alpha", "middle", "beta"};
      check_property("issue4094_property_formal.s1.p_order", order, 4);
      check_property("issue4094_property_formal.s2.p_order", order, 4);
      check_property("issue4094_property_formal.s1.p_empty", 0, 0);
      check_property("issue4094_property_formal.s2.p_empty", 0, 0);

      vpiHandle s1_prop = lookup("issue4094_property_formal.s1.p_order");
      vpiHandle s2_prop = lookup("issue4094_property_formal.s2.p_order");
      if (s1_prop && s2_prop && vpi_compare_objects(s1_prop, s2_prop))
	    fail("instances", "property handles share identity");
      vpiHandle s1_iter = vpi_iterate(vpiPropFormalDecl, s1_prop);
      vpiHandle s2_iter = vpi_iterate(vpiPropFormalDecl, s2_prop);
      vpiHandle s1_first = s1_iter ? vpi_scan(s1_iter) : 0;
      vpiHandle s2_first = s2_iter ? vpi_scan(s2_iter) : 0;
      if (s1_first && s2_first && vpi_compare_objects(s1_first, s2_first))
	    fail("instances", "formal handles share identity");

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
      d.tfname = "$prop4094_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
