/* IEEE 1800-2017/2023 39.5.2: vpi_control() pass and fail action controls.
 * Operations 633-636 apply to one concurrent assertion statement and
 * return 1. A scope handle is not an assertion statement and returns 0.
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

static int cb_fail, cb_succ;

static PLI_INT32 cb(PLI_INT32 reason, p_vpi_time t, vpiHandle assertion,
                    p_vpi_attempt_info info, PLI_BYTE8* user_data)
{
      (void)t;
      (void)assertion;
      (void)info;
      (void)user_data;
      if (reason == cbAssertionFailure) cb_fail++;
      if (reason == cbAssertionSuccess) cb_succ++;
      return 0;
}

static PLI_INT32 ctl_init(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpiHandle ap = find_ap();
      if (ap) {
            vpi_register_assertion_cb(ap, cbAssertionFailure, cb, 0);
            vpi_register_assertion_cb(ap, cbAssertionSuccess, cb, 0);
      }
      return 0;
}

static PLI_INT32 control(PLI_BYTE8* user_data, PLI_INT32 operation)
{
      (void)user_data;
      return vpi_control(operation, find_ap());
}

static PLI_INT32 ctl633(PLI_BYTE8* user_data)
{
      vpi_printf("rc633=%d\n", (int)control(user_data,
            vpiAssertionDisablePassAction));
      return 0;
}

static PLI_INT32 ctl634(PLI_BYTE8* user_data)
{
      vpi_printf("rc634=%d\n", (int)control(user_data,
            vpiAssertionEnablePassAction));
      return 0;
}

static PLI_INT32 ctl635(PLI_BYTE8* user_data)
{
      vpi_printf("rc635=%d\n", (int)control(user_data,
            vpiAssertionDisableFailAction));
      return 0;
}

static PLI_INT32 ctl636(PLI_BYTE8* user_data)
{
      vpi_printf("rc636=%d\n", (int)control(user_data,
            vpiAssertionEnableFailAction));
      return 0;
}

static PLI_INT32 ctl_bad_handle(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("rcscope=%d\n", (int)vpi_control(
            vpiAssertionDisablePassAction,
            vpi_handle_by_name("issue3594_action_controls", NULL)));
      return 0;
}

static PLI_INT32 ctl_report(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("cb_fail=%d cb_succ=%d\n", cb_fail, cb_succ);
      return 0;
}

static void register_controls(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$ctl_init";
      tf.calltf = ctl_init;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl633";
      tf.calltf = ctl633;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl634";
      tf.calltf = ctl634;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl635";
      tf.calltf = ctl635;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl636";
      tf.calltf = ctl636;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl_bad_handle";
      tf.calltf = ctl_bad_handle;
      vpi_register_systf(&tf);
      tf.tfname = "$ctl_report";
      tf.calltf = ctl_report;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_controls, 0 };
