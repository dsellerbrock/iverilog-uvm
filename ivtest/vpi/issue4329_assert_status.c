#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <string.h>

static int failed;

static PLI_INT32 on_failure(PLI_INT32 reason, p_vpi_time time,
                            vpiHandle assertion, p_vpi_attempt_info info,
                            PLI_BYTE8 *user_data)
{
      (void)reason; (void)time; (void)assertion; (void)info; (void)user_data;
      return 0;
}

static PLI_INT32 check_status(p_cb_data cb)
{
      vpiHandle it, obj;
      int seen_pass = 0, seen_fail = 0;

      (void)cb;
      it = vpi_iterate(vpiAssertion, 0);
      while (it && (obj = vpi_scan(it))) {
            const char *name = vpi_get_str(vpiFullName, obj);
            if (!name) continue;
            if (strcmp(name, "issue4329_assert_status.p_pass") == 0) {
                  int covered = vpi_get(vpiCovered, obj);
                  int covered_max = vpi_get(vpiCoveredMax, obj);
                  int failures = vpi_get(vpiAssertFailureCovered, obj);
                  seen_pass = 1;
                  if (covered != 1 || covered_max != 1 || failures != 0) {
                        vpi_printf("p_pass: covered %d max %d failure %d\n",
                                   covered, covered_max, failures);
                        failed = 1;
                  }
            } else if (strcmp(name, "issue4329_assert_status.p_fail") == 0) {
                  int covered = vpi_get(vpiCovered, obj);
                  int covered_max = vpi_get(vpiCoveredMax, obj);
                  int failures = vpi_get(vpiAssertFailureCovered, obj);
                  seen_fail = 1;
                  if (covered != 0 || covered_max != 0 || failures != 1) {
                        vpi_printf("p_fail: covered %d max %d failure %d\n",
                                   covered, covered_max, failures);
                        failed = 1;
                  }
            }
      }
      if (!seen_pass || !seen_fail) {
            vpi_printf("missing assertion handles: pass %d fail %d\n",
                       seen_pass, seen_fail);
            failed = 1;
      }
      if (!failed)
            vpi_printf("PASSED: assertion covered and failure-covered counts\n");
      return 0;
}

/* A failing concurrent assertion reports cbAssertionFailure only when some
   assertion callback is registered, so subscribe before the clocks start. */
static PLI_INT32 subscribe(p_cb_data cb)
{
      vpiHandle it, obj;

      (void)cb;
      it = vpi_iterate(vpiAssertion, 0);
      while (it && (obj = vpi_scan(it))) {
            vpi_free_object(vpi_register_assertion_cb(obj, cbAssertionFailure,
                                                      on_failure, 0));
      }
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.cb_rtn = subscribe;
      cb.reason = cbStartOfSimulation;
      vpi_free_object(vpi_register_cb(&cb));
      cb.cb_rtn = check_status;
      cb.reason = cbEndOfSimulation;
      vpi_free_object(vpi_register_cb(&cb));
}

void (*vlog_startup_routines[])(void) = { startup, 0 };
