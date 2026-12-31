#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiCoverageMerge
#define vpiCoverageMerge 754
#endif
#ifndef vpiCoverageSave
#define vpiCoverageSave 755
#endif
#ifndef vpiToggleCoverage
#define vpiToggleCoverage 763
#endif

static const char *string_argument(void)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, call);
      vpiHandle arg;
      static s_vpi_value value;

      if (!argv)
            return 0;
      arg = vpi_scan(argv);
      vpi_free_object(argv);
      if (!arg)
            return 0;
      value.format = vpiStringVal;
      vpi_get_value(arg, &value);
      return value.value.str;
}

static PLI_INT32 snapshot_save(PLI_BYTE8 *user_data)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      const char *path = string_argument();
      s_vpi_value value;
      (void)user_data;
      value.format = vpiIntVal;
      value.value.integer = vpi_control(vpiCoverageSave, vpiToggleCoverage,
                                        path);
      vpi_put_value(call, &value, 0, vpiNoDelay);
      return 0;
}

static PLI_INT32 snapshot_merge(PLI_BYTE8 *user_data)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      const char *path = string_argument();
      s_vpi_value value;
      (void)user_data;
      value.format = vpiIntVal;
      value.value.integer = vpi_control(vpiCoverageMerge, vpiToggleCoverage,
                                        path);
      vpi_put_value(call, &value, 0, vpiNoDelay);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data data = {0};
      data.type = vpiSysFunc;
      data.sysfunctype = vpiIntFunc;
      data.tfname = (PLI_BYTE8 *)"$issue3948_vpi_save";
      data.calltf = snapshot_save;
      vpi_register_systf(&data);

      data = (s_vpi_systf_data){0};
      data.type = vpiSysFunc;
      data.sysfunctype = vpiIntFunc;
      data.tfname = (PLI_BYTE8 *)"$issue3948_vpi_merge";
      data.calltf = snapshot_merge;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
