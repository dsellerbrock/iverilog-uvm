/* Check #4062: an explicit strong operand pending at end of simulation fails
 * the composite attempt once through the assertion callback, while a weak
 * operand pending there does not turn a vacuous implication into failure. */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int cb_fail_count = 0;

static PLI_INT32 mismatch_failure(PLI_INT32 reason, p_vpi_time t,
                                   vpiHandle assertion, p_vpi_attempt_info info,
                                   PLI_BYTE8 *user_data)
{
      (void)reason; (void)t; (void)assertion; (void)info; (void)user_data;
      cb_fail_count++;
      vpi_printf("CB_FAIL_MISMATCH\n");
      return 0;
}

static PLI_INT32 end_of_simulation(p_cb_data cb)
{
      (void)cb;
      vpi_printf("CB_COUNTS fail=%d\n", cb_fail_count);
      return 0;
}

static PLI_INT32 start_of_simulation(p_cb_data cb)
{
      vpiHandle h;
      (void)cb;
      h = vpi_handle_by_name((PLI_BYTE8*)"issue4062_strong_composite.mismatch", 0);
      if (h) vpi_register_assertion_cb(h, cbAssertionFailure,
                                       mismatch_failure, 0);
      else vpi_printf("ERROR: missing mismatch assertion\n");
      return 0;
}

static void register_callbacks(void)
{
      s_cb_data cb;
      memset(&cb, 0, sizeof cb);
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = start_of_simulation;
      if (!vpi_register_cb(&cb))
            vpi_printf("ERROR: cannot register start callback\n");
      memset(&cb, 0, sizeof cb);
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = end_of_simulation;
      if (!vpi_register_cb(&cb))
            vpi_printf("ERROR: cannot register end callback\n");
}

void (*vlog_startup_routines[])(void) = { register_callbacks, 0 };
