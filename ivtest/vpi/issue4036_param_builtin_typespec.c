/* IEEE 1800-2017/2023 37.26/37.28: value parameter vpiTypespec for
 * unnamed built-in and single-range types, bounds and effective values. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiShortRealTypespec
#define vpiShortRealTypespec 626
#endif

static int failures;

static vpiHandle get_param(const char *path)
{
      vpiHandle p = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (!p || vpi_get(vpiType, p) != vpiParameter) {
            vpi_printf("FAIL %s parameter lookup\n", path);
            failures += 1;
            return 0;
      }
      return p;
}

static void check_spec(const char *path, int code, int size, int sign,
                       int scalar, int vector, int left, int right)
{
      vpiHandle p = get_param(path);
      vpiHandle s;
      if (!p) return;
      s = vpi_handle(vpiTypespec, p);
      if (!s) {
            vpi_printf("FAIL %s null typespec\n", path);
            failures += 1;
            return;
      }
      if (vpi_get(vpiType, s) != code
          || vpi_get(vpiSize, s) != size
          || vpi_get(vpiSigned, s) != sign
          || vpi_get(vpiScalar, s) != scalar
          || vpi_get(vpiVector, s) != vector
          || vpi_get(vpiLeftRange, s) != left
          || vpi_get(vpiRightRange, s) != right
          || vpi_get_str(vpiName, s) != 0) {
            vpi_printf("FAIL %s spec type=%d size=%d signed=%d scalar=%d "
                       "vector=%d left=%d right=%d name=%s\n", path,
                       vpi_get(vpiType, s), vpi_get(vpiSize, s),
                       vpi_get(vpiSigned, s), vpi_get(vpiScalar, s),
                       vpi_get(vpiVector, s), vpi_get(vpiLeftRange, s),
                       vpi_get(vpiRightRange, s),
                       vpi_get_str(vpiName, s) ? vpi_get_str(vpiName, s)
                                               : "(non-null)");
            failures += 1;
      }
}

static void check_int_value(const char *path, int want)
{
      vpiHandle p = get_param(path);
      s_vpi_value v;
      if (!p) return;
      v.format = vpiIntVal;
      vpi_get_value(p, &v);
      if (v.value.integer != want) {
            vpi_printf("FAIL %s value=%d want=%d\n", path,
                       (int)v.value.integer, want);
            failures += 1;
      }
}

static void check_real_value(const char *path, double want)
{
      vpiHandle p = get_param(path);
      s_vpi_value v;
      if (!p) return;
      v.format = vpiRealVal;
      vpi_get_value(p, &v);
      if (fabs(v.value.real - want) > 1e-6) {
            vpi_printf("FAIL %s real=%g want=%g\n", path, v.value.real, want);
            failures += 1;
      }
}

static void check_string_value(const char *path, const char *want)
{
      vpiHandle p = get_param(path);
      s_vpi_value v;
      if (!p) return;
      v.format = vpiStringVal;
      vpi_get_value(p, &v);
      if (!v.value.str || strcmp(v.value.str, want) != 0) {
            vpi_printf("FAIL %s string=%s want=%s\n", path,
                       v.value.str ? v.value.str : "(null)", want);
            failures += 1;
      }
}

static void check_local(const char *path, int want)
{
      vpiHandle p = get_param(path);
      vpiHandle s;
      if (!p) return;
      s = vpi_handle(vpiTypespec, p);
      if (vpi_get(vpiLocalParam, p) != want || !s
          || vpi_get(vpiType, s) != (want ? vpiIntTypespec
                                         : vpiIntegerTypespec)) {
            vpi_printf("FAIL %s local=%d typespec=%d\n", path,
                       vpi_get(vpiLocalParam, p),
                       s ? vpi_get(vpiType, s) : 0);
            failures += 1;
      }
}

static PLI_INT32 probe(p_cb_data cb)
{
      (void)cb;
      check_spec("issue4036_param_builtin_typespec.A", vpiIntegerTypespec,
                 32, 1, 0, 1, 31, 0);
      check_spec("issue4036_param_builtin_typespec.I", vpiIntTypespec,
                 32, 1, 0, 1, 31, 0);
      check_spec("issue4036_param_builtin_typespec.IU", vpiIntTypespec,
                 32, 0, 0, 1, 31, 0);
      check_spec("issue4036_param_builtin_typespec.B", vpiByteTypespec,
                 8, 1, 0, 1, 7, 0);
      check_spec("issue4036_param_builtin_typespec.SH", vpiShortIntTypespec,
                 16, 1, 0, 1, 15, 0);
      check_spec("issue4036_param_builtin_typespec.LI", vpiLongIntTypespec,
                 64, 1, 0, 1, 63, 0);
      check_spec("issue4036_param_builtin_typespec.T", vpiTimeTypespec,
                 64, 0, 0, 1, 63, 0);
      check_spec("issue4036_param_builtin_typespec.SC", vpiBitTypespec,
                 1, 0, 1, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.SC2", vpiLogicTypespec,
                 1, 0, 1, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.R0", vpiBitTypespec,
                 1, 0, 0, 1, 0, 0);
      check_spec("issue4036_param_builtin_typespec.LR0", vpiLogicTypespec,
                 1, 0, 0, 1, 0, 0);
      check_spec("issue4036_param_builtin_typespec.L", vpiLogicTypespec,
                 4, 0, 0, 1, 3, 0);
      check_spec("issue4036_param_builtin_typespec.R", vpiRealTypespec,
                 1, 0, 0, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.SR", vpiShortRealTypespec,
                 1, 0, 0, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.S", vpiStringTypespec,
                 1, 0, 0, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.PSTR", vpiLogicTypespec,
                 24, 0, 0, 1, 23, 0);
      check_spec("issue4036_param_builtin_typespec.UNT", vpiLogicTypespec,
                 32, 1, 0, 1, 31, 0);
      check_spec("issue4036_param_builtin_typespec.UNR", vpiRealTypespec,
                 1, 0, 0, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.c0.U", vpiLogicTypespec,
                 4, 1, 0, 1, 3, 0);
      check_spec("issue4036_param_builtin_typespec.c0.V", vpiRealTypespec,
                 1, 0, 0, 0, 0, 0);
      check_spec("issue4036_param_builtin_typespec.c1.U", vpiLogicTypespec,
                 8, 1, 0, 1, 7, 0);
      check_spec("issue4036_param_builtin_typespec.c1.V", vpiLogicTypespec,
                 4, 1, 0, 1, 3, 0);
      check_spec("issue4036_param_builtin_typespec.c1.CB", vpiByteTypespec,
                 8, 1, 0, 1, 7, 0);
      check_int_value("issue4036_param_builtin_typespec.A", 1);
      check_int_value("issue4036_param_builtin_typespec.IU", 3);
      check_int_value("issue4036_param_builtin_typespec.L", 5);
      check_real_value("issue4036_param_builtin_typespec.R", 1.5);
      check_real_value("issue4036_param_builtin_typespec.SR", 2.5);
      check_string_value("issue4036_param_builtin_typespec.S", "x");
      check_int_value("issue4036_param_builtin_typespec.c1.CB", 2);
      check_local("issue4036_param_builtin_typespec.LP", 1);
      check_local("issue4036_param_builtin_typespec.A", 0);
      if (!failures)
            vpi_printf("PASSED\n");
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = probe;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
