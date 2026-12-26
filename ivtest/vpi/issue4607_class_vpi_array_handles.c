/* Some toolchains can be strict about empty translation units. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failed;

static vpiHandle need_handle(const char *name)
{
      vpiHandle handle = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      if (!handle) {
            vpi_printf("FAIL missing handle %s\n", name);
            failed = 1;
      }
      return handle;
}

static void expect_int_handle(vpiHandle handle, int expected,
                              const char *what)
{
      s_vpi_value value;
      if (!handle) {
            failed = 1;
            return;
      }
      memset(&value, 0, sizeof value);
      value.format = vpiIntVal;
      vpi_get_value(handle, &value);
      if (value.format != vpiIntVal || value.value.integer != expected) {
            vpi_printf("FAIL %s: got %d expected %d\n", what,
                       value.value.integer, expected);
            failed = 1;
      }
}

static void expect_int(const char *name, int expected)
{
      expect_int_handle(need_handle(name), expected, name);
}

static void expect_real(const char *name, double expected)
{
      vpiHandle handle = need_handle(name);
      s_vpi_value value;
      if (!handle)
            return;
      memset(&value, 0, sizeof value);
      value.format = vpiRealVal;
      vpi_get_value(handle, &value);
      if (value.format != vpiRealVal || value.value.real != expected) {
            vpi_printf("FAIL %s: got %g expected %g\n", name,
                       value.format == vpiRealVal ? value.value.real : -1.0,
                       expected);
            failed = 1;
      }
}

static void expect_string(const char *name, const char *expected)
{
      vpiHandle handle = need_handle(name);
      s_vpi_value value;
      if (!handle)
            return;
      memset(&value, 0, sizeof value);
      value.format = vpiStringVal;
      vpi_get_value(handle, &value);
      if (value.format != vpiStringVal || !value.value.str
          || strcmp(value.value.str, expected) != 0) {
            vpi_printf("FAIL %s: got '%s' expected '%s'\n", name,
                       value.format == vpiStringVal && value.value.str
                             ? value.value.str : "(null)",
                       expected);
            failed = 1;
      }
}

static void put_int(const char *name, int value)
{
      vpiHandle handle = need_handle(name);
      s_vpi_value data;
      if (!handle)
            return;
      memset(&data, 0, sizeof data);
      data.format = vpiIntVal;
      data.value.integer = value;
      vpi_put_value(handle, &data, 0, vpiNoDelay);
}

static void put_real(const char *name, double value)
{
      vpiHandle handle = need_handle(name);
      s_vpi_value data;
      if (!handle)
            return;
      memset(&data, 0, sizeof data);
      data.format = vpiRealVal;
      data.value.real = value;
      vpi_put_value(handle, &data, 0, vpiNoDelay);
}

static void put_string(const char *name, const char *value)
{
      vpiHandle handle = need_handle(name);
      s_vpi_value data;
      if (!handle)
            return;
      memset(&data, 0, sizeof data);
      data.format = vpiStringVal;
      data.value.str = (PLI_BYTE8 *)value;
      vpi_put_value(handle, &data, 0, vpiNoDelay);
}

static void check_range(vpiHandle array, int code, int expected,
                        const char *what)
{
      vpiHandle range = vpi_handle(code, array);
      expect_int_handle(range, expected, what);
}

static PLI_INT32 class_array_cases(PLI_BYTE8 *unused)
{
      vpiHandle array;
      (void)unused;

      array = need_handle("top.c.a");
      if (array) {
            s_vpi_value value;
            memset(&value, 0, sizeof value);
            value.format = vpiIntVal;
            vpi_printf("CASE top.c.a type=%d size=%d\n",
                       (int)vpi_get(vpiType, array),
                       (int)vpi_get(vpiSize, array));
            if (vpi_get(vpiType, array) != vpiArrayVar
                || vpi_get(vpiSize, array) != 2) {
                  vpi_printf("FAIL top.c.a is not a two-word array\n");
                  failed = 1;
            }
            check_range(array, vpiLeftRange, 4, "top.c.a left range");
            check_range(array, vpiRightRange, 5, "top.c.a right range");
            expect_int_handle(vpi_handle_by_index(array, 4), 10,
                              "top.c.a[4] by index");
            expect_int_handle(vpi_handle_by_index(array, 5), 11,
                              "top.c.a[5] by index");
            if (vpi_handle_by_index(array, 6) != 0
                || vpi_handle_by_index(array, 3) != 0) {
                  vpi_printf("FAIL top.c.a out-of-range index resolved\n");
                  failed = 1;
            }
      }

      expect_int("top.c.a[4]", 10);
      expect_int("top.c.a[5]", 11);
      if (strcmp(vpi_get_str(vpiFullName,
                             need_handle("top.c.a[5]")), "top.c.a[5]") != 0) {
            vpi_printf("FAIL top.c.a[5] full name\n");
            failed = 1;
      }
      put_int("top.c.a[4]", 14);
      put_int("top.c.a[5]", 15);
      expect_int("top.c.a[4]", 14);
      expect_int("top.c.a[5]", 15);
      if (vpi_handle_by_name((PLI_BYTE8 *)"top.c.a[6]", 0) != 0) {
            vpi_printf("FAIL top.c.a[6] out-of-range name resolved\n");
            failed = 1;
      }

      expect_int("top.c.q[1]", 21);
      expect_int("top.c.d[0]", 30);
      put_int("top.c.q[1]", 25);
      put_int("top.c.d[0]", 35);
      expect_int("top.c.q[1]", 25);
      expect_int("top.c.d[0]", 35);
      if (vpi_handle_by_name((PLI_BYTE8 *)"top.c.as[0]", 0) != 0) {
            vpi_printf("FAIL associative array resolved as positional\n");
            failed = 1;
      }

      expect_int("top.c.inner.x[1]", 51);
      expect_real("top.c.inner.r[1]", 2.5);
      expect_string("top.c.inner.s[1]", "bb");
      put_real("top.c.inner.r[0]", 3.75);
      put_string("top.c.inner.s[0]", "cc");
      expect_real("top.c.inner.r[0]", 3.75);
      expect_string("top.c.inner.s[0]", "cc");

      if (failed)
            vpi_printf("FAILED\n");
      else
            vpi_printf("PASSED\n");
      return 0;
}

static void register_vpi(void)
{
      s_vpi_systf_data data;
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = (PLI_BYTE8 *)"$vpi_class_array_cases";
      data.calltf = class_array_cases;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_vpi, 0 };
