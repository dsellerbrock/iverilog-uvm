/* IEEE 1800-2017/2023 39.5.1-39.5.2, 16.9.3-16.9.4: scoped assertion
 * reset invalidates explicit-clock sampled history owned by the target
 * assertion, while an untouched instance and a procedural consumer keep it. */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static PLI_INT32 reset_scope(PLI_BYTE8 *data)
{
      vpiHandle h = vpi_handle_by_name(
	    (PLI_BYTE8*)"issue4025_reset_explicit_clock.sub", 0);
      PLI_INT32 rc = h ? vpi_control(vpiAssertionSysReset, h) : 0;
      (void)data;
      vpi_printf("SysReset(sub)=%d\n", (int)rc);
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$rst_sub";
      tf.calltf = reset_scope;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
