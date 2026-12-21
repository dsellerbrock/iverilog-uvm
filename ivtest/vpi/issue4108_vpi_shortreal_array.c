/* Issue #4108: fixed unpacked shortreal arrays keep binary32 precision
   through VPI writes, while fixed real arrays keep double precision. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failed;

static vpiHandle handle_of(const char *name)
{
      vpiHandle handle = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      if (!handle) {
            vpi_printf("FAIL missing %s\n", name);
            failed = 1;
      }
      return handle;
}

static void put_real(const char *name, double value)
{
      vpiHandle handle = handle_of(name);
      s_vpi_value v;
      if (!handle)
            return;
      memset(&v, 0, sizeof v);
      v.format = vpiRealVal;
      v.value.real = value;
      vpi_put_value(handle, &v, 0, vpiNoDelay);
}

static void expect_real(const char *name, double expected)
{
      vpiHandle handle = handle_of(name);
      s_vpi_value v;
      if (!handle)
            return;
      memset(&v, 0, sizeof v);
      v.format = vpiRealVal;
      vpi_get_value(handle, &v);
      if (v.format != vpiRealVal || v.value.real != expected) {
            vpi_printf("FAIL %s: got %.12f expected %.12f\n",
                       name, v.format == vpiRealVal ? v.value.real : -1.0,
                       expected);
            failed = 1;
      }
}

static PLI_INT32 write_cases(PLI_BYTE8 *unused)
{
      (void)unused;
      put_real("top.sa[3]", 0.1);
      put_real("top.sa[2]", 16777217.0);
      put_real("top.ra[3]", 0.1);
      expect_real("top.sa[3]", (double)(float)0.1);
      expect_real("top.sa[2]", (double)(float)16777217.0);
      expect_real("top.ra[3]", 0.1);
      if (failed)
            return 0;
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data data;
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = (PLI_BYTE8 *)"$vpi_write_cases";
      data.calltf = write_cases;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
