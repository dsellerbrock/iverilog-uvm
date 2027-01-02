/* IEEE 1800-2017/2023 39.5.1-39.5.2, 16.5.1, 16.9.3: scoped assertion
 * reset invalidates checker-owned sampled history, while Kill/On retains it. */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static vpiHandle scope_named(const char *name)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      if (!h) vpi_printf("ERROR: missing scope %s\n", name);
      return h;
}

static PLI_INT32 reset_scope(PLI_BYTE8 *data)
{
      vpiHandle h = scope_named("issue4024_reset_history.sub");
      PLI_INT32 rc = h ? vpi_control(vpiAssertionSysReset, h) : 0;
      (void)data;
      vpi_printf("SysReset(sub)=%d\n", (int)rc);
      return 0;
}

static PLI_INT32 kill_scope(PLI_BYTE8 *data)
{
      vpiHandle h = scope_named("issue4024_reset_history.killer");
      PLI_INT32 rc = h ? vpi_control(vpiAssertionSysKill, h) : 0;
      (void)data;
      vpi_printf("SysKill(killer)=%d\n", (int)rc);
      return 0;
}

static PLI_INT32 on_scope(PLI_BYTE8 *data)
{
      vpiHandle h = scope_named("issue4024_reset_history.killer");
      PLI_INT32 rc = h ? vpi_control(vpiAssertionSysOn, h) : 0;
      (void)data;
      vpi_printf("SysOn(killer)=%d\n", (int)rc);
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
      tf.tfname = "$kill_killer";
      tf.calltf = kill_scope;
      vpi_register_systf(&tf);
      tf.tfname = "$on_killer";
      tf.calltf = on_scope;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
