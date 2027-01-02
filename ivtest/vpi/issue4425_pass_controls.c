/* IEEE 1800-2017/2023 39.5.2: vpi_control actions apply to one exact immediate,
 * immediate-cover or deferred assertion statement as well as a concurrent
 * assertion. This helper finds the statement by its source line and reports
 * the control result.
 */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static PLI_INT32 ctl(PLI_BYTE8* user_data)
{
      (void)user_data;
      vpiHandle call = vpi_handle(vpiSysTfCall, NULL);
      vpiHandle args = vpi_iterate(vpiArgument, call);
      vpiHandle line_arg = vpi_scan(args);
      vpiHandle op_arg = vpi_scan(args);
      s_vpi_value line_value, op_value;
      line_value.format = vpiIntVal;
      op_value.format = vpiIntVal;
      vpi_get_value(line_arg, &line_value);
      vpi_get_value(op_arg, &op_value);
      int line = line_value.value.integer;
      int operation = op_value.value.integer;

      vpiHandle iterator = vpi_iterate(vpiAssertion, NULL), assertion;
      while (iterator && (assertion = vpi_scan(iterator))) {
            if (vpi_get(vpiLineNo, assertion) != line)
                  continue;
            int rc = (int)vpi_control(operation, assertion);
            vpi_printf("CTL line=%d op=%d rc=%d\n", line, operation, rc);
            return 0;
      }
      vpi_printf("CTL line=%d op=%d missing=1\n", line, operation);
      return 0;
}

static void register_controls(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$ctl";
      tf.calltf = ctl;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_controls, 0 };
