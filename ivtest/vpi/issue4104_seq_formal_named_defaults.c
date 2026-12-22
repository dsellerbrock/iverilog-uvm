/* Issue #4104: named event and sequence references as sequence formal
   defaults (IEEE 1800-2017 16.8/37.51/37.52, 2023 16.8/37.53/37.54). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static unsigned failures;

static void fail(const char *what)
{
      vpi_printf("FAIL %s\n", what);
      failures += 1;
}

static vpiHandle get_formal(vpiHandle seq, unsigned want)
{
      vpiHandle it = vpi_iterate(vpiSeqFormalDecl, seq);
      vpiHandle formal = 0;
      unsigned idx;
      for (idx = 0; idx <= want && it; idx += 1)
            formal = vpi_scan(it);
      if (formal && it) vpi_free_object(it);
      return formal;
}

static int same_handle(vpiHandle a, vpiHandle b)
{
      return a && b && a == b;
}

static void check_instance(const char *base)
{
      char path[64];
      vpiHandle wrap, zformal, zexpr, zdecl;
      vpiHandle evseq, tformal, texpr, tick;
      vpiHandle inner;
      vpiHandle again;

      snprintf(path, sizeof path, "%s.wrap", base);
      wrap = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (!wrap || vpi_get(vpiType, wrap) != vpiSequenceDecl) {
            fail("wrap declaration lookup");
            return;
      }
      zformal = get_formal(wrap, 0);
      zexpr = zformal ? vpi_handle(vpiExpr, zformal) : 0;
      if (!zexpr || vpi_get(vpiType, zexpr) != vpiSequenceInst) {
            fail("z default is not a vpiSequenceInst");
            return;
      }
      again = vpi_handle(vpiExpr, zformal);
      if (!same_handle(zexpr, again))
            fail("z default sequence occurrence is not stable");
      zdecl = vpi_handle(vpiSequenceDecl, zexpr);
      snprintf(path, sizeof path, "%s.inner", base);
      inner = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (!zdecl || !same_handle(zdecl, inner)) {
            const char *got = zdecl ? vpi_get_str(vpiFullName, zdecl) : "(null)";
            vpi_printf("FAIL %s z declaration=%s want=%s\n",
                       base, got, path);
            failures += 1;
      }

      snprintf(path, sizeof path, "%s.evseq", base);
      evseq = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (!evseq || vpi_get(vpiType, evseq) != vpiSequenceDecl) {
            fail("evseq declaration lookup");
            return;
      }
      tformal = get_formal(evseq, 0);
      texpr = tformal ? vpi_handle(vpiExpr, tformal) : 0;
      snprintf(path, sizeof path, "%s.tick", base);
      tick = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (!texpr || vpi_get(vpiType, texpr) != vpiNamedEvent ||
          !same_handle(texpr, tick)) {
            const char *got = texpr && vpi_get(vpiType, texpr) == vpiNamedEvent
                  ? vpi_get_str(vpiFullName, texpr) : "(not an event)";
            vpi_printf("FAIL %s t event=%s want=%s\n", base, got, path);
            failures += 1;
      }
}

static PLI_INT32 check_calltf(PLI_BYTE8 *ud)
{
      (void)ud;
      check_instance("top.u1");
      check_instance("top.u2");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8 *)"$check_named_defaults";
      d.calltf = check_calltf;
      vpi_register_systf(&d);
}

static PLI_INT32 finish_cb(p_cb_data cb)
{
      (void)cb;
      if (failures == 0)
            vpi_printf("PASSED\n");
      else
            vpi_printf("FAILED: %u errors\n", failures);
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = finish_cb;
      vpi_register_cb(&cb);
      reg();
}

void (*vlog_startup_routines[])(void) = {startup, 0};
