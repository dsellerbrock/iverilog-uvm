/*
 * Measure the relative CPU cost of whole-queue property assignment against
 * direct queue assignment.  Before #4605 the property path deep-copies the
 * old container for its change check, so the ratio is near 1; after removing
 * that unnecessary copy the property path is about one third of the direct
 * path on this calibrated pair of loops.
 */
#include <string.h>
#include <time.h>
#include "vpi_user.h"

static clock_t start_time;
static clock_t prop_ticks;
static clock_t local_ticks;
static int have_start;

static PLI_INT32 bench_start(PLI_BYTE8 *ud)
{
      (void)ud;
      start_time = clock();
      have_start = 1;
      return 0;
}

static PLI_INT32 prop_stop(PLI_BYTE8 *ud)
{
      (void)ud;
      if (have_start) prop_ticks += clock() - start_time;
      have_start = 0;
      return 0;
}

static PLI_INT32 local_stop(PLI_BYTE8 *ud)
{
      (void)ud;
      if (have_start) local_ticks += clock() - start_time;
      have_start = 0;
      return 0;
}

static PLI_INT32 bench_report(PLI_BYTE8 *ud)
{
      double p = (double)prop_ticks / CLOCKS_PER_SEC;
      double l = (double)local_ticks / CLOCKS_PER_SEC;
      double ratio = l > 0.0 ? p / l : 99.0;
      (void)ud;
      vpi_printf("BENCH prop=%.6f local=%.6f ratio=%.3f\n", p, l, ratio);
      if (l > 0.05 && ratio < 0.60)
            vpi_printf("BENCH PASS\n");
      else
            vpi_printf("BENCH FAIL\n");
      return 0;
}

static void reg(const char *name, PLI_INT32 (*fn)(PLI_BYTE8*))
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8*)name;
      d.calltf = fn;
      vpi_register_systf(&d);
}

static void start(void)
{
      reg("$bench_start", bench_start);
      reg("$prop_stop", prop_stop);
      reg("$local_stop", local_stop);
      reg("$bench_report", bench_report);
}

void (*vlog_startup_routines[])(void) = { start, 0 };
