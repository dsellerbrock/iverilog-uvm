/*
 * Issue #4317 (part 1 of #3502): VPI view of the time-zero driver of
 * an undelayed explicit continuous assignment from a packed two-state
 * variable. The driver's delivered state reads Z until its one Active
 * delivery, a source write from a cbStartOfSimulation callback stays
 * staged through the callback window, the view holds for a
 * strength-bearing driver too, and a resolved net whose driver changes
 * without changing the net still reports the driver change
 * (IEEE 1800-2017/2023 38.36.1, 38.36.3, 4.9.1).
 */
#include <stdio.h>
#include <string.h>
#include "vpi_user.h"

/* One watched value-change callback per target. */
struct watch_s {
      const char*tag;
      vpiHandle obj;
      unsigned calls;
      unsigned times[4];
      char values[4][8];
};

static struct watch_s watches[8];
static unsigned n_watches;
static unsigned failures;

static void expect(int ok, const char*what)
{
      if (!ok) {
	    vpi_printf("FAILED: %s\n", what);
	    failures += 1;
      }
}

static struct watch_s*watch_for(const char*tag)
{
      for (unsigned i = 0; i < n_watches; i += 1)
	    if (!strcmp(watches[i].tag, tag))
		  return &watches[i];
      return 0;
}

static const char*value_str(vpiHandle h, char*buf, size_t size)
{
      static s_vpi_value value;
      value.format = vpiBinStrVal;
      vpi_get_value(h, &value);
      snprintf(buf, size, "%s", value.value.str ? value.value.str : "<none>");
      return buf;
}

static PLI_INT32 changed(p_cb_data cb)
{
      struct watch_s*w = (struct watch_s*)cb->user_data;
      if (w->calls < 4) {
	    w->times[w->calls] = (unsigned)cb->time->low;
	    snprintf(w->values[w->calls], sizeof w->values[0],
		     "%s", cb->value->value.str ? cb->value->value.str : "<none>");
      }
      w->calls += 1;
      return 0;
}

static void watch(const char*tag, vpiHandle h)
{
      static s_vpi_time time = { vpiSimTime, 0, 0, 0 };
      static s_vpi_value value = { vpiBinStrVal, { 0 } };
      s_cb_data cb;
      expect(h != 0, tag);
      if (h == 0 || n_watches >= (unsigned)(sizeof watches / sizeof watches[0]))
	    return;
      memset(&cb, 0, sizeof cb);
      cb.reason = cbValueChange;
      cb.cb_rtn = changed;
      cb.obj = h;
      cb.time = &time;
      cb.value = &value;
      watches[n_watches].tag = tag;
      watches[n_watches].obj = h;
      watches[n_watches].calls = 0;
      cb.user_data = (PLI_BYTE8*)&watches[n_watches];
      n_watches += 1;
      expect(vpi_register_cb(&cb) != 0, "value-change callback placed");
}

/* Find the continuous assignment whose left-hand side is named lhs. */
static vpiHandle contassign_named(const char*lhs)
{
      vpiHandle top = vpi_handle_by_name((PLI_BYTE8*)"top", NULL);
      vpiHandle it, ca;
      if (top == 0)
	    return 0;
      it = vpi_iterate(vpiContAssign, top);
      while ((ca = it ? vpi_scan(it) : 0) != 0) {
	    vpiHandle l = vpi_handle(vpiLhs, ca);
	    char name[64];
	    if (l && vpi_get_str(vpiName, l))
		  snprintf(name, sizeof name, "%s", vpi_get_str(vpiName, l));
	    else
		  name[0] = 0;
	    if (!strcmp(name, lhs))
		  return ca;
      }
      return 0;
}

static void expect_read(const char*what, vpiHandle h, const char*want)
{
      char buf[32];
      expect(h != 0 && !strcmp(value_str(h, buf, sizeof buf), want), what);
}

static PLI_INT32 start_of_sim(p_cb_data cb)
{
      vpiHandle b;
      (void)cb;

      /* Before the scheduler runs, no time-zero driver has delivered
	 anything yet, so each assignment reads Z and its net resolves
	 without it (38.36.1, 38.36.3). This holds with default and with
	 weak strengths alike. */
      expect_read("SOS: t assignment reads z", contassign_named("t"), "z");
      expect_read("SOS: tw assignment reads z", contassign_named("tw"), "z");
      expect_read("SOS: r assignment reads z", contassign_named("r"), "z");
      expect_read("SOS: net t reads z",
		  vpi_handle_by_name((PLI_BYTE8*)"top.t", NULL), "z");
      expect_read("SOS: net tw reads z",
		  vpi_handle_by_name((PLI_BYTE8*)"top.tw", NULL), "z");

      /* A write from a start-of-simulation callback stays staged: the
	 pending delivery has not run, so the driver still reads Z. */
      b = vpi_handle_by_name((PLI_BYTE8*)"top.b", NULL);
      expect(b != 0, "top.b handle");
      if (b) {
	    s_vpi_value value;
	    memset(&value, 0, sizeof value);
	    value.format = vpiBinStrVal;
	    value.value.str = (PLI_BYTE8*)"1";
	    expect(vpi_put_value(b, &value, 0, vpiNoDelay) == 0,
		   "start-of-simulation write placed");
      }
      expect_read("SOS: staged write not delivered yet",
		  contassign_named("t"), "z");

      watch("ca_t", contassign_named("t"));
      watch("net_t", vpi_handle_by_name((PLI_BYTE8*)"top.t", NULL));
      watch("ca_w", contassign_named("tw"));
      watch("net_w", vpi_handle_by_name((PLI_BYTE8*)"top.tw", NULL));
      watch("ca_r", contassign_named("r"));
      watch("net_r", vpi_handle_by_name((PLI_BYTE8*)"top.r", NULL));
      return 0;
}

static void expect_one(const char*tag, unsigned time, const char*value)
{
      struct watch_s*w = watch_for(tag);
      expect(w && w->calls == 1 && w->times[0] == time
	     && !strcmp(w->values[0], value), tag);
}

static PLI_INT32 done_calltf(PLI_BYTE8*ud)
{
      struct watch_s*w;
      (void)ud;

      /* The staged preload plus the staged callback write deliver
	 once, in Active at time zero: t sees 1, not the default 0, and
	 the weak driver sees its own 0. */
      expect_one("ca_t", 0, "1");
      expect_one("net_t", 0, "1");
      expect_one("ca_w", 0, "0");
      expect_one("net_w", 0, "0");

      /* The resolved driver delivers 1 at time zero and 0 at t=1. The
	 net settles once, from Z to the strong constant's 1, at time
	 zero; the weak driver's later change does not move the resolved
	 value, so no further callback reaches the net (Table 6-7). */
      w = watch_for("ca_r");
      expect(w && w->calls == 2 && w->times[0] == 0
	     && !strcmp(w->values[0], "1")
	     && w->times[1] == 1 && !strcmp(w->values[1], "0"), "ca_r");
      expect_one("net_r", 0, "1");
      expect_read("done: net r holds 1",
		  vpi_handle_by_name((PLI_BYTE8*)"top.r", NULL), "1");

      if (failures == 0)
	    vpi_printf("VPI BUFZT0 PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      static s_vpi_time time = { vpiSimTime, 0, 0, 0 };
      s_cb_data cb;
      s_vpi_systf_data d;
      memset(&cb, 0, sizeof cb);
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = start_of_sim;
      cb.time = &time;
      expect(vpi_register_cb(&cb) != 0, "start-of-simulation callback placed");
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8*)"$vpibt0done";
      d.calltf = done_calltf;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
