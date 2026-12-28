/*
 * Issue #4048: multidimensional module arrays and their ranges through VPI.
 */
#include <stdio.h>
#include <string.h>
#include "vpi_user.h"

#define IEEE_vpiOperand 97
#define IEEE_vpiListOp 37

static unsigned failures;

static void expect(int ok, const char *what)
{
      if (!ok) {
            vpi_printf("FAILED: %s\n", what);
            failures += 1;
      }
}

static int int_of(vpiHandle h)
{
      s_vpi_value v;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static int count(vpiHandle it)
{
      int n = 0;
      while (it && vpi_scan(it)) n += 1;
      return n;
}

static int same_name(vpiHandle h, const char *full)
{
      return h && strcmp(vpi_get_str(vpiFullName, h), full) == 0;
}

static void check_ranges(vpiHandle arr, const char *label)
{
      vpiHandle it;
      vpiHandle range;
      char what[128];
      int n = 0;

      snprintf(what, sizeof what, "%s direct left bound", label);
      expect(vpi_handle(vpiLeftRange, arr)
             && int_of(vpi_handle(vpiLeftRange, arr)) == 3, what);
      snprintf(what, sizeof what, "%s direct right bound", label);
      expect(vpi_handle(vpiRightRange, arr)
             && int_of(vpi_handle(vpiRightRange, arr)) == 2, what);
      snprintf(what, sizeof what, "%s size", label);
      expect(vpi_get(vpiSize, arr) == 6, what);

      it = vpi_iterate(vpiRange, arr);
      while (it && (range = vpi_scan(it))) {
            int left = int_of(vpi_handle(vpiLeftRange, range));
            int right = int_of(vpi_handle(vpiRightRange, range));
            if (n == 0) {
                  snprintf(what, sizeof what, "%s first range", label);
                  expect(left == 3 && right == 2, what);
            } else if (n == 1) {
                  snprintf(what, sizeof what, "%s second range", label);
                  expect(left == -1 && right == 1, what);
            }
            n += 1;
      }
      snprintf(what, sizeof what, "%s two ranges", label);
      expect(n == 2, what);
}

static void check_array(const char *name)
{
      static const char *suffix[6] = {
            "[3][-1]", "[3][0]", "[3][1]",
            "[2][-1]", "[2][0]", "[2][1]"
      };
      static const PLI_INT32 coords[6][2] = {
            {3, -1}, {3, 0}, {3, 1},
            {2, -1}, {2, 0}, {2, 1}
      };
      char full[128];
      char expected[128];
      char what[128];
      vpiHandle arr;
      vpiHandle it;
      vpiHandle elem;
      vpiHandle elems[6];
      int n = 0;
      int idx;

      snprintf(full, sizeof full, "top.%s", name);
      arr = vpi_handle_by_name(full, 0);
      snprintf(what, sizeof what, "%s module array", name);
      expect(arr && vpi_get(vpiType, arr) == vpiModuleArray, what);
      if (!arr) return;
      snprintf(what, sizeof what, "%s name", name);
      expect(strcmp(vpi_get_str(vpiName, arr), name) == 0, what);
      snprintf(what, sizeof what, "%s full name", name);
      expect(same_name(arr, full), what);
      snprintf(what, sizeof what, "%s scope", name);
      expect(vpi_handle(vpiScope, arr) == vpi_handle_by_name("top", 0), what);
      check_ranges(arr, name);

      memset(elems, 0, sizeof elems);
      it = vpi_iterate(vpiModule, arr);
      while (it && (elem = vpi_scan(it))) {
            if (n < 6) elems[n] = elem;
            snprintf(expected, sizeof expected, "top.%s%s", name, suffix[n]);
            snprintf(what, sizeof what, "%s element %d name", name, n);
            expect(same_name(elem, expected), what);
            n += 1;
      }
      snprintf(what, sizeof what, "%s six elements", name);
      expect(n == 6, what);
      for (idx = 0; idx < 6 && idx < n; idx += 1) {
            snprintf(what, sizeof what, "%s element %d module array", name, idx);
            expect(vpi_handle(vpiModuleArray, elems[idx]) == arr, what);
            snprintf(what, sizeof what, "%s element %d instance array", name, idx);
            expect(vpi_handle(vpiInstanceArray, elems[idx]) == arr, what);
            snprintf(what, sizeof what, "%s multi-index %d", name, idx);
            expect(vpi_handle_by_multi_index(arr, 2, (PLI_INT32 *)coords[idx])
                   == elems[idx], what);
            snprintf(expected, sizeof expected, "top.%s%s", name, suffix[idx]);
            snprintf(what, sizeof what, "%s name lookup %d", name, idx);
            expect(vpi_handle_by_name(expected, 0) == elems[idx], what);
      }

      snprintf(what, sizeof what, "%s failed outer tuple", name);
      expect(vpi_handle_by_multi_index(arr, 2, (PLI_INT32 *)coords[0]) != 0
             && vpi_handle_by_multi_index(arr, 2,
                   (PLI_INT32 *)&(PLI_INT32[2]){4, -1}) == 0, what);
      snprintf(what, sizeof what, "%s failed inner tuple", name);
      expect(vpi_handle_by_multi_index(arr, 2,
                   (PLI_INT32 *)&(PLI_INT32[2]){3, 2}) == 0, what);
      expect(vpi_handle_by_multi_index(arr, 2,
                   (PLI_INT32 *)&(PLI_INT32[2]){2, -2}) == 0, what);
      snprintf(expected, sizeof expected, "top.%s[3][2]", name);
      snprintf(what, sizeof what, "%s failed inner name", name);
      expect(vpi_handle_by_name(expected, 0) == 0, what);
      snprintf(expected, sizeof expected, "top.%s[4][-1]", name);
      snprintf(what, sizeof what, "%s failed outer name", name);
      expect(vpi_handle_by_name(expected, 0) == 0, what);
      snprintf(expected, sizeof expected, "top.%s[3]", name);
      snprintf(what, sizeof what, "%s partial tuple name", name);
      expect(vpi_handle_by_name(expected, 0) == 0, what);
}

static PLI_INT32 probe_calltf(PLI_BYTE8 *ud)
{
      vpiHandle top = vpi_handle_by_name("top", 0);
      vpiHandle connected = vpi_handle_by_name("top.connected", 0);
      vpiHandle portless = vpi_handle_by_name("top.portless", 0);
      vpiHandle expr;
      vpiHandle it;
      vpiHandle operand;
      int n = 0;
      (void)ud;

      check_array("connected");
      check_array("portless");

      if (connected) {
            expr = vpi_handle(vpiExpr, connected);
            expect(expr && vpi_get(vpiType, expr) == vpiOperation
                   && vpi_get(vpiOpType, expr) == IEEE_vpiListOp,
                   "connected connection list");
            if (expr) {
                  it = vpi_iterate(IEEE_vpiOperand, expr);
                  while (it && (operand = vpi_scan(it))) {
                        if (n == 0)
                              expect(same_name(operand, "top.packed_in"),
                                     "first connection is packed_in");
                        else if (n == 1)
                              expect(same_name(operand, "top.packed_out"),
                                     "second connection is packed_out");
                        n += 1;
                  }
                  expect(n == 2, "two connections");
            }
      }
      expect(portless && vpi_handle(vpiExpr, portless) == 0,
             "portless array has no connection list");
      expect(top && count(vpi_iterate(vpiModuleArray, top)) == 2,
             "two module arrays");
      expect(top && count(vpi_iterate(vpiInstanceArray, top)) == 2,
             "two instance arrays");

      if (failures == 0)
            vpi_printf("VPI MULTIDIM INSTANCE ARRAYS PASS\nPASSED\n");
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
