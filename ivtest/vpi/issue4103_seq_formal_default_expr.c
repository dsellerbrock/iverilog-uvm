/* Issue #4103: declared default expressions of ordinary sequence formals
   (IEEE 1800-2017 16.8/37.51, IEEE 1800-2023 16.8/37.53). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiAddOp
#define vpiAddOp 24
#endif

static unsigned failures;

static void fail(const char *what)
{
      vpi_printf("FAIL %s\n", what);
      failures += 1;
}

static int int_value(vpiHandle h)
{
      s_vpi_value v;
      if (!h) return -1;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static int named(vpiHandle h, const char *path)
{
      const char *name;
      if (!h) return 0;
      name = vpi_get_str(vpiFullName, h);
      return name && strcmp(name, path) == 0;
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

static void check_instance(const char *base, int width, int value)
{
      char path[64];
      vpiHandle seq, formal, expr;
      vpiHandle w, seed, operands[3] = {0, 0, 0};
      vpiHandle it;
      unsigned count = 0;

      snprintf(path, sizeof path, "%s.sq", base);
      seq = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (!seq || vpi_get(vpiType, seq) != vpiSequenceDecl) {
            fail("sequence declaration lookup");
            return;
      }

      formal = get_formal(seq, 0);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      if (!formal || expr)
            fail("z has no declared default, vpiExpr must be NULL");

      formal = get_formal(seq, 1);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      if (!formal || !expr ||
          vpi_get(vpiType, expr) != vpiConstant ||
          vpi_get(vpiSize, expr) != 1 || int_value(expr) != 1) {
            fail("a default is not the exact 1-bit constant 1'b1");
      }

      formal = get_formal(seq, 2);
      expr = formal ? vpi_handle(vpiExpr, formal) : 0;
      if (!formal || !expr || vpi_get(vpiType, expr) != vpiOperation ||
          vpi_get(vpiOpType, expr) != vpiAddOp ||
          vpi_get(vpiSize, expr) != 32) {
            fail("b default is not a 32-bit vpiAddOp expression");
            return;
      }
      it = vpi_iterate(vpiOperand, expr);
      while (it && count < 3 && (operands[count] = vpi_scan(it)))
            count += 1;
      snprintf(path, sizeof path, "%s.W", base);
      w = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      snprintf(path, sizeof path, "%s.seed", base);
      seed = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      if (count != 2 || !operands[0] || !operands[1] ||
          !named(operands[0], w ? vpi_get_str(vpiFullName, w) : "") ||
          !named(operands[1], seed ? vpi_get_str(vpiFullName, seed) : "")) {
            vpi_printf("FAIL %s b operands count=%u\n", base, count);
            failures += 1;
      }
      if (int_value(expr) != width + value) {
            vpi_printf("FAIL %s b default=%d want=%d\n", base,
                       int_value(expr), width + value);
            failures += 1;
      }
}

static PLI_INT32 check_calltf(PLI_BYTE8 *ud)
{
      static unsigned call_count;
      unsigned phase = call_count++;
      (void)ud;
      if (phase == 0) {
            check_instance("top.u8", 8, 1);
            check_instance("top.u16", 16, 2);
      } else if (phase == 1) {
            check_instance("top.u8", 8, 5);
            check_instance("top.u16", 16, 7);
      } else {
            fail("unexpected extra check call");
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8 *)"$check_formal_defaults";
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
