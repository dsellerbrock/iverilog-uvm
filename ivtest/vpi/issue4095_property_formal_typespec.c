/* Issue #4095: expose declared typespecs of property formals
   (IEEE 1800-2017 37.49 detail 3 / 37.23; 1800-2023 37.51 detail 3 /
   37.25). */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiPropertyTypespec
#define vpiPropertyTypespec 697
#endif

static int fail(const char *path, const char *what)
{
      vpi_printf("FAIL %s: %s\n", path, what);
      return 1;
}

static int check_formal(vpiHandle prop, unsigned idx, const char *path,
                        const char *want_name, int want_type,
                        const char *want_typedef, int want_left,
                        int want_right, int want_size, int want_signed)
{
      vpiHandle iter = vpi_iterate(vpiPropFormalDecl, prop);
      vpiHandle formal = 0;
      vpiHandle spec;
      unsigned i;
      int errors = 0;

      for (i = 0; i <= idx && iter; i += 1)
            formal = vpi_scan(iter);
      if (iter) vpi_free_object(iter);
      if (!formal)
            return fail(path, "missing formal");
      if (!vpi_get_str(vpiName, formal) ||
          strcmp(vpi_get_str(vpiName, formal), want_name) != 0)
            return fail(path, "formal name mismatch");

      spec = vpi_handle(vpiTypespec, formal);
      if (want_type == 0) {
            if (spec)
                  return fail(path, "untyped formal has a non-null typespec");
            return 0;
      }
      if (!spec)
            return fail(path, "missing typespec");
      if (vpi_get(vpiType, spec) != want_type) {
            vpi_printf("FAIL %s: typespec type=%d want=%d\n", path,
                       vpi_get(vpiType, spec), want_type);
            errors += 1;
      }
      if (!want_typedef) {
            if (vpi_get_str(vpiName, spec))
                  return fail(path, "unexpected typespec name");
      } else if (!vpi_get_str(vpiName, spec) ||
                 strcmp(vpi_get_str(vpiName, spec), want_typedef) != 0) {
            vpi_printf("FAIL %s: typespec name=%s want=%s\n", path,
                       vpi_get_str(vpiName, spec) ? vpi_get_str(vpiName, spec)
                                                  : "NULL",
                       want_typedef);
            errors += 1;
      }
      if (want_size >= 0 && vpi_get(vpiSize, spec) != want_size) {
            vpi_printf("FAIL %s: size=%d want=%d\n", path,
                       vpi_get(vpiSize, spec), want_size);
            errors += 1;
      }
      if (want_left >= 0 && vpi_get(vpiLeftRange, spec) != want_left) {
            vpi_printf("FAIL %s: left=%d want=%d\n", path,
                       vpi_get(vpiLeftRange, spec), want_left);
            errors += 1;
      }
      if (want_right >= 0 && vpi_get(vpiRightRange, spec) != want_right) {
            vpi_printf("FAIL %s: right=%d want=%d\n", path,
                       vpi_get(vpiRightRange, spec), want_right);
            errors += 1;
      }
      if (want_signed >= 0 && vpi_get(vpiSigned, spec) != want_signed) {
            vpi_printf("FAIL %s: signed=%d want=%d\n", path,
                       vpi_get(vpiSigned, spec), want_signed);
            errors += 1;
      }
      return errors;
}

static int check_ranges(const char *path, vpiHandle spec,
                        const int *want_left, const int *want_right,
                        int want_count)
{
      vpiHandle it = spec ? vpi_iterate(vpiRange, spec) : 0;
      vpiHandle range;
      int count = 0;
      int errors = 0;
      while (it && (range = vpi_scan(it))) {
            if (count < want_count) {
                  s_vpi_value lv, rv;
                  lv.format = vpiIntVal;
                  rv.format = vpiIntVal;
                  vpi_get_value(vpi_handle(vpiLeftRange, range), &lv);
                  vpi_get_value(vpi_handle(vpiRightRange, range), &rv);
                  if (lv.value.integer != want_left[count] ||
                      rv.value.integer != want_right[count]) {
                        vpi_printf("FAIL %s: range %d=%d:%d want=%d:%d\n",
                                   path, count, lv.value.integer,
                                   rv.value.integer, want_left[count],
                                   want_right[count]);
                        errors += 1;
                  }
            }
            count += 1;
      }
      if (count != want_count) {
            vpi_printf("FAIL %s: range count=%d want=%d\n",
                       path, count, want_count);
            errors += 1;
      }
      return errors;
}

static int check_instance(const char *path, int width)
{
      int md_left_w[] = { 1, width - 1 };
      static const int md_right[] = { 0, 0 };
      vpiHandle prop = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      int fail_count = 0;
      if (!prop || vpi_get(vpiType, prop) != vpiPropertyDecl) {
            vpi_printf("FAIL missing property declaration %s\n", path);
            return 1;
      }

      /* z and a share the declared signed logic range. */
      fail_count += check_formal(prop, 0, path, "z", vpiLogicTypespec,
                                 0, width - 1, 0, width, 1);
      fail_count += check_formal(prop, 1, path, "a", vpiLogicTypespec,
                                 0, width - 1, 0, width, 1);
      /* t keeps the typedef boundary and signed range. */
      fail_count += check_formal(prop, 2, path, "t", vpiLogicTypespec,
                                 "data_t", width - 1, 0, width, 1);
      /* u is explicitly untyped. */
      fail_count += check_formal(prop, 3, path, "u", 0,
                                 0, -1, -1, -1, -1);
      /* l is a typed local input. */
      fail_count += check_formal(prop, 4, path, "l", vpiLogicTypespec,
                                 0, 3, 0, 4, 0);
      /* md keeps both declared packed dimensions. */
      fail_count += check_formal(prop, 5, path, "md",
                                 vpiPackedArrayTypespec,
                                 0, 1, 0, 2 * width, 1);
      {
            vpiHandle iter = vpi_iterate(vpiPropFormalDecl, prop);
            vpiHandle formal = 0;
            for (unsigned n = 0; n <= 5 && iter; n += 1)
                  formal = vpi_scan(iter);
            if (iter) vpi_free_object(iter);
            fail_count += check_ranges(path, formal
                  ? vpi_handle(vpiTypespec, formal) : 0,
                  md_left_w, md_right, 2);
      }
      /* i is the exact Annex M int atom. */
      fail_count += check_formal(prop, 6, path, "i", vpiIntTypespec,
                                 0, 31, 0, 32, 1);
      fail_count += check_formal(prop, 7, path, "str",
                                 vpiStringTypespec, 0, -1, -1, 1, 0);
      fail_count += check_formal(prop, 8, path, "ch",
                                 vpiChandleTypespec, 0, -1, -1, 1, 0);
      fail_count += check_formal(prop, 9, path, "e", vpiEnumTypespec,
                                 "e_t", -1, -1, 2, 0);
      /* Annex M.2 sequence, property and event formal typespecs. */
      fail_count += check_formal(prop, 10, path, "pr",
                                 vpiPropertyTypespec, 0, -1, -1, -1, -1);
      fail_count += check_formal(prop, 11, path, "sq",
                                 vpiSequenceTypespec, 0, -1, -1, -1, -1);
      fail_count += check_formal(prop, 12, path, "ev",
                                 vpiEventTypespec, 0, -1, -1, -1, -1);
      return fail_count;
}

static PLI_INT32 check_all(p_cb_data cb)
{
      int failures = 0;
      (void)cb;
      failures += check_instance("issue4095_property_formal_typespec.u8.p", 8);
      failures += check_instance("issue4095_property_formal_typespec.u16.p", 16);
      if (failures == 0)
            vpi_printf("PASSED\n");
      else
            vpi_printf("FAILED: %d errors\n", failures);
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = check_all;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
