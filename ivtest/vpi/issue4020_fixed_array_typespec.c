/* Issue #4020: fixed unpacked-array declarations expose an unpacked array
   typespec with declared bounds, remaining ranges, and the exact element
   chain (IEEE 1800-2017 37.17/37.23; 1800-2023 37.17/37.25). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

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
      if (!condition)
            fail(what, "check failed");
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

static void check_array_head(const char *path, vpiHandle spec,
                             int left, int right, int ndims)
{
      char label[128];
      snprintf(label, sizeof label, "%s array head", path);
      if (!spec) return;
      expect(vpi_get(vpiType, spec) == vpiArrayTypespec, label);
      expect(vpi_get(vpiArrayType, spec) == vpiStaticArray, label);
      expect(vpi_get_str(vpiName, spec) == 0, label);
      expect(vpi_get(vpiLeftRange, spec) == left, label);
      expect(vpi_get(vpiRightRange, spec) == right, label);
      expect(int_value(vpi_handle(vpiLeftRange, spec)) == left, label);
      expect(int_value(vpi_handle(vpiRightRange, spec)) == right, label);
      vpiHandle it = vpi_iterate(vpiRange, spec);
      int count = 0;
      vpiHandle range;
      while (it && (range = vpi_scan(it))) {
            if (count == 0) {
                  expect(int_value(vpi_handle(vpiLeftRange, range)) == left,
                         label);
                  expect(int_value(vpi_handle(vpiRightRange, range)) == right,
                         label);
            }
            count += 1;
      }
      expect(count == ndims, label);
}

static void check_array_node(const char *path, vpiHandle spec,
                             int left, int right, int ndims,
                             const int *want_left, const int *want_right)
{
      char label[128];
      snprintf(label, sizeof label, "%s node", path);
      if (!spec) return;
      expect(vpi_get(vpiType, spec) == vpiArrayTypespec, label);
      expect(vpi_get(vpiArrayType, spec) == vpiStaticArray, label);
      expect(vpi_get_str(vpiName, spec) == 0, label);
      expect(vpi_get(vpiLeftRange, spec) == left, label);
      expect(vpi_get(vpiRightRange, spec) == right, label);
      expect(int_value(vpi_handle(vpiLeftRange, spec)) == left, label);
      expect(int_value(vpi_handle(vpiRightRange, spec)) == right, label);
      vpiHandle it = vpi_iterate(vpiRange, spec);
      vpiHandle range;
      int count = 0;
      while (it && (range = vpi_scan(it))) {
            if (count < ndims) {
                  expect(int_value(vpi_handle(vpiLeftRange, range)) ==
                         want_left[count], label);
                  expect(int_value(vpi_handle(vpiRightRange, range)) ==
                         want_right[count], label);
            }
            count += 1;
      }
      expect(count == ndims, label);
}

static void check_leaf(const char *path, vpiHandle leaf, int type,
                       int left, int right, int size, int signed_flag,
                       int scalar, int vector)
{
      char label[128];
      snprintf(label, sizeof label, "%s leaf", path);
      if (!leaf) return;
      expect(vpi_get(vpiType, leaf) == type, label);
      expect(vpi_get_str(vpiName, leaf) == 0, label);
      expect(vpi_get(vpiLeftRange, leaf) == left, label);
      expect(vpi_get(vpiRightRange, leaf) == right, label);
      expect(int_value(vpi_handle(vpiLeftRange, leaf)) == left, label);
      expect(int_value(vpi_handle(vpiRightRange, leaf)) == right, label);
      expect(vpi_get(vpiSize, leaf) == size, label);
      expect(vpi_get(vpiSigned, leaf) == signed_flag, label);
      expect(vpi_get(vpiScalar, leaf) == scalar, label);
      expect(vpi_get(vpiVector, leaf) == vector, label);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      static const int arr_l[] = { 0 }, arr_r[] = { 3 };
      static const int narr_l[] = { 0 }, narr_r[] = { 1 };
      static const int mat_l[] = { 2, -2, 5 };
      static const int mat_r[] = { -1, 1, 5 };
      static const int vec_l[] = { 3 }, vec_r[] = { 2 };
      static const int bare_l[] = { 1 }, bare_r[] = { 0 };
      static const int one_l[] = { 0 }, one_r[] = { 0 };
      static const int iv_l[] = { 0 }, iv_r[] = { 1 };
      (void)user_data;

      /* Single fixed unpacked dimension with an anonymous logic vector. */
      vpiHandle arr = typespec_of("issue4020_fixed_array_typespec.arr");
      check_array_head("arr", arr, 0, 3, 1);
      check_array_node("arr", arr, 0, 3, 1, arr_l, arr_r);
      if (arr) {
            vpiHandle elem = vpi_handle(vpiElemTypespec, arr);
            check_leaf("arr", elem, vpiLogicTypespec, 7, 0, 8, 0, 0, 1);
            expect(elem == vpi_handle(vpiElemTypespec, arr),
                   "arr element handle is stable");
      }

      vpiHandle narr = typespec_of("issue4020_fixed_array_typespec.narr");
      check_array_head("narr", narr, 0, 1, 1);
      if (narr) {
            check_array_node("narr", narr, 0, 1, 1, narr_l, narr_r);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, narr);
            check_leaf("narr", leaf, vpiLogicTypespec, 7, 0, 8, 0, 0, 1);
      }

      /* Ascending, negative, nonzero, and singleton unpacked dimensions plus
         a signed packed leaf. */
      vpiHandle mat = typespec_of("issue4020_fixed_array_typespec.mat");
      check_array_head("mat", mat, 2, -1, 3);
      if (mat) {
            check_array_node("mat", mat, 2, -1, 3, mat_l, mat_r);
            vpiHandle d1 = vpi_handle(vpiElemTypespec, mat);
            check_array_node("mat d1", d1, -2, 1, 2, mat_l + 1, mat_r + 1);
            vpiHandle d2 = vpi_handle(vpiElemTypespec, d1);
            check_array_node("mat d2", d2, 5, 5, 1, mat_l + 2, mat_r + 2);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, d2);
            check_leaf("mat", leaf, vpiLogicTypespec, 3, 0, 4, 0, 0, 1);
            expect(d2 == vpi_handle(vpiElemTypespec, d1),
                   "mat d2 handle is stable");
      }

      vpiHandle vec = typespec_of("issue4020_fixed_array_typespec.vec");
      check_array_head("vec", vec, 3, 2, 1);
      if (vec) {
            check_array_node("vec", vec, 3, 2, 1, vec_l, vec_r);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, vec);
            check_leaf("vec", leaf, vpiLogicTypespec, 5, 2, 4, 1, 0, 1);
      }

      /* A bare scalar leaf and an explicit [0:0] leaf stay distinct. */
      vpiHandle bare = typespec_of("issue4020_fixed_array_typespec.bare");
      check_array_head("bare", bare, 1, 0, 1);
      if (bare) {
            check_array_node("bare", bare, 1, 0, 1, bare_l, bare_r);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, bare);
            check_leaf("bare", leaf, vpiBitTypespec, 0, 0, 1, 0, 1, 0);
      }
      vpiHandle one = typespec_of("issue4020_fixed_array_typespec.one");
      check_array_head("one", one, 0, 0, 1);
      if (one) {
            check_array_node("one", one, 0, 0, 1, one_l, one_r);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, one);
            check_leaf("one", leaf, vpiBitTypespec, 0, 0, 1, 0, 0, 1);
      }

      vpiHandle iv = typespec_of("issue4020_fixed_array_typespec.iv");
      check_array_head("iv", iv, 0, 1, 1);
      if (iv) {
            check_array_node("iv", iv, 0, 1, 1, iv_l, iv_r);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, iv);
            check_leaf("iv", leaf, vpiIntegerTypespec, 31, 0, 32, 1, 0, 1);
      }

      if (!failures) {
            vpi_printf("PASSED (%u checks)\n", checks);
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4020";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
