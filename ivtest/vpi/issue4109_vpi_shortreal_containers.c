/* Issue #4109: VPI writes to shortreal containers keep binary32 precision
   while the matching real containers keep double precision. */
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

static void put_indexed(const char *name, unsigned idx, double value)
{
      vpiHandle array = handle_of(name);
      vpiHandle handle;
      s_vpi_value v;
      if (!array)
            return;
      handle = vpi_handle_by_index(array, idx);
      if (!handle) {
            vpi_printf("FAIL missing %s[%u]\n", name, idx);
            failed = 1;
            return;
      }
      memset(&v, 0, sizeof v);
      v.format = vpiRealVal;
      v.value.real = value;
      vpi_put_value(handle, &v, 0, vpiNoDelay);
}

static PLI_INT32 write_cases(PLI_BYTE8 *unused)
{
      (void)unused;
      put_indexed("top.q", 0, 0.1);
      put_indexed("top.d", 0, 16777217.0);
      put_indexed("top.da", 0, 0.1);
      put_indexed("top.aa", 0, 16777217.0);
      put_indexed("top.r", 0, 0.1);
      put_indexed("top.ra", 0, 16777217.0);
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
