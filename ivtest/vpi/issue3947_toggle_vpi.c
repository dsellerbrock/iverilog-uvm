#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <string.h>

#ifndef vpiCoverageStart
#define vpiCoverageStart     750
#define vpiCoverageStop      751
#define vpiCoverageReset     752
#define vpiCoverageCheck     753
#define vpiStatementCoverage 762
#define vpiToggleCoverage    763
#endif

static void fail(const char *label, int got, int wanted)
{
      vpi_printf("FAIL %s got=%d wanted=%d\n", label, got, wanted);
}

static void check(int condition, const char *label, int got, int wanted)
{
      if (!condition)
            fail(label, got, wanted);
}

static PLI_INT32 check_toggle(PLI_BYTE8 *user_data)
{
      s_vpi_vlog_info vlog;
      s_vpi_error_info error;
      int disabled = 0;
      int value, err;
      unsigned i;
      vpiHandle dut = vpi_handle_by_name((PLI_BYTE8 *)"issue3947_toggle.d", 0);
      vpiHandle signal = vpi_handle_by_name((PLI_BYTE8 *)"issue3947_toggle.d.data", 0);
      (void)user_data;

      vpi_get_vlog_info(&vlog);
      for (i = 0; i < (unsigned)vlog.argc; i++) {
            if (strcmp(vlog.argv[i], "+ivl-no-toggle-coverage") == 0)
                  disabled = 1;
      }
      if (!dut || !signal) {
            vpi_printf("FAIL missing coverage handles\n");
            return 0;
      }

      if (disabled) {
            value = vpi_get(vpiToggleCoverage, dut);
            err = vpi_chk_error(&error);
            check(value == 0 && err == 0, "disabled module coverage", value, 0);
            check(err == 0, "disabled module coverage error", err, 0);

            value = vpi_get(vpiCovered, signal);
            err = vpi_chk_error(&error);
            check(value == 0 && err == 0, "disabled signal covered", value, 0);
            check(err == 0, "disabled signal covered error", err, 0);

            value = vpi_get(vpiCoveredMax, signal);
            err = vpi_chk_error(&error);
            check(value == 0 && err == 0, "disabled signal covered max", value, 0);
            check(err == 0, "disabled signal covered max error", err, 0);

            value = vpi_control(vpiCoverageCheck, vpiToggleCoverage, dut);
            err = vpi_chk_error(&error);
            check(value == 0 && err == 0, "disabled CHECK", value, 0);
            check(err == 0, "disabled CHECK error", err, 0);

            value = vpi_control(vpiCoverageStart, vpiToggleCoverage, dut);
            err = vpi_chk_error(&error);
            check(value == 0 && err == 0, "disabled START", value, 0);
            check(err == 0, "disabled START error", err, 0);

            value = vpi_control(vpiCoverageStop, vpiToggleCoverage, dut);
            err = vpi_chk_error(&error);
            check(value == 1 && err == 0, "disabled STOP", value, 1);
            check(err == 0, "disabled STOP error", err, 0);

            value = vpi_control(vpiCoverageReset, vpiToggleCoverage, dut);
            err = vpi_chk_error(&error);
            check(value == 1 && err == 0, "disabled RESET", value, 1);
            check(err == 0, "disabled RESET error", err, 0);
            return 0;
      }

      value = vpi_get(vpiToggleCoverage, dut);
      err = vpi_chk_error(&error);
      check(value == 4, "live module coverage", value, 4);
      check(err == 0, "live module coverage error", err, 0);

      value = vpi_get(vpiCovered, signal);
      err = vpi_chk_error(&error);
      check(value == 4, "live signal covered", value, 4);
      check(err == 0, "live signal covered error", err, 0);

      value = vpi_get(vpiCoveredMax, signal);
      err = vpi_chk_error(&error);
      check(value == 4, "live signal covered max", value, 4);
      check(err == 0, "live signal covered max error", err, 0);

      value = vpi_get(vpiCoveredCount, signal);
      err = vpi_chk_error(&error);
      check(value == 4, "live signal covered count", value, 4);
      check(err == 0, "live signal covered count error", err, 0);

      value = vpi_control(vpiCoverageCheck, vpiToggleCoverage, dut);
      err = vpi_chk_error(&error);
      check(value == 1, "live CHECK", value, 1);
      check(err == 0, "live CHECK error", err, 0);

      value = vpi_control(vpiCoverageReset, vpiToggleCoverage, dut);
      err = vpi_chk_error(&error);
      check(value == 1, "live RESET", value, 1);
      check(err == 0, "live RESET error", err, 0);

      value = vpi_get(vpiToggleCoverage, dut);
      err = vpi_chk_error(&error);
      check(value == 0, "live reset count", value, 0);
      check(err == 0, "live reset count error", err, 0);

      value = vpi_get(vpiCovered, signal);
      err = vpi_chk_error(&error);
      check(value == 0, "live reset signal covered", value, 0);
      check(err == 0, "live reset signal covered error", err, 0);

      value = vpi_get(vpiCoveredMax, signal);
      err = vpi_chk_error(&error);
      check(value == 4, "live reset signal max", value, 4);
      check(err == 0, "live reset signal max error", err, 0);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data data = {0};
      data.type = vpiSysTask;
      data.tfname = (PLI_BYTE8 *)"$check_toggle";
      data.calltf = check_toggle;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
