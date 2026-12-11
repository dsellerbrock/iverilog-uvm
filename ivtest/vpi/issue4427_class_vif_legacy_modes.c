/* IEEE 1800-2017/2023 36.12.1-36.12.2, Table 36-10 rows 8-9: the
 * 1800-2005 and 1800-2009 compatibility modes report the declared
 * virtual-interface members of a class definition and of a concrete class
 * typespec as reference objects. The native modes keep the definition
 * without a dedicated iterator and report the typespec declarations. */
#include <string.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

/* Annex M alias and reference-object code, guarded for older headers. */
#ifndef vpiInterfaceDecl
#define vpiInterfaceDecl vpiVirtualInterfaceVar
#endif
#ifndef vpiRefObj
#define vpiRefObj 608
#endif

/* Annex L entry points of the legacy 1800 compatibility modes. */
extern vpiHandle vpi_iterate_1800v2005(PLI_INT32 type, vpiHandle ref);
extern vpiHandle vpi_iterate_1800v2009(PLI_INT32 type, vpiHandle ref);

static int errors;

static void fail(const char *what)
{
      vpi_printf("FAIL %s\n", what);
      errors += 1;
}

static vpiHandle iter_native(PLI_INT32 type, vpiHandle ref)
{ return vpi_iterate(type, ref); }
static vpiHandle iter_2005(PLI_INT32 type, vpiHandle ref)
{ return vpi_iterate_1800v2005(type, ref); }
static vpiHandle iter_2009(PLI_INT32 type, vpiHandle ref)
{ return vpi_iterate_1800v2009(type, ref); }

static vpiHandle find_definition(const char *name)
{
      /* Classes of a compilation unit are declared in its root scope. */
      vpiHandle iter = vpi_iterate(vpiClassDefn, 0);
      vpiHandle item;
      while (iter && (item = vpi_scan(iter))) {
	    const char *nm = vpi_get_str(vpiName, item);
	    if (nm && strcmp(nm, name) == 0) return item;
      }
      /* Fall back to the definition linked from the concrete typespec. */
      {
	    vpiHandle var = vpi_handle_by_name("top.c", 0);
	    vpiHandle spec = var ? vpi_handle(vpiClassTypespec, var) : 0;
	    return spec ? vpi_handle(vpiClassDefn, spec) : 0;
      }
}

static vpiHandle find_typespec(const char *path)
{
      vpiHandle var = vpi_handle_by_name(path, 0);
      return var ? vpi_handle(vpiClassTypespec, var) : 0;
}

/* Scan one reference-observer iteration. The declaration order follows the
 * class property order: vif, svif, arr[2], arr[3]. */
static void scan_legacy(vpiHandle (*iterate)(PLI_INT32, vpiHandle),
			vpiHandle ref, const char *label,
			vpiHandle *first, int compare)
{
      static const char *names[] = { "vif", "svif", "arr", "arr" };
      static const int indices[] = { vpiUndefined, vpiUndefined, 2, 3 };
      vpiHandle iter, item;
      unsigned count = 0;

      if (!ref) {
	    fail(label);
	    return;
      }
      iter = iterate(vpiInterfaceDecl, ref);
      while (iter && (item = vpi_scan(iter))) {
	    if (count >= 4) {
		  fail("extra reference object");
		  break;
	    }
	    if (vpi_get(vpiType, item) != vpiRefObj)
		  fail("reference object type code");
	    if (strcmp(vpi_get_str(vpiType, item), "vpiRefObj") != 0)
		  fail("reference object type name");
	    if (strcmp(vpi_get_str(vpiName, item), names[count]) != 0)
		  fail("reference object name");
	    if (vpi_get(vpiIndex, item) != indices[count])
		  fail("reference object index");
	    if (compare && first[count] != item)
		  fail("unstable reference object");
	    if (!compare && first)
		  first[count] = item;
	    count += 1;
      }
      if (count != 4)
	    fail("reference object count");
}

static void check(void)
{
      vpiHandle defn = find_definition("C");
      vpiHandle spec = find_typespec("top.c");
      vpiHandle first[4];
      vpiHandle iter, item;

      if (!defn) fail("no class definition");
      if (!spec) fail("no class typespec");

      /* Both legacy modes report the lexical declarations, twice with the
	 same handles. */
      scan_legacy(iter_2005, defn, "1800v2005 definition", first, 0);
      scan_legacy(iter_2005, defn, "1800v2005 definition", first, 1);
      scan_legacy(iter_2009, defn, "1800v2009 definition", 0, 0);

      /* A concrete typespec reports the same reference objects. */
      scan_legacy(iter_2005, spec, "1800v2005 typespec", 0, 0);
      scan_legacy(iter_2009, spec, "1800v2009 typespec", 0, 0);

      /* Native modes: the lexical definition keeps no dedicated iterator,
	 and the typespec reports the native declaration type. */
      if (defn && vpi_iterate(vpiVirtualInterfaceVar, defn))
	    fail("native definition iterator");
      iter = spec ? iter_native(vpiVirtualInterfaceVar, spec) : 0;
      item = iter ? vpi_scan(iter) : 0;
      if (!item)
	    fail("native typespec iterator");
      else if (vpi_get(vpiType, item) != vpiVirtualInterfaceVar)
	    fail("native declaration type");

      if (!errors)
	    vpi_printf("PASSED\n");
}

static PLI_INT32 probe(p_cb_data cb)
{
      (void)cb;
      check();
      return 0;
}

static void startup(void)
{
      s_cb_data cb = { 0 };
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = probe;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { startup, 0 };
