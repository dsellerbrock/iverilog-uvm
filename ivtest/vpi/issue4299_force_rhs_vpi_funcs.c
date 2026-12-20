#include <stdlib.h>
#include <string.h>
#include "vpi_user.h"

struct probe {
      const char *target;
      int pair;
      int callbacks;
      int read_delta;
      int read_value;
};

static struct probe probes[] = {
      {"top.forced_add", 0, 0, -1, 0},
      {"top.forced_pair", 1, 0, -1, 0}
};

static int compiletf_count;
static int calltf_count;
static int failures;

static void expect(int ok, const char *message, const char *target)
{
      if (!ok) {
            vpi_printf("FAIL %s: %s\n", target, message);
            failures++;
      }
}

static int constant_value(vpiHandle obj)
{
      s_vpi_value val;
      val.format = vpiIntVal;
      vpi_get_value(obj, &val);
      return val.value.integer;
}

static void check_call(vpiHandle call, int expected_arg, const char *target)
{
      char *name;
      vpiHandle it, arg;

      expect(vpi_get(vpiType, call) == vpiSysFuncCall,
             "operand is a vpiSysFuncCall", target);
      name = vpi_get_str(vpiName, call);
      expect(name && strcmp(name, "$issue4299_fn") == 0,
             "call name is $issue4299_fn", target);
      it = vpi_iterate(vpiArgument, call);
      expect(it != 0, "call has an argument iterator", target);
      arg = it ? vpi_scan(it) : 0;
      expect(arg != 0, "call has its argument", target);
      if (arg)
            expect(vpi_get(vpiType, arg) == vpiConstant
                   && constant_value(arg) == expected_arg,
                   "call argument value", target);
      if (it)
            expect(vpi_scan(it) == 0, "call has one argument", target);
}

static PLI_INT32 force_cb(p_cb_data cb)
{
      struct probe *probe = (struct probe *)cb->user_data;
      const char *target = probe->target;
      vpiHandle rhs, ops[4], it, op;
      s_vpi_value val;
      int count = 0, before, after_nav, expected_delta, expected_value;

      if (!cb->obj || vpi_get(vpiType, cb->obj) != vpiForce)
            return 0;
      probe->callbacks++;
      rhs = vpi_handle(vpiRhs, cb->obj);
      expect(rhs != 0, "force RHS missing", target);
      if (!rhs) return 0;
      expect(vpi_get(vpiType, rhs) == vpiOperation,
             "RHS root is a vpiOperation", target);
      expect(vpi_get(vpiOpType, rhs) == vpiAddOp,
             "RHS root is addition", target);

      before = calltf_count;
      it = vpi_iterate(vpiOperand, rhs);
      while (it && count < 4 && (op = vpi_scan(it)) != 0)
            ops[count++] = op;
      expect(count == 2, "addition has two operands", target);
      if (count == 2) {
            check_call(ops[0], probe->pair ? 1 : 3, target);
            if (probe->pair) {
                  check_call(ops[1], 2, target);
                  expect(ops[0] != ops[1],
                         "same-name calls have distinct handles", target);
            } else {
                  expect(vpi_get(vpiType, ops[1]) == vpiConstant
                         && constant_value(ops[1]) == 4,
                         "addition right operand is 4", target);
            }
      }
      after_nav = calltf_count;
      expect(after_nav == before,
             "navigation does not evaluate the call", target);

      expected_delta = probe->pair ? 2 : 1;
      expected_value = probe->pair ? 0x43 : 0x27;
      val.format = vpiIntVal;
      val.value.integer = 0;
      vpi_get_value(rhs, &val);
      probe->read_delta = calltf_count - before;
      probe->read_value = val.value.integer;
      expect(probe->read_delta == expected_delta,
             "enclosing read evaluates each call once", target);
      expect(probe->read_value == expected_value,
             "enclosing read has expected value", target);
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
      for (i = 0; i < sizeof probes / sizeof probes[0]; i++) {
            expect(probes[i].callbacks == 1,
                   "force callback count", probes[i].target);
            expect(probes[i].read_delta == (probes[i].pair ? 2 : 1),
                   "RHS read calltf count", probes[i].target);
            expect(probes[i].read_value == (probes[i].pair ? 0x43 : 0x27),
                   "RHS read value", probes[i].target);
      }
      expect(compiletf_count == 3,
             "one compiletf per source function occurrence", "top");
      expect(calltf_count == 6,
             "three force calls plus three explicit-read calls", "top");
      val.format = vpiIntVal;
      val.value.integer = failures == 0;
      vpi_put_value(call, &val, 0, vpiNoDelay);
      return 0;
}

static PLI_INT32 fn_compiletf(PLI_BYTE8 *unused)
{
      (void)unused;
      compiletf_count++;
      return 0;
}

static PLI_INT32 fn_calltf(PLI_BYTE8 *unused)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle it = vpi_iterate(vpiArgument, call);
      vpiHandle arg = it ? vpi_scan(it) : 0;
      s_vpi_value val;
      int arg_value = 0;
      (void)unused;
      if (!arg) {
            vpi_printf("FAIL $issue4299_fn: missing argument\n");
            failures++;
            return 0;
      }
      val.format = vpiIntVal;
      vpi_get_value(arg, &val);
      arg_value = val.value.integer;
      calltf_count++;
      val.format = vpiIntVal;
      val.value.integer = 0x20 + arg_value;
      vpi_put_value(call, &val, 0, vpiNoDelay);
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$issue4299_setup";
      tf.calltf = setup;
      vpi_register_systf(&tf);
      tf.type = vpiSysFunc;
      tf.sysfunctype = vpiIntFunc;
      tf.tfname = "$issue4299_check";
      tf.calltf = check;
      vpi_register_systf(&tf);
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysFunc;
      tf.sysfunctype = vpiIntFunc;
      tf.tfname = "$issue4299_fn";
      tf.compiletf = fn_compiletf;
      tf.calltf = fn_calltf;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
