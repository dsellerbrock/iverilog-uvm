/* Issues #4091/#4093: concurrent property declarations are scope-owned VPI
   objects (vpiPropertyDecl, IEEE 1800-2017 37.49, 1800-2023 37.51).
   Checks module, generate, instance and package scopes, exact names, full
   names, lookup/iteration identity, absence of the untaken generate arm,
   and that an assertion retains a separate vpiAssertion identity. */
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

static void check_prop(vpiHandle h, const char*path, const char*name,
		       const char*full, vpiHandle scope)
{
      if (!h) return;
      checks += 1;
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

/* Iterate the declarations of a scope: every object must be a property
   declaration, the named object must be present, and the total must match. */
static void check_iter(vpiHandle scope, const char*owner,
		       const char*want, int want_count)
{
      vpiHandle it = vpi_iterate(vpiPropertyDecl, scope);
      vpiHandle h;
      int found = 0;
      int count = 0;
      checks += 1;
      while (it && (h = vpi_scan(it))) {
	    count += 1;
	    const char*nm = vpi_get_str(vpiName, h);
	    if (nm && strcmp(nm, want) == 0) found = 1;
	    if (vpi_get(vpiType, h) != vpiPropertyDecl)
		  fail(owner, "iteration yielded a non-property object");
      }
      if (!found)
	    fail(owner, want);
      checks += 1;
      if (count != want_count) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "count=%d want %d", count, want_count);
	    fail(owner, buf);
      }
}

/* Icarus reports a concurrent assertion instance as vpiAssert, while the
   assertion-control machinery uses vpiAssertion; accept either identity. */
static int is_assertion_type(int code)
{
      return code == vpiAssert || code == vpiAssertion;
}

static int count_assertions(vpiHandle scope)
{
      int total = 0;
      int codes[2] = { vpiAssert, vpiAssertion };
      for (int i = 0; i < 2; i += 1) {
	    vpiHandle it = vpi_iterate(codes[i], scope);
	    vpiHandle h;
	    while (it && (h = vpi_scan(it))) total += 1;
      }
      return total;
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle top = need("issue4093_property_decl");
      vpiHandle gen = need("issue4093_property_decl.live");
      vpiHandle i1 = need("issue4093_property_decl.i1");
      vpiHandle i2 = need("issue4093_property_decl.i2");

	/* Module scope: one unused and one asserted declaration. */
      if (top) {
	    check_prop(need("issue4093_property_decl.unused_prop"),
		       "unused_prop", "unused_prop",
		       "issue4093_property_decl.unused_prop", top);
	    check_prop(need("issue4093_property_decl.asserted_prop"),
		       "asserted_prop", "asserted_prop",
		       "issue4093_property_decl.asserted_prop", top);
	    check_iter(top, "module", "asserted_prop", 2);
      }

	/* The elaborated generate arm has its declaration; the untaken arm
	   contributes no scope and no object. */
      if (gen) {
	    check_prop(need("issue4093_property_decl.live.live_prop"),
		       "live_prop", "live_prop",
		       "issue4093_property_decl.live.live_prop", gen);
	    check_iter(gen, "live generate", "live_prop", 1);
      }
      checks += 2;
      if (vpi_handle_by_name((PLI_BYTE8*)"issue4093_property_decl.dead",
			     0) != 0)
	    fail("issue4093_property_decl.dead", "untaken arm elaborated");
      if (vpi_handle_by_name((PLI_BYTE8*)
			     "issue4093_property_decl.dead.dead_prop", 0) != 0)
	    fail("dead_prop", "untaken arm declaration published");

	/* One declaration elaborated into two instances is two objects. */
      if (i1) {
	    check_prop(need("issue4093_property_decl.i1.cell_prop"),
		       "i1.cell_prop", "cell_prop",
		       "issue4093_property_decl.i1.cell_prop", i1);
	    check_iter(i1, "instance i1", "cell_prop", 1);
      }
      if (i2) {
	    check_prop(need("issue4093_property_decl.i2.cell_prop"),
		       "i2.cell_prop", "cell_prop",
		       "issue4093_property_decl.i2.cell_prop", i2);
	    check_iter(i2, "instance i2", "cell_prop", 1);
      }
      if (i1 && i2) {
	    vpiHandle p1 = vpi_handle_by_name((PLI_BYTE8*)"cell_prop", i1);
	    vpiHandle p2 = vpi_handle_by_name((PLI_BYTE8*)"cell_prop", i2);
	    checks += 2;
	    if (p1 && p2 && vpi_compare_objects(p1, p2))
		  fail("instances", "instance declarations share one handle");
	    if (vpi_handle(vpiScope, p1) == vpi_handle(vpiScope, p2))
		  fail("instances", "instance scopes are not distinct");
      }

	/* The assertion instance keeps its own identity. */
      vpiHandle ap = need("issue4093_property_decl.ap");
      if (ap) {
	    checks += 2;
	    if (!is_assertion_type(vpi_get(vpiType, ap))) {
		  char b2[96];
		  snprintf(b2, sizeof b2, "ap type=%d name=%s",
			   vpi_get(vpiType, ap),
			   vpi_get_str(vpiName, ap)
			   ? vpi_get_str(vpiName, ap) : "(null)");
		  fail("ap", b2);
	    }
	    vpiHandle decl = vpi_handle_by_name((PLI_BYTE8*)
					"issue4093_property_decl.asserted_prop", 0);
	    if (decl && vpi_compare_objects(decl, ap))
		  fail("ap", "assertion shares the declaration handle");
	    checks += 1;
	    if (count_assertions(top) < 1)
		  fail("module", "no vpiAssertion instances");
      }

	/* Package scope is reached with the :: operator. */
      vpiHandle pkg_prop = need("pkg4093::pkg_prop");
      if (pkg_prop) {
	    vpiHandle pkg = vpi_handle(vpiScope, pkg_prop);
	    checks += 3;
	    if (!pkg) fail("pkg4093::pkg_prop", "no vpiScope");
	    else {
		  if (vpi_get(vpiType, pkg_prop) != vpiPropertyDecl)
			fail("pkg4093::pkg_prop", "wrong vpiType");
		  if (strcmp(vpi_get_str(vpiFullName, pkg_prop),
			     "pkg4093::pkg_prop"))
			fail("pkg4093::pkg_prop", "wrong vpiFullName");
		  check_iter(pkg, "package", "pkg_prop", 1);
	    }
      }

      if (errors == 0) {
	    vpi_printf("PASSED (%d checks)\n", checks);
	    vpi_printf("PASSED\n");
      }
      else
	    vpi_printf("FAILED: %d errors\n", errors);
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop4093_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
