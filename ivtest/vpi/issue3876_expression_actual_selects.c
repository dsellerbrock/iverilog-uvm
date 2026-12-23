/* Check split expression actuals on instance-array port high connections
 * (IEEE 1800-2017/2023 23.3.3.5 and 37.14 detail 3, issue #3876).
 */

#include <stdio.h>
#include <string.h>

#include "vpi_user.h"

static int failures = 0;
static const char *top = "issue3876_expression_actual_selects";

static void check(const char *what, int ok)
{
      if (!ok) {
            printf("FAILED: %s\n", what);
            failures += 1;
      }
}

static vpiHandle need(const char *path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      char label[1024];
      snprintf(label, sizeof label, "handle %s exists", path);
      check(label, h != 0);
      return h;
}

static vpiHandle highconn(const char *inst, const char *port)
{
      char path[256];
      vpiHandle m;
      snprintf(path, sizeof path, "%s.%s", top, inst);
      m = need(path);
      vpiHandle it;
      vpiHandle p;
      if (!m) return 0;
      it = vpi_iterate(vpiPort, m);
      while (it && (p = vpi_scan(it)) != 0) {
            const char *name = vpi_get_str(vpiName, p);
            if (name && strcmp(name, port) == 0)
                  return vpi_handle(vpiHighConn, p);
      }
      snprintf(path, sizeof path, "%s.%s.%s port", top, inst, port);
      check(path, 0);
      return 0;
}

static void value_string(vpiHandle h, char *buf, size_t len)
{
      s_vpi_value value;
      value.format = vpiBinStrVal;
      vpi_get_value(h, &value);
      if (value.value.str)
            snprintf(buf, len, "%s", value.value.str);
      else
            snprintf(buf, len, "<null>");
}

static void check_value(vpiHandle h, const char *what, const char *want)
{
      char got[64];
      char label[1024];
      if (!h) {
            check(what, 0);
            return;
      }
      value_string(h, got, sizeof got);
      snprintf(label, sizeof label, "%s value is %s (got %s)",
               what, want, got);
      check(label, strcmp(got, want) == 0);
}

static void check_formal(const char *inst, const char *port,
                         const char *want)
{
      char path[128];
      char label[1024];
      snprintf(path, sizeof path, "%s.%s.%s", top, inst, port);
      snprintf(label, sizeof label, "%s formal", path);
      check_value(need(path), label, want);
}

static void check_bounds(vpiHandle hi, const char *what, int left, int right)
{
      char label[1024];
      snprintf(label, sizeof label,
               "%.180s bounds are %d:%d (got %d:%d)", what, left, right,
               (int)vpi_get(vpiLeftRange, hi),
               (int)vpi_get(vpiRightRange, hi));
      check(label, vpi_get(vpiLeftRange, hi) == left
            && vpi_get(vpiRightRange, hi) == right);
}

static void check_concat_parent(vpiHandle hi, const char *what)
{
      char label[1024];
      vpiHandle parent = vpi_handle(vpiParent, hi);
      vpiHandle x = need("issue3876_expression_actual_selects.x");
      vpiHandle y = need("issue3876_expression_actual_selects.y");
      vpiHandle it;
      vpiHandle op0;
      vpiHandle op1;
      snprintf(label, sizeof label, "%.180s parent is concat expression", what);
      check(label, parent && vpi_get(vpiType, parent) == vpiOperation
            && vpi_get(vpiOpType, parent) == vpiConcatOp);
      if (!parent) return;
      snprintf(label, sizeof label, "%.180s parent size is 6", what);
      check(label, vpi_get(vpiSize, parent) == 6);
      it = vpi_iterate(vpiOperand, parent);
      op0 = it ? vpi_scan(it) : 0;
      op1 = it ? vpi_scan(it) : 0;
      snprintf(label, sizeof label, "%.180s parent has operands x and y", what);
      check(label, op0 == x && op1 == y && (it == 0 || vpi_scan(it) == 0));
}

static void check_projected(const char *inst, const char *port,
                            int left, int right, const char *value,
                            int concat, int parent_size)
{
      char label[1024];
      vpiHandle hi = highconn(inst, port);
      snprintf(label, sizeof label, "%s.%s highconn exists", inst, port);
      check(label, hi != 0);
      if (!hi) return;
      snprintf(label, sizeof label, "%s.%s highconn is part select", inst, port);
      check(label, vpi_get(vpiType, hi) == vpiPartSelect);
      check_bounds(hi, label, left, right);
      snprintf(label, sizeof label, "%s.%s highconn value", inst, port);
      check_value(hi, label, value);
      if (concat) {
            check_concat_parent(hi, label);
      } else if (parent_size) {
            vpiHandle parent = vpi_handle(vpiParent, hi);
            snprintf(label, sizeof label, "%s.%s parent size is %d",
                     inst, port, parent_size);
            check(label, parent && vpi_get(vpiSize, parent) == parent_size);
      }
      check_formal(inst, port, value);
}

static PLI_INT32 probe_calltf(PLI_BYTE8 *user_data)
{
      (void)user_data;

      check_projected("mid[0]", "p", 1, 0, "11", 1, 0);
      check_projected("mid[1]", "p", 3, 2, "10", 1, 0);
      check_projected("mid[2]", "p", 5, 4, "10", 1, 0);

      check_projected("bits[3]", "p", 3, 3, "1", 1, 0);
      check_projected("bits[4]", "p", 4, 4, "0", 1, 0);

      check_projected("slice[0]", "p", 1, 0, "11", 0, 4);
      check_projected("slice[1]", "p", 3, 2, "10", 0, 4);

      check_projected("ones[0]", "p", 1, 0, "11", 0, 6);
      check_projected("ones[1]", "p", 3, 2, "11", 0, 6);
      check_projected("ones[2]", "p", 5, 4, "11", 0, 6);

      if (failures) {
            vpi_control(vpiFinish, 1);
            return 0;
      }
      printf("PASSED\n");
      return 0;
}

static PLI_INT32 probe_changed_calltf(PLI_BYTE8 *user_data)
{
      (void)user_data;

      check_projected("mid[0]", "p", 1, 0, "10", 1, 0);
      check_projected("mid[1]", "p", 3, 2, "1x", 1, 0);
      check_projected("mid[2]", "p", 5, 4, "0z", 1, 0);

      check_projected("bits[3]", "p", 3, 3, "1", 1, 0);
      check_projected("bits[4]", "p", 4, 4, "z", 1, 0);

      if (failures) {
            vpi_control(vpiFinish, 1);
            return 0;
      }
      printf("PASSED\n");
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;

      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = (PLI_BYTE8 *)"$issue3876_probe";
      tf.calltf = probe_calltf;
      vpi_register_systf(&tf);

      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = (PLI_BYTE8 *)"$issue3876_probe_changed";
      tf.calltf = probe_changed_calltf;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
