#include <stdlib.h>
#include <string.h>
#include "vpi_user.h"

struct probe {
      const char *target;
      int expected_op;
      const char *expected_value;
      int callbacks;
};

static struct probe probes[] = {
      {"top.or_val", vpiBitOrOp, "11", 0},
      {"top.nested_val", vpiBitNegOp, "1110", 0},
      {"top.four_state_val", vpiBitOrOp, "1x", 0},
      {"top.unary_val", vpiMinusOp, "1101", 0},
      {"top.cond_val", vpiConditionOp, "10", 0},
      {"top.concat_val", vpiConcatOp, "01x", 0}
};

static int failures;

static void expect(int ok, const char *message, const char *target)
{
      if (!ok) {
            vpi_printf("FAIL %s: %s\n", target, message);
            failures++;
      }
}

static int operand_count(vpiHandle op, vpiHandle ops[4])
{
      vpiHandle it = vpi_iterate(vpiOperand, op);
      vpiHandle arg;
      int count = 0;
      while (it && count < 4 && (arg = vpi_scan(it)) != 0)
            ops[count++] = arg;
      return count;
}

static const char *bin_value(vpiHandle obj)
{
      static char buf[32];
      s_vpi_value val;
      val.format = vpiBinStrVal;
      vpi_get_value(obj, &val);
      if (!val.value.str) return "<nil>";
      strncpy(buf, val.value.str, sizeof buf - 1);
      buf[sizeof buf - 1] = 0;
      return buf;
}

static void check_const(vpiHandle obj, const char *width,
                        const char *value, const char *target)
{
      expect(vpi_get(vpiType, obj) == vpiConstant,
             "operand is a constant", target);
      expect(vpi_get(vpiSize, obj) == atoi(width),
             "operand has its context-sized width", target);
      expect(strcmp(bin_value(obj), value) == 0,
             "operand has its context-sized value", target);
}

static PLI_INT32 force_cb(p_cb_data cb)
{
      struct probe *probe = (struct probe *)cb->user_data;
      vpiHandle rhs, child;
      vpiHandle ops[4];
      int count, gc;
      const char *target = probe->target;

      if (!cb->obj || vpi_get(vpiType, cb->obj) != vpiForce)
            return 0;
      probe->callbacks++;
      rhs = vpi_handle(vpiRhs, cb->obj);
      expect(rhs != 0, "callback force RHS missing", target);
      if (!rhs) return 0;
      expect(vpi_get(vpiType, rhs) == vpiOperation,
             "RHS root is a vpiOperation", target);
      expect(vpi_get(vpiOpType, rhs) == probe->expected_op,
             "RHS root operation type", target);
      expect(strcmp(bin_value(rhs), probe->expected_value) == 0,
             "RHS root value", target);

      count = operand_count(rhs, ops);
      switch (probe->expected_op) {
        case vpiBitOrOp:
            expect(count == 2, "bit-or operand count", target);
            if (count == 2) {
                  if (probe->target[4] == 'o') {
                        check_const(ops[0], "2", "01", target);
                        check_const(ops[1], "2", "10", target);
                  } else {
                        check_const(ops[0], "2", "00", target);
                        check_const(ops[1], "2", "1x", target);
                  }
            }
            break;
        case vpiBitNegOp:
            expect(count == 1, "bit-neg operand count", target);
            if (count == 1) {
                  child = ops[0];
                  expect(vpi_get(vpiType, child) == vpiOperation,
                         "nested operand operation", target);
                  expect(vpi_get(vpiOpType, child) == vpiBitAndOp,
                         "nested operand operation type", target);
                  expect(strcmp(bin_value(child), "0001") == 0,
                         "nested operand value", target);
                  gc = operand_count(child, ops);
                  expect(gc == 2, "nested operand count", target);
                  if (gc == 2) {
                        check_const(ops[0], "4", "0101", target);
                        check_const(ops[1], "4", "0011", target);
                  }
            }
            break;
        case vpiMinusOp:
            expect(count == 1, "minus operand count", target);
            if (count == 1)
                  check_const(ops[0], "4", "0011", target);
            break;
        case vpiConditionOp:
            expect(count == 3, "condition operand count", target);
            if (count == 3) {
                  expect(strcmp(bin_value(ops[0]), "1") == 0,
                         "condition operand value", target);
                  check_const(ops[1], "2", "10", target);
                  check_const(ops[2], "2", "0x", target);
            }
            break;
        case vpiConcatOp:
            expect(count == 2, "concat operand count", target);
            if (count == 2) {
                  check_const(ops[0], "2", "01", target);
                  check_const(ops[1], "1", "x", target);
            }
            break;
      }
      return 0;
}

static void register_force(struct probe *probe)
{
      s_cb_data cb;
      vpiHandle target = vpi_handle_by_name(probe->target, 0);
      memset(&cb, 0, sizeof cb);
      cb.reason = cbForce;
      cb.cb_rtn = force_cb;
      cb.obj = target;
      cb.user_data = (PLI_BYTE8 *)probe;
      expect(target != 0 && vpi_register_cb(&cb) != 0,
             "register force callback", probe->target);
}

static PLI_INT32 setup(PLI_BYTE8 *unused)
{
      unsigned i;
      (void)unused;
      for (i = 0; i < sizeof probes / sizeof probes[0]; i++)
            register_force(&probes[i]);
      return 0;
}

static PLI_INT32 check(PLI_BYTE8 *unused)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      s_vpi_value val;
      unsigned i;
      (void)unused;
      for (i = 0; i < sizeof probes / sizeof probes[0]; i++)
            expect(probes[i].callbacks == 1,
                   "force callback count", probes[i].target);
      val.format = vpiIntVal;
      val.value.integer = failures == 0;
      vpi_put_value(call, &val, 0, vpiNoDelay);
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$issue4298_setup";
      tf.calltf = setup;
      vpi_register_systf(&tf);
      tf.type = vpiSysFunc;
      tf.sysfunctype = vpiIntFunc;
      tf.tfname = "$issue4298_check";
      tf.calltf = check;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
