/* IEEE 1800-2017/2023 39.5.2: vpi_control(vpiAssertionDisableVacuousAction,
 * assertion) and vpi_control(vpiAssertionEnableNonvacuousAction, assertion)
 * apply to one exact assertion statement and return 1. A handle that is not
 * a concurrent assertion statement is rejected. The pass action of a
 * synthesized concurrent assertion reads these per-assertion bits when it
 * dispatches, so a vacuous pass stops counting after 637 and a nonvacuous
 * pass counts after 638.
 */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static vpiHandle find_ap(void)
{
      vpiHandle iterator = vpi_iterate(vpiAssertion, NULL), assertion;
      while (iterator && (assertion = vpi_scan(iterator))) {
            const char*name = vpi_get_str(vpiName, assertion);
            if (name && strcmp(name, "ap") == 0)
                  return assertion;
      }
      return 0;
}

static PLI_INT32 ctl_disable_vacuous(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("rc637=%d\n", (int)vpi_control(
            vpiAssertionDisableVacuousAction, find_ap()));
      return 0;
}

static PLI_INT32 ctl_enable_nonvacuous(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("rc638=%d\n", (int)vpi_control(
            vpiAssertionEnableNonvacuousAction, find_ap()));
      return 0;
}

/* A scope handle is not an assertion statement: the control must fail. */
static PLI_INT32 ctl_bad_handle(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("rcscope=%d\n", (int)vpi_control(
            vpiAssertionDisableVacuousAction,
            vpi_handle_by_name("issue4424_pass_controls", NULL)));
      return 0;
}

static void register_controls(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$ctl_disable_vacuous";
      tf.calltf = ctl_disable_vacuous;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl_enable_nonvacuous";
      tf.calltf = ctl_enable_nonvacuous;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl_bad_handle";
      tf.calltf = ctl_bad_handle;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_controls, 0 };
