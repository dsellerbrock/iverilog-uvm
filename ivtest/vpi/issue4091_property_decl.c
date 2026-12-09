/* Issue #4091: concurrent property declarations are scope-owned VPI
   objects (vpiPropertyDecl, IEEE 1800-2017 37.49, 1800-2023 37.51).
   Module, generate and package scopes must expose them by name and by
   iteration, with the declared name, full name and owning scope. */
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

static vpiHandle need(const char*path, vpiHandle scope)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, scope);
      checks += 1;
      if (!h)
	    fail(path, "not found");
      return h;
}

static void check_one(const char*path, const char*name, const char*full,
		      vpiHandle scope)
{
      vpiHandle h = need(path, 0);
      if (!h) return;
      if (vpi_get(vpiType, h) != vpiPropertyDecl) {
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

static void check_iter(vpiHandle scope, const char*owner,
		       const char*want)
{
      vpiHandle it = vpi_iterate(vpiPropertyDecl, scope);
      vpiHandle h;
      int found = 0;
      checks += 1;
      while (it && (h = vpi_scan(it))) {
	    const char*nm = vpi_get_str(vpiName, h);
	    if (nm && strcmp(nm, want) == 0) found = 1;
	    if (vpi_get(vpiType, h) != vpiPropertyDecl)
		  fail(owner, "iteration yielded a non-property object");
      }
      if (!found)
	    fail(owner, want);
}

static PLI_INT32 setup(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle top = need("issue4091_property_decl", 0);
      vpiHandle gen = need("issue4091_property_decl.gen", 0);

      if (top) {
	    check_one("issue4091_property_decl.top_prop", "top_prop",
		      "issue4091_property_decl.top_prop", top);
	    check_iter(top, "module", "top_prop");
      }
      if (gen) {
	    check_one("issue4091_property_decl.gen.gen_prop", "gen_prop",
		      "issue4091_property_decl.gen.gen_prop", gen);
	    check_iter(gen, "generate", "gen_prop");
      }

	  /* Package scopes are reached with the :: scope operator. */
      vpiHandle pkg_prop = need("pkg4091::pkg_prop", 0);
      if (pkg_prop) {
	    vpiHandle pkg = vpi_handle(vpiScope, pkg_prop);
	    checks += 1;
	    if (!pkg) fail("pkg4091::pkg_prop", "no vpiScope");
	    else {
		  if (vpi_get(vpiType, pkg_prop) != vpiPropertyDecl)
			fail("pkg4091::pkg_prop", "wrong vpiType");
		  if (strcmp(vpi_get_str(vpiFullName, pkg_prop),
			     "pkg4091::pkg_prop"))
			fail("pkg4091::pkg_prop", "wrong vpiFullName");
		  check_iter(pkg, "package", "pkg_prop");
	    }
      }
      return 0;
}

static PLI_INT32 check(PLI_BYTE8*ud)
{
      (void)ud;
      if (errors == 0)
	    vpi_printf("PASSED (%d checks)\n", checks);
      else
	    vpi_printf("FAILED: %d errors\n", errors);
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop4091_setup";
      d.calltf = setup;
      vpi_register_systf(&d);
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop4091_check";
      d.calltf = check;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
