/* Check split multidimensional packed actuals on instance-array ports
 * (IEEE 1800-2017/2023 23.3.3.5, 37.14 detail 3, issue #3877).
 */

#include <stdio.h>
#include <string.h>

#include "vpi_user.h"

#ifndef vpiPackedArrayVar
#define vpiPackedArrayVar 623
#endif

static int failures = 0;
static const char *top = "issue3877_packed_instance_array_highconn";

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

static void check_row_parent(vpiHandle hi, const char *what, int row,
                             int row_left, int row_right)
{
      char label[1024];
      vpiHandle parent = vpi_handle(vpiParent, hi);
      vpiHandle idx = parent ? vpi_handle(vpiIndex, parent) : 0;
      s_vpi_value val;
      int got = -1;
      if (idx) {
            val.format = vpiIntVal;
            vpi_get_value(idx, &val);
            got = val.value.integer;
      }
      snprintf(label, sizeof label, "%.180s parent row index is %d (got %d)",
               what, row, got);
      check(label, parent && vpi_get(vpiLeftRange, parent) == row_left
            && vpi_get(vpiRightRange, parent) == row_right
            && got == row);
}

static void check_concat_parent(vpiHandle hi, const char *what)
{
      char label[1024];
      vpiHandle parent = vpi_handle(vpiParent, hi);
      vpiHandle n = need("issue3877_packed_instance_array_highconn.n");
      vpiHandle it;
      vpiHandle op0;
      snprintf(label, sizeof label, "%.180s parent is concat expression", what);
      check(label, parent && vpi_get(vpiType, parent) == vpiOperation
            && vpi_get(vpiOpType, parent) == vpiConcatOp);
      if (!parent) return;
      snprintf(label, sizeof label, "%.180s parent size is 6", what);
      check(label, vpi_get(vpiSize, parent) == 6);
      it = vpi_iterate(vpiOperand, parent);
      op0 = it ? vpi_scan(it) : 0;
      snprintf(label, sizeof label, "%.180s parent operand is n", what);
      check(label, op0 == n && (it == 0 || vpi_scan(it) == 0));
}

static void check_row_slice(const char *inst, int row, int row_left,
                            int row_right, int left, int right,
                            const char *value)
{
      char label[1024];
      vpiHandle hi = highconn(inst, "p");
      snprintf(label, sizeof label, "%s.p highconn exists", inst);
      check(label, hi != 0);
      if (!hi) return;
      snprintf(label, sizeof label, "%s.p highconn is part select", inst);
      check(label, vpi_get(vpiType, hi) == vpiPartSelect);
      check_bounds(hi, label, left, right);
      check_row_parent(hi, label, row, row_left, row_right);
      snprintf(label, sizeof label, "%s.p highconn value", inst);
      check_value(hi, label, value);
      check_formal(inst, "p", value);
}

static void check_concat_slice(const char *inst, int left, int right,
                               const char *value)
{
      char label[1024];
      vpiHandle hi = highconn(inst, "p");
      snprintf(label, sizeof label, "%s.p highconn exists", inst);
      check(label, hi != 0);
      if (!hi) return;
      snprintf(label, sizeof label, "%s.p highconn is part select", inst);
      check(label, vpi_get(vpiType, hi) == vpiPartSelect);
      check_bounds(hi, label, left, right);
      check_concat_parent(hi, label);
      snprintf(label, sizeof label, "%s.p highconn value", inst);
      check_value(hi, label, value);
      check_formal(inst, "p", value);
}

static PLI_INT32 probe_calltf(PLI_BYTE8 *user_data)
{
      (void)user_data;

      check_row_slice("rows[0]", 3, 5, 4, 5, 4, "10");
      check_row_slice("rows[1]", 2, 5, 4, 5, 4, "01");

      check_row_slice("slices[0]", 4, 0, 2, 1, 2, "01");
      check_concat_slice("slices[1]", 3, 2, "01");
      check_row_slice("slices[2]", 5, 0, 2, 0, 1, "11");

      check_row_slice("rev[0]", 2, 5, 4, 5, 4, "01");
      check_row_slice("rev[1]", 3, 5, 4, 5, 4, "10");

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

      check_row_slice("rows[0]", 3, 5, 4, 5, 4, "xz");
      check_row_slice("rows[1]", 2, 5, 4, 5, 4, "10");

      check_row_slice("slices[0]", 4, 0, 2, 1, 2, "10");
      check_concat_slice("slices[1]", 3, 2, "0z");
      check_row_slice("slices[2]", 5, 0, 2, 0, 1, "1x");

      check_row_slice("rev[0]", 2, 5, 4, 5, 4, "10");
      check_row_slice("rev[1]", 3, 5, 4, 5, 4, "xz");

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
      tf.tfname = (PLI_BYTE8 *)"$issue3877_probe";
      tf.calltf = probe_calltf;
      vpi_register_systf(&tf);

      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = (PLI_BYTE8 *)"$issue3877_probe_changed";
      tf.calltf = probe_changed_calltf;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
