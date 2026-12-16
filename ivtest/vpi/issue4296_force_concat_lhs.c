/*
 * Issue #4296 (IEEE 1800-2017 37.77, 1800-2023 37.79): the vpiLhs
 * relation of a force or release with a concatenation target is a
 * vpiOperation with vpiOpType vpiConcatOp, its operands in source
 * (MSB first) order, each operand parented to the concat handle.
 */
#include <stdio.h>
#include <string.h>
#include "vpi_user.h"

static unsigned failures;

/* The force statement that drives <name>, or nil. */
static vpiHandle force_stmt_of(const char*name)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      vpiHandle it = h ? vpi_iterate(vpiDriver, h) : 0;
      vpiHandle x;
      while (it && (x = vpi_scan(it))) {
        if (vpi_get(vpiType, x) == vpiForce) return x;
      }
      return 0;
}

static void expect_op(const char*step, vpiHandle op, const char*name,
                      int left, int right, vpiHandle parent)
{
      if (!op || strcmp(vpi_get_str(vpiFullName, op), name)
        || vpi_get(vpiLeftRange, op) != left
        || vpi_get(vpiRightRange, op) != right
        || (parent && vpi_handle(vpiParent, op) != parent)) {
        vpi_printf("FAILED %s: operand %s\n", step, name);
        failures += 1;
      }
}

static vpiHandle concat_lhs(const char*step, const char*name, int nops)
{
      vpiHandle st = force_stmt_of(name);
      vpiHandle lhs, ops, op;
      int n = 0;
      if (!st) {
        vpi_printf("FAILED %s: no force statement\n", step);
        failures += 1;
        return 0;
      }
      lhs = vpi_handle(vpiLhs, st);
      if (!lhs || vpi_get(vpiType, lhs) != vpiOperation
        || vpi_get(vpiOpType, lhs) != vpiConcatOp) {
        vpi_printf("FAILED %s: vpiLhs is not a concat operation\n", step);
        failures += 1;
        return 0;
      }
      ops = vpi_iterate(vpiOperand, lhs);
      while (ops && (op = vpi_scan(ops))) {
        n += 1;
        if (n > nops || vpi_get(vpiType, op) == vpiMemory) {
          vpi_printf("FAILED %s: unexpected operand %d\n", step, n);
          failures += 1;
        }
      }
      if (n != nops) {
        vpi_printf("FAILED %s: %d operands, want %d\n", step, n, nops);
        failures += 1;
      }
      return lhs;
}

static void expect_concat(const char*step, vpiHandle lhs, int pos,
                          const char*name, int left, int right)
{
      vpiHandle ops = vpi_iterate(vpiOperand, lhs), op;
      int n = 0;
      while (ops && (op = vpi_scan(ops))) {
        if (n == pos)
          expect_op(step, op, name, left, right, lhs);
        n += 1;
      }
}

static void expect_value(const char*step, const char*name, const char*want)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      s_vpi_value val;
      val.format = vpiBinStrVal;
      if (!h) {
        vpi_printf("FAILED %s: no object %s\n", step, name);
        failures += 1;
        return;
      }
      vpi_get_value(h, &val);
      if (strcmp(val.value.str, want)) {
        vpi_printf("FAILED %s: %s is %s, want %s\n",
                   step, name, val.value.str, want);
        failures += 1;
      }
}

static PLI_INT32 probe_calltf(PLI_BYTE8*ud)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle it = vpi_iterate(vpiArgument, call);
      vpiHandle arg = it ? vpi_scan(it) : 0;
      s_vpi_value val;
      int step = 0;
      (void)ud;
      val.format = vpiIntVal;
      if (!arg) {
        vpi_printf("FAILED: no argument\n");
        failures += 1;
      } else {
        vpi_get_value(arg, &val);
        step = val.value.integer;
      }
      if (it)
        vpi_free_object(it);
      switch (step) {
      case 1: {
        vpiHandle lhs = concat_lhs("1", "top.b", 2);
        if (lhs) {
          expect_concat("1", lhs, 0, "top.a[2]", 2, 2);
          expect_concat("1", lhs, 1, "top.b[5:4]", 5, 4);
        }
        expect_value("1", "top.b", "zz0xzzzz");
        break;
      }
      case 2: {
        vpiHandle lhs = concat_lhs("2", "top.a", 2);
        if (lhs) {
          vpiHandle it2 = vpi_iterate(vpiOperand, lhs);
          vpiHandle op0 = it2 ? vpi_scan(it2) : 0;
          vpiHandle op1 = it2 ? vpi_scan(it2) : 0;
          expect_op("2", op0, "top.a", 7, 0, lhs);
          if (!op1 || vpi_get(vpiType, op1) != vpiOperation
            || vpi_get(vpiOpType, op1) != vpiConcatOp
            || vpi_handle(vpiParent, op1) != lhs) {
            vpi_printf("FAILED 2: inner concat missing\n");
            failures += 1;
          } else {
            vpiHandle it3 = vpi_iterate(vpiOperand, op1);
            expect_op("2", it3 ? vpi_scan(it3) : 0, "top.c", 7, 0, op1);
            expect_op("2", it3 ? vpi_scan(it3) : 0, "top.d", 7, 0, op1);
          }
        }
        expect_value("2", "top.a", "10011000");
        expect_value("2", "top.d", "10010101");
        break;
      }
      case 3: {
        vpiHandle lhs = concat_lhs("3", "top.e", 1);
        if (lhs)
          expect_concat("3", lhs, 0, "top.e", 7, 0);
        expect_value("3", "top.e", "00000001");
        break;
      }
      case 4: {
        vpiHandle st = force_stmt_of("top.x");
        vpiHandle lhs = st ? vpi_handle(vpiLhs, st) : 0;
        if (!lhs || vpi_get(vpiType, lhs) != vpiNet) {
          vpi_printf("FAILED 4: control LHS is not a single net\n");
          failures += 1;
        }
        break;
      }
      default:
        vpi_printf("FAILED: unknown step %d\n", step);
        failures += 1;
        break;
      }
      if (!failures && step == 4)
        vpi_printf("VPI FORCE CONCAT LHS PASS\nPASSED\n");
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$probe";
      tf.calltf = probe_calltf;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };

