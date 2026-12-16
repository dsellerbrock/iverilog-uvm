#include <string.h>
#include "vpi_user.h"

struct probe {
      const char *array, *scope;
      int index, left, right;
      const char *values[3];
      int callbacks;
      vpiHandle rhs;
};

static struct probe probes[] = {
      {"top.mem", "top.lexical", 1, 5, 4, {"10", "00", "xz"}, 0, 0}
};

static int failures;

static void expect(int ok, const char *message)
{
      if (!ok) {
            vpi_printf("FAIL %s\n", message);
            failures++;
      }
}

static int int_value(vpiHandle obj)
{
      s_vpi_value val;
      if (!obj) return -999;
      val.format = vpiIntVal;
      vpi_get_value(obj, &val);
      return val.value.integer;
}

static void check_value(struct probe *probe, int step)
{
      s_vpi_value val;
      expect(probe->rhs != 0, "force RHS available for fresh read");
      if (!probe->rhs) return;
      val.format = vpiBinStrVal;
      vpi_get_value(probe->rhs, &val);
      expect(val.format == vpiBinStrVal && val.value.str &&
             strcmp(val.value.str, probe->values[step]) == 0,
             "fresh four-state RHS value");
}

static PLI_INT32 force_cb(p_cb_data cb)
{
      struct probe *probe = (struct probe *)cb->user_data;
      vpiHandle rhs, parent, left, right, memory, word, scope;
      const char *name;
      if (!cb->obj || vpi_get(vpiType, cb->obj) != vpiForce)
            return 0;
      probe->callbacks++;
      rhs = probe->rhs = vpi_handle(vpiRhs, cb->obj);
      expect(rhs != 0, "callback force RHS missing");
      if (!rhs) return 0;
      expect(vpi_get(vpiType, rhs) == vpiPartSelect, "RHS type");
      expect(vpi_get(vpiSize, rhs) == 2, "RHS width");
      scope = vpi_handle(vpiScope, rhs);
      name = scope ? vpi_get_str(vpiFullName, scope) : 0;
      expect(name && strcmp(name, probe->scope) == 0, "RHS lexical scope");
      parent = vpi_handle(vpiParent, rhs);
      memory = vpi_handle_by_name(probe->array, 0);
      word = memory ? vpi_handle_by_index(memory, probe->index) : 0;
      expect(parent && word && vpi_compare_objects(parent, word),
             "RHS parent is the selected array word");
      left = vpi_handle(vpiLeftRange, rhs);
      right = vpi_handle(vpiRightRange, rhs);
      expect(left && right && int_value(left) == probe->left &&
             int_value(right) == probe->right, "RHS bounds");
      check_value(probe, 0);
      return 0;
}

static void register_force(vpiHandle target, struct probe *probe)
{
      s_cb_data cb;
      memset(&cb, 0, sizeof cb);
      cb.reason = cbForce;
      cb.cb_rtn = force_cb;
      cb.obj = target;
      cb.user_data = (PLI_BYTE8 *)probe;
      expect(cb.obj != 0 && vpi_register_cb(&cb) != 0, "register callback");
}

static PLI_INT32 setup(PLI_BYTE8 *unused)
{
      (void)unused;
      register_force(vpi_handle_by_name("top.out", 0), &probes[0]);
      return 0;
}

static PLI_INT32 check(PLI_BYTE8 *unused)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle it = vpi_iterate(vpiArgument, call);
      vpiHandle arg = it ? vpi_scan(it) : 0;
      s_vpi_value val;
      int step = int_value(arg);
      (void)unused;
      if (it) vpi_free_object(it);
      expect(step >= 0 && step < 3, "valid test step");
      if (step >= 0 && step < 3) {
            unsigned i;
            for (i = 0; i < sizeof probes / sizeof probes[0]; i++) {
                  expect(probes[i].callbacks == 1, "force callback count");
                  check_value(&probes[i], step);
            }
      }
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
      tf.tfname = "$issue4297_setup";
      tf.calltf = setup;
      vpi_register_systf(&tf);
      tf.type = vpiSysFunc;
      tf.sysfunctype = vpiIntFunc;
      tf.tfname = "$issue4297_check";
      tf.calltf = check;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
