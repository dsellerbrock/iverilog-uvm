/* Check #4063 VPI counts for compound cover property attempts. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static const char *const names[] = {
      "cp_nonvac", "cp_vac", "cp_false", "cp_dis", "cp_imp",
      "cp_final_strong", "cp_final_weak", 0
};

static PLI_INT32 end_of_simulation(p_cb_data cb)
{
      const char *const*s;
      (void)cb;
      for (s = names; *s; s++) {
            char path[160];
            vpiHandle h;
            snprintf(path, sizeof path, "issue4063_cover_composite.%s", *s);
            h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
            if (!h) {
                  vpi_printf("ERROR: missing %s\n", *s);
                  continue;
            }
            vpi_printf("COUNTS %s attempt=%d success=%d vac=%d\n", *s,
                       vpi_get(vpiAssertAttemptCovered, h),
                       vpi_get(vpiAssertSuccessCovered, h),
                       vpi_get(vpiAssertVacuousSuccessCovered, h));
      }
      return 0;
}

static void register_callbacks(void)
{
      s_cb_data cb;
      memset(&cb, 0, sizeof cb);
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = end_of_simulation;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { register_callbacks, 0 };
