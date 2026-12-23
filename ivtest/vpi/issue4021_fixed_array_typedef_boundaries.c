/* Issue #4021: fixed unpacked-array typedef names and aliases stay on the
   right dimension boundary (IEEE 1800-2017 37.23; 1800-2023 37.25
   details 1, 6, 8-10). */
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

static void check_array(const char *what, vpiHandle spec, const char *name,
                        int left, int right, int ndims,
                        const int *want_left, const int *want_right)
{
      char label[128];
      snprintf(label, sizeof label, "%s is array", what);
      expect(spec && vpi_get(vpiType, spec) == vpiArrayTypespec, label);
      snprintf(label, sizeof label, "%s static", what);
      expect(spec && vpi_get(vpiArrayType, spec) == vpiStaticArray, label);
      snprintf(label, sizeof label, "%s name", what);
      expect_name(label, spec, name);
      snprintf(label, sizeof label, "%s left range", what);
      expect(spec && vpi_get(vpiLeftRange, spec) == left, label);
      snprintf(label, sizeof label, "%s right range", what);
      expect(spec && vpi_get(vpiRightRange, spec) == right, label);
      snprintf(label, sizeof label, "%s left range handle", what);
      expect(spec && int_value(vpi_handle(vpiLeftRange, spec)) == left, label);
      snprintf(label, sizeof label, "%s right range handle", what);
      expect(spec && int_value(vpi_handle(vpiRightRange, spec)) == right,
             label);
      check_ranges(what, spec, want_left, want_right, ndims);
}

static void check_leaf(const char *what, vpiHandle leaf, int left,
                       int right, int size)
{
      char label[128];
      snprintf(label, sizeof label, "%s is logic", what);
      expect(leaf && vpi_get(vpiType, leaf) == vpiLogicTypespec, label);
      snprintf(label, sizeof label, "%s unnamed", what);
      expect_name(label, leaf, 0);
      snprintf(label, sizeof label, "%s left range", what);
      expect(leaf && vpi_get(vpiLeftRange, leaf) == left, label);
      snprintf(label, sizeof label, "%s right range", what);
      expect(leaf && vpi_get(vpiRightRange, leaf) == right, label);
      snprintf(label, sizeof label, "%s size", what);
      expect(leaf && vpi_get(vpiSize, leaf) == size, label);
      snprintf(label, sizeof label, "%s unsigned", what);
      expect(leaf && vpi_get(vpiSigned, leaf) == 0, label);
}

static void check_no_alias(const char *what, vpiHandle spec)
{
      char label[128];
      snprintf(label, sizeof label, "%s has no typedef alias", what);
      expect(spec && vpi_handle(vpiTypedefAlias, spec) == 0, label);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      static const int matrix_l[] = { 3, 2 };
      static const int matrix_r[] = { 2, 1 };
      static const int extra_l[] = { -1, 3, 2 };
      static const int extra_r[] = { 0, 2, 1 };
      static const int row_l[] = { 2 };
      static const int row_r[] = { 1 };
      (void)user_data;

      /* matrix_t [3:2][2:1] -> row_t [2:1] -> unnamed logic [7:0]. */
      vpiHandle m = typespec_of(
            "issue4021_fixed_array_typedef_boundaries.m");
      check_array("m", m, "matrix_t", 3, 2, 2, matrix_l, matrix_r);
      check_no_alias("m", m);
      vpiHandle m_row = vpi_handle(vpiElemTypespec, m);
      check_array("m row_t", m_row, "row_t", 2, 1, 1, row_l, row_r);
      check_no_alias("m row_t", m_row);
      vpiHandle m_leaf = vpi_handle(vpiElemTypespec, m_row);
      check_leaf("m leaf", m_leaf, 7, 0, 8);
      expect(m_row == vpi_handle(vpiElemTypespec, m),
             "m row_t element handle is stable");

      /* Variable declarator dimensions are an anonymous outer layer whose
         element carries matrix_t and then row_t. */
      vpiHandle extra = typespec_of(
            "issue4021_fixed_array_typedef_boundaries.extra");
      check_array("extra", extra, 0, -1, 0, 3, extra_l, extra_r);
      check_no_alias("extra", extra);
      vpiHandle extra_matrix = vpi_handle(vpiElemTypespec, extra);
      check_array("extra matrix_t", extra_matrix, "matrix_t", 3, 2, 2,
                  matrix_l, matrix_r);
      check_no_alias("extra matrix_t", extra_matrix);
      vpiHandle extra_row = vpi_handle(vpiElemTypespec, extra_matrix);
      check_array("extra row_t", extra_row, "row_t", 2, 1, 1, row_l, row_r);
      check_no_alias("extra row_t", extra_row);
      check_leaf("extra leaf", vpi_handle(vpiElemTypespec, extra_row),
                 7, 0, 8);

      /* A pure alias is its own handle with vpiTypedefAlias to matrix_t. */
      vpiHandle ma = typespec_of(
            "issue4021_fixed_array_typedef_boundaries.ma");
      expect(ma && vpi_get(vpiType, ma) == vpiArrayTypespec,
             "ma alias type is array");
      expect_name("ma alias name", ma, "matrix_alias_t");
      vpiHandle ma_target = vpi_handle(vpiTypedefAlias, ma);
      expect(ma_target != 0, "ma has vpiTypedefAlias");
      expect(ma_target != ma, "ma alias target differs from alias handle");
      check_array("ma target", ma_target, "matrix_t", 3, 2, 2,
                  matrix_l, matrix_r);
      check_no_alias("ma target", ma_target);
      check_array("ma alias", ma, "matrix_alias_t", 3, 2, 2,
                  matrix_l, matrix_r);
      vpiHandle ma_row = vpi_handle(vpiElemTypespec, ma);
      check_array("ma row_t", ma_row, "row_t", 2, 1, 1, row_l, row_r);
      check_no_alias("ma row_t", ma_row);
      check_leaf("ma leaf", vpi_handle(vpiElemTypespec, ma_row), 7, 0, 8);

      /* Distinct same-shaped typedefs keep their own names. */
      vpiHandle om = typespec_of(
            "issue4021_fixed_array_typedef_boundaries.om");
      check_array("om", om, "other_matrix_t", 3, 2, 2, matrix_l, matrix_r);
      check_no_alias("om", om);
      vpiHandle om_row = vpi_handle(vpiElemTypespec, om);
      check_array("om other_row_t", om_row, "other_row_t", 2, 1, 1,
                  row_l, row_r);
      check_no_alias("om other_row_t", om_row);
      check_leaf("om leaf", vpi_handle(vpiElemTypespec, om_row), 3, 0, 4);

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
      tf.tfname = "$probe4021";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
