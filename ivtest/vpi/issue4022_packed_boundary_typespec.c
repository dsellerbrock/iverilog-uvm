/* Issue #4022: packed-array layers and packed struct boundaries reached
   through a fixed unpacked-array typedef (IEEE 1800-2017 37.23; 1800-2023
   37.25 detail 8). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiPackedArrayTypespec
#define vpiPackedArrayTypespec 692
#endif
#ifndef vpiElemTypespec
#define vpiElemTypespec 704
#endif

static unsigned failures;
static unsigned checks;

static void fail(const char *what, const char *detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
      failures += 1;
}

static void expect(int condition, const char *what)
{
      checks += 1;
      if (!condition) fail(what, "check failed");
}

static int int_value(vpiHandle h)
{
      s_vpi_value value;
      value.format = vpiIntVal;
      if (!h) return -1;
      vpi_get_value(h, &value);
      return value.value.integer;
}

static vpiHandle typespec_of(const char *path)
{
      vpiHandle obj = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      checks += 1;
      if (!obj) {
            fail(path, "object not found");
            return 0;
      }
      vpiHandle spec = vpi_handle(vpiTypespec, obj);
      checks += 1;
      if (!spec) fail(path, "typespec is null");
      return spec;
}

static void expect_name(const char *what, vpiHandle spec, const char *want)
{
      const char *got = spec ? vpi_get_str(vpiName, spec) : 0;
      if (!want) {
            expect(got == 0, what);
            return;
      }
      checks += 1;
      if (!got || strcmp(got, want) != 0) {
            char detail[128];
            snprintf(detail, sizeof detail, "got %s, want %s",
                     got ? got : "NULL", want);
            fail(what, detail);
      }
}

static void check_ranges(const char *what, vpiHandle spec,
                         const int *want_left, const int *want_right,
                         int want_count)
{
      vpiHandle it = spec ? vpi_iterate(vpiRange, spec) : 0;
      vpiHandle range;
      int count = 0;
      while (it && (range = vpi_scan(it))) {
            if (count < want_count) {
                  char label[128];
                  snprintf(label, sizeof label, "%s range %d left", what, count);
                  expect(int_value(vpi_handle(vpiLeftRange, range)) ==
                         want_left[count], label);
                  snprintf(label, sizeof label, "%s range %d right", what, count);
                  expect(int_value(vpi_handle(vpiRightRange, range)) ==
                         want_right[count], label);
            }
            count += 1;
      }
      {
            char label[128];
            snprintf(label, sizeof label, "%s range count", what);
            expect(count == want_count, label);
      }
}

static void check_array(const char *what, vpiHandle spec, int type,
                        const char *name, int left, int right, int size,
                        const int *want_left, const int *want_right, int ndims)
{
      char label[128];
      snprintf(label, sizeof label, "%s kind", what);
      expect(spec && vpi_get(vpiType, spec) == type, label);
      if (type == vpiArrayTypespec) {
            snprintf(label, sizeof label, "%s static", what);
            expect(spec && vpi_get(vpiArrayType, spec) == vpiStaticArray,
                   label);
      }
      snprintf(label, sizeof label, "%s own left range", what);
      expect(spec && vpi_get(vpiLeftRange, spec) == left, label);
      snprintf(label, sizeof label, "%s own right range", what);
      expect(spec && vpi_get(vpiRightRange, spec) == right, label);
      snprintf(label, sizeof label, "%s size", what);
      expect(spec && vpi_get(vpiSize, spec) == size, label);
      snprintf(label, sizeof label, "%s name", what);
      expect_name(label, spec, name);
      snprintf(label, sizeof label, "%s has no alias", what);
      expect(spec && vpi_handle(vpiTypedefAlias, spec) == 0, label);
      check_ranges(what, spec, want_left, want_right, ndims);
}

static void check_members(vpiHandle spec)
{
      vpiHandle it = spec ? vpi_iterate(vpiTypespecMember, spec) : 0;
      vpiHandle member;
      int count = 0;
      expect(spec && vpi_handle(vpiElemTypespec, spec) == 0,
             "struct has no element relation");
      while (it && (member = vpi_scan(it))) {
            vpiHandle mt = vpi_handle(vpiTypespec, member);
            if (count == 0) {
                  expect_name("member 0 name", member, "i1");
                  expect(mt && vpi_get(vpiType, mt) == vpiBitTypespec,
                         "member 0 kind");
                  expect(mt && vpi_get(vpiSize, mt) == 32,
                         "member 0 size");
                  expect(mt && vpi_get(vpiSigned, mt) == 1,
                         "member 0 signed");
            } else if (count == 1) {
                  expect_name("member 1 name", member, "bvec");
                  expect(mt && vpi_get(vpiType, mt) == vpiBitTypespec,
                         "member 1 kind");
                  expect(mt && vpi_get(vpiSize, mt) == 1,
                         "member 1 size");
            }
            count += 1;
      }
      expect(count == 2, "member count");
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      static const int root_l[] = { 3, 6 };
      static const int root_r[] = { 0, 4 };
      static const int unpar_l[] = { 6 };
      static const int unpar_r[] = { 4 };
      static const int par2_l[] = { 2, 1 };
      static const int par2_r[] = { 1, 3 };
      static const int par_l[] = { 1 };
      static const int par_r[] = { 3 };
      (void)user_data;

      /* NULL [3:0][6:4] -> unparrtype [6:4] -> parrtype2 [2:1][1:3]
         -> parrtype [1:3] -> packed struct { int i1; bit bvec; }. */
      vpiHandle root = typespec_of(
            "issue4022_packed_boundary_typespec.arr");
      check_array("arr", root, vpiArrayTypespec, 0, 3, 0, 4,
                  root_l, root_r, 2);

      vpiHandle unpar = vpi_handle(vpiElemTypespec, root);
      check_array("unparrtype", unpar, vpiArrayTypespec, "unparrtype",
                  6, 4, 3, unpar_l, unpar_r, 1);

      vpiHandle par2 = vpi_handle(vpiElemTypespec, unpar);
      check_array("parrtype2", par2, vpiPackedArrayTypespec, "parrtype2",
                  2, 1, 198, par2_l, par2_r, 2);

      vpiHandle par = vpi_handle(vpiElemTypespec, par2);
      check_array("parrtype", par, vpiPackedArrayTypespec, "parrtype",
                  1, 3, 99, par_l, par_r, 1);

      vpiHandle agg = vpi_handle(vpiElemTypespec, par);
      expect(agg && vpi_get(vpiType, agg) == vpiStructTypespec,
             "leaf is packed struct");
      expect(agg && vpi_get(vpiPacked, agg) == 1, "leaf is packed");
      expect(agg && vpi_get(vpiSize, agg) == 33, "leaf size");
      expect_name("leaf name", agg, 0);
      check_members(agg);

      expect(unpar == vpi_handle(vpiElemTypespec, root),
             "unparrtype handle is stable");
      expect(par == vpi_handle(vpiElemTypespec, par2),
             "parrtype handle is stable");

      if (!failures) {
            vpi_printf("PASSED (%u checks)\n", checks);
            vpi_printf("PASSED\n");
      } else {
            vpi_printf("FAILED: %u errors, %u checks\n", failures, checks);
      }
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4022";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
