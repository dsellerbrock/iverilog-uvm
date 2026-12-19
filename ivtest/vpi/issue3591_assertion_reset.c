/* IEEE 1800-2017/2023 39.5.2: vpi_control(vpiAssertionReset, assertion)
 * discards current concurrent-assertion attempts, restores the initial
 * assertion state, and returns 1. */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static vpiHandle find_pk(void)
{
      vpiHandle iterator = vpi_iterate(vpiAssertion, NULL);
      vpiHandle assertion;
      while (iterator && (assertion = vpi_scan(iterator))) {
            const char*name = vpi_get_str(vpiName, assertion);
            if (name && strcmp(name, "pk") == 0)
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

static PLI_INT32 reset_init(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpiHandle pk = find_pk();
      if (pk) {
            vpi_register_assertion_cb(pk, cbAssertionFailure, cb, 0);
            vpi_register_assertion_cb(pk, cbAssertionSuccess, cb, 0);
      }
      return 0;
}

static PLI_INT32 reset_assert(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("rc=%d\n", (int)vpi_control(vpiAssertionReset, find_pk()));
      return 0;
}

static PLI_INT32 reset_report(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpi_printf("cb_fail=%d cb_succ=%d\n", cb_fail, cb_succ);
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$reset_init";
      tf.calltf = reset_init;
      vpi_register_systf(&tf);
      tf.tfname = "$reset_assert";
      tf.calltf = reset_assert;
      vpi_register_systf(&tf);
      tf.tfname = "$reset_report";
      tf.calltf = reset_report;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
