/* Issue #4098: attach property declarations and their formal metadata to
   named clocking blocks (IEEE 1800-2017 14.3/16.8/37.46/37.49, 1800-2023
   14.3/16.8/37.48/37.51). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static unsigned failures;
static unsigned checks;

static void fail(const char*what, const char*detail)
{
      vpi_printf("FAIL %s: %s\n", what, detail ? detail : "<null>");
      failures += 1;
}

static const char*str_of(vpiHandle h, int code)
{
      const char*s;
      if (!h) return 0;
      s = vpi_get_str(code, h);
      return s ? s : "";
}

static vpiHandle need(const char*path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      checks += 1;
      if (!h) fail(path, "missing");
      return h;
}

static vpiHandle get_formal(vpiHandle prop, unsigned want)
{
      vpiHandle it = vpi_iterate(vpiPropFormalDecl, prop);
      vpiHandle formal = 0;
      unsigned idx;
      for (idx = 0; idx <= want && it; idx += 1)
            formal = vpi_scan(it);
      if (formal && it) vpi_free_object(it);
      return formal;
}

static unsigned formal_count(vpiHandle prop)
{
      vpiHandle it = vpi_iterate(vpiPropFormalDecl, prop);
      vpiHandle formal;
      unsigned count = 0;
      while (it && (formal = vpi_scan(it))) count += 1;
      return count;
}

static int same_handle(vpiHandle a, vpiHandle b)
{
      return a && b && vpi_compare_objects(a, b);
}

static void check_prop(vpiHandle prop, const char*base,
                       const char*name, const char*full,
                       vpiHandle block, vpiHandle scope)
{
      checks += 1;
      if (!prop || vpi_get(vpiType, prop) != vpiPropertyDecl) {
            fail(base, "not a property declaration");
            return;
      }
      if (strcmp(str_of(prop, vpiName), name) != 0)
            fail(base, "wrong vpiName");
      if (strcmp(str_of(prop, vpiFullName), full) != 0)
            fail(base, "wrong vpiFullName");
      checks += 2;
      if (!same_handle(vpi_handle(vpiScope, prop), scope))
            fail(base, "wrong vpiScope");
      if (!same_handle(vpi_handle(vpiParent, prop), block))
            fail(base, "wrong vpiParent");
}

static void check_spec(vpiHandle formal, const char*base, int want_type,
                       int want_size, int want_signed)
{
      vpiHandle spec = formal ? vpi_handle(vpiTypespec, formal) : 0;
      checks += 1;
      if (want_type == 0) {
            if (spec) fail(base, "untyped formal has a typespec");
            return;
      }
      if (!spec || vpi_get(vpiType, spec) != want_type) {
            char buf[80];
            snprintf(buf, sizeof buf, "typespec=%d want=%d",
                     spec ? (int)vpi_get(vpiType, spec) : -1, want_type);
            fail(base, buf);
            return;
      }
      if (want_size >= 0 && vpi_get(vpiSize, spec) != want_size) {
            char buf[64];
            snprintf(buf, sizeof buf, "size=%d want=%d",
                     (int)vpi_get(vpiSize, spec), want_size);
            fail(base, buf);
      }
      if (want_signed >= 0 && vpi_get(vpiSigned, spec) != want_signed) {
            char buf[64];
            snprintf(buf, sizeof buf, "signed=%d want=%d",
                     (int)vpi_get(vpiSigned, spec), want_signed);
            fail(base, buf);
      }
}

static int int_value(vpiHandle expr)
{
      s_vpi_value v;
      if (!expr) return -1;
      v.format = vpiIntVal;
      vpi_get_value(expr, &v);
      return v.value.integer;
}

static void check_sysfunc(vpiHandle expr, const char*base, const char*name)
{
      checks += 1;
      if (!expr || vpi_get(vpiType, expr) != vpiSysFuncCall) {
            fail(base, "not a sysfunc call");
            return;
      }
      if (strcmp(str_of(expr, vpiName), name) != 0)
            fail(base, "wrong sysfunc name");
}

static void check_clockvar_default(vpiHandle formal, const char*base,
                                   vpiHandle module_x)
{
      vpiHandle expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      const char*full;
      checks += 1;
      if (!expr) {
            fail(base, "missing clockvar default expression");
            return;
      }
      if (same_handle(expr, module_x))
            fail(base, "default is the raw port, not a clockvar");
      if (vpi_get(vpiType, expr) == vpiConstant)
            fail(base, "clockvar default is a constant");
      full = str_of(expr, vpiFullName);
      if (!strstr(full, "cb1"))
            fail(base, "default is not bound to cb1");
}

static void check_instance(const char*base, int width)
{
      char path[128];
      vpiHandle u = need(base);
      vpiHandle cb1, cb2, same1, same2, pbase, onlycb, same_mod;
      vpiHandle modonly, inner, tick, module_x;
      vpiHandle formal, expr;
      vpiHandle iter, item;
      unsigned count, want;
      const char*names[3];

      snprintf(path, sizeof path, "%s.cb1", base);
      cb1 = need(path);
      snprintf(path, sizeof path, "%s.cb2", base);
      cb2 = need(path);
      snprintf(path, sizeof path, "%s.x", base);
      module_x = need(path);
      snprintf(path, sizeof path, "%s.inner", base);
      inner = need(path);
      snprintf(path, sizeof path, "%s.tick", base);
      tick = need(path);

      snprintf(path, sizeof path, "%s.cb1.same", base);
      same1 = need(path);
      snprintf(path, sizeof path, "%s.cb2.same", base);
      same2 = need(path);
      snprintf(path, sizeof path, "%s.cb1.pbase", base);
      pbase = need(path);
      snprintf(path, sizeof path, "%s.cb1.onlycb", base);
      onlycb = need(path);
      snprintf(path, sizeof path, "%s.same", base);
      same_mod = need(path);
      snprintf(path, sizeof path, "%s.modonly", base);
      modonly = need(path);

      snprintf(path, sizeof path, "%s.cb1.same", base);
      check_prop(same1, path, "same", path, cb1, u);
      snprintf(path, sizeof path, "%s.cb2.same", base);
      check_prop(same2, path, "same", path, cb2, u);
      snprintf(path, sizeof path, "%s.cb1.pbase", base);
      check_prop(pbase, path, "pbase", path, cb1, u);
      snprintf(path, sizeof path, "%s.cb1.onlycb", base);
      check_prop(onlycb, path, "onlycb", path, cb1, u);
      snprintf(path, sizeof path, "%s.same", base);
      check_prop(same_mod, path, "same", path, u, u);
      snprintf(path, sizeof path, "%s.modonly", base);
      check_prop(modonly, path, "modonly", path, u, u);

      checks += 4;
      if (same_handle(same1, same2)) fail(base, "cb1/cb2 share property");
      if (same_handle(same1, same_mod)) fail(base, "cb1/module share property");
      if (same_handle(same2, same_mod)) fail(base, "cb2/module share property");
      checks += 2;
      if (formal_count(same1) != 0) fail(base, "cb1.same has formals");
      if (formal_count(same2) != 0) fail(base, "cb2.same has formals");

	/* Relative lookup through the block namespace. */
      checks += 2;
      if (!same_handle(vpi_handle_by_name((PLI_BYTE8*)"same", cb1), same1))
            fail(base, "relative same lookup is wrong");
      if (!same_handle(vpi_handle_by_name((PLI_BYTE8*)"onlycb", cb1),
                       onlycb))
            fail(base, "relative onlycb lookup failed");
      snprintf(path, sizeof path, "%s.pbase", base);
      if (vpi_handle_by_name((PLI_BYTE8*)path, 0) != 0)
            fail(base, "clocking property leaked into module");
      snprintf(path, sizeof path, "%s.cb1.modonly", base);
      if (vpi_handle_by_name((PLI_BYTE8*)path, 0) != 0)
            fail(base, "module property visible in clocking block");

	/* Owner-specific iteration and order. */
      snprintf(path, sizeof path, "%s.cb1", base);
      iter = vpi_iterate(vpiPropertyDecl, cb1);
      names[0] = "same"; names[1] = "pbase"; names[2] = "onlycb";
      count = 0;
      while (iter && (item = vpi_scan(iter))) {
            if (count < 3 && strcmp(str_of(item, vpiName), names[count]) != 0)
                  fail(path, "cb1 property order/name mismatch");
            if (!same_handle(vpi_handle(vpiParent, item), cb1))
                  fail(path, "cb1 property parent mismatch");
            count += 1;
      }
      if (count != 3) fail(path, "cb1 property iteration count != 3");
      checks += 1;

      snprintf(path, sizeof path, "%s.cb2", base);
      iter = vpi_iterate(vpiPropertyDecl, cb2);
      count = 0;
      while (iter && (item = vpi_scan(iter))) {
            if (!same_handle(item, same2))
                  fail(path, "cb2 property iteration identity");
            count += 1;
      }
      if (count != 1) fail(path, "cb2 property iteration count != 1");
      checks += 1;

      snprintf(path, sizeof path, "%s", base);
      iter = vpi_iterate(vpiPropertyDecl, u);
      names[0] = "same"; names[1] = "modonly";
      count = 0;
      while (iter && (item = vpi_scan(iter))) {
            if (count < 2 && strcmp(str_of(item, vpiName), names[count]) != 0)
                  fail(path, "module property order/name mismatch");
            count += 1;
      }
      if (count != 2) fail(path, "module property iteration leaked clocking props");
      checks += 1;

	/* Formal metadata of cb1.pbase: clockvar default and data typespec. */
      snprintf(path, sizeof path, "%s.cb1.pbase.v", base);
      if (formal_count(pbase) != 1) fail(path, "pbase formal count");
      formal = get_formal(pbase, 0);
      if (!formal || strcmp(str_of(formal, vpiName), "v") != 0)
            fail(path, "pbase formal name");
      check_spec(formal, path, vpiBitTypespec, width, 0);
      check_clockvar_default(formal, path, module_x);

	/* Ordered formals, typespecs, defaults and relationships on onlycb. */
      snprintf(path, sizeof path, "%s.cb1.onlycb", base);
      if (formal_count(onlycb) != 10) {
            char buf[64];
            snprintf(buf, sizeof buf, "formal count=%u", formal_count(onlycb));
            fail(path, buf);
      }
      {
            static const char*want_names[10] = {
                  "a", "b", "v", "n", "qp", "qs", "dis", "restart",
                  "ic", "ev"
            };
            for (want = 0; want < 10; want += 1) {
                  formal = get_formal(onlycb, want);
                  if (!formal ||
                      strcmp(str_of(formal, vpiName), want_names[want]) != 0)
                        fail(path, "formal name/order mismatch");
                  if (formal && vpi_get(vpiDirection, formal) != vpiInput)
                        fail(path, "formal direction is not input");
                  if (formal && !same_handle(vpi_handle(vpiParent, formal),
                                               onlycb))
                        fail(path, "formal parent is not the property");
                  if (formal && !same_handle(vpi_handle(vpiScope, formal), u))
                        fail(path, "formal scope is not the module");
            }
      }

      formal = get_formal(onlycb, 0);
      check_spec(formal, "onlycb.a", 0, -1, -1);
      checks += 1;
      if (formal && vpi_handle(vpiExpr, formal))
            fail("onlycb.a", "untyped no-default formal has an expression");

      formal = get_formal(onlycb, 1);
      check_spec(formal, "onlycb.b", vpiBitTypespec, 4, 0);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiConstant ||
          int_value(expr) != 10)
            fail("onlycb.b", "default is not 4'b1010");

      formal = get_formal(onlycb, 2);
      check_spec(formal, "onlycb.v", vpiLogicTypespec, width, 1);
      check_clockvar_default(formal, "onlycb.v", module_x);

      formal = get_formal(onlycb, 3);
      check_spec(formal, "onlycb.n", vpiIntTypespec, 32, 1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 1;
      if (!expr || int_value(expr) != width + 1)
            fail("onlycb.n", "parameterized default is not W+1");

      formal = get_formal(onlycb, 4);
      check_spec(formal, "onlycb.qp", vpiPropertyTypespec, -1, -1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiPropertyInst ||
          !same_handle(vpi_handle(vpiPropertyDecl, expr), pbase))
            fail("onlycb.qp", "default does not resolve to cb1.pbase");

      formal = get_formal(onlycb, 5);
      check_spec(formal, "onlycb.qs", vpiSequenceTypespec, -1, -1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiSequenceInst ||
          !same_handle(vpi_handle(vpiSequenceDecl, expr), inner))
            fail("onlycb.qs", "default does not resolve to module inner");

      formal = get_formal(onlycb, 6);
      check_spec(formal, "onlycb.dis", vpiBitTypespec, 1, 0);
      check_sysfunc(formal ? vpi_handle(vpiExpr, formal) : 0,
                    "onlycb.dis", "$inferred_disable");

      formal = get_formal(onlycb, 7);
      check_spec(formal, "onlycb.restart", vpiBitTypespec, 1, 0);
      check_sysfunc(formal ? vpi_handle(vpiExpr, formal) : 0,
                    "onlycb.restart", "$inferred_restart");

      formal = get_formal(onlycb, 8);
      check_spec(formal, "onlycb.ic", vpiBitTypespec, 1, 0);
      check_sysfunc(formal ? vpi_handle(vpiExpr, formal) : 0,
                    "onlycb.ic", "$inferred_clock");

      formal = get_formal(onlycb, 9);
      check_spec(formal, "onlycb.ev", vpiEventTypespec, -1, -1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!expr || vpi_get(vpiType, expr) != vpiNamedEvent ||
          !same_handle(expr, tick))
            fail("onlycb.ev", "default is not the named event tick");

      {
            char expect[160];
            formal = get_formal(onlycb, 0);
            snprintf(expect, sizeof expect, "%s.cb1.onlycb.a", base);
            checks += 1;
            if (!formal || strcmp(str_of(formal, vpiFullName), expect) != 0)
                  fail("onlycb.a", "wrong formal full name");
      }

	/* Module-scope property metadata stays separate and intact. */
      if (formal_count(same_mod) != 1) fail("same", "module formal count");
      formal = get_formal(same_mod, 0);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 2;
      if (!formal || strcmp(str_of(formal, vpiName), "c") != 0 ||
          !expr || vpi_get(vpiType, expr) != vpiConstant ||
          int_value(expr) != 1)
            fail("same", "module property formal changed");

      if (formal_count(modonly) != 1) fail("modonly", "module formal count");
      formal = get_formal(modonly, 0);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      checks += 1;
      if (!expr || int_value(expr) != width)
            fail("modonly", "module parameterized default changed");
}

static PLI_INT32 check_calltf(PLI_BYTE8*ud)
{
      const char*b1 = "issue4098_clocking_property_decls.u8";
      const char*b2 = "issue4098_clocking_property_decls.u16";
      char path[128];
      vpiHandle p1, p2;
      (void)ud;

      check_instance(b1, 8);
      check_instance(b2, 16);

	/* Per-instance declaration identity. */
      snprintf(path, sizeof path, "%s.cb1.same", b1);
      p1 = need(path);
      snprintf(path, sizeof path, "%s.cb1.same", b2);
      p2 = need(path);
      checks += 1;
      if (same_handle(p1, p2))
            fail("instances", "property declaration shared across instances");

      if (failures == 0)
            vpi_printf("PASSED\n");
      else
            vpi_printf("FAILED: %u errors\n", failures);
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8*)"$check_clocking_property_decls";
      d.calltf = check_calltf;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
