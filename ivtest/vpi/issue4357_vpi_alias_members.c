/* IEEE 1800-2017 37.74 / 1800-2023 37.76: member alias operands. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static unsigned failures;

static void expect(int ok, const char *what)
{
      if (!ok) {
            ++failures;
            vpi_printf("FAILED: %s\n", what);
      }
}

static vpiHandle lookup(vpiHandle scope, const char *name)
{
      vpiHandle h = vpi_handle_by_name(name, scope);
      expect(h != 0, name);
      return h;
}

static int integer(vpiHandle h)
{
      s_vpi_value value;
      if (!h) return vpiUndefined;
      value.format = vpiIntVal;
      vpi_get_value(h, &value);
      return value.value.integer;
}

static void bits_equal(vpiHandle h, const char *want)
{
      s_vpi_value value;
      if (!h) return;
      value.format = vpiBinStrVal;
      vpi_get_value(h, &value);
      expect(value.value.str && !strcmp(value.value.str, want), "live value");
}

static vpiHandle member(vpiHandle net, const char *name)
{
      vpiHandle it = vpi_iterate(vpiMember, net), item, result = 0;
      while (it && (item = vpi_scan(it))) {
            const char *actual = vpi_get_str(vpiName, item);
            if (actual && !strcmp(actual, name)) result = item;
      }
      expect(result != 0, name);
      return result;
}

static void check_part(vpiHandle lhs, vpiHandle parent, int left, int right)
{
      expect(vpi_get(vpiType, lhs) == vpiPartSelect, "select type");
      expect(parent && vpi_handle(vpiParent, lhs) == parent, "select parent");
      expect(vpi_get(vpiConstantSelect, lhs) == 1, "constant select");
      expect(integer(vpi_handle(vpiLeftRange, lhs)) == left, "left bound");
      expect(integer(vpi_handle(vpiRightRange, lhs)) == right, "right bound");
      expect(vpi_get(vpiSize, lhs) == abs(left - right) + 1, "select width");
}

static void check_member(vpiHandle h, const char *name, vpiHandle parent,
                         int size, int left, int right)
{
      expect(vpi_get(vpiType, h) == vpiNet, "member type");
      expect(!strcmp(vpi_get_str(vpiName, h), name), "member name");
      expect(parent && vpi_handle(vpiParent, h) == parent, "member parent");
      expect(vpi_get(vpiSize, h) == size, "member width");
      expect(vpi_get(vpiLeftRange, h) == left &&
             vpi_get(vpiRightRange, h) == right, "member declared bounds");
}

static PLI_INT32 inspect(PLI_BYTE8 *unused)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle args = vpi_iterate(vpiArgument, call);
      vpiHandle phase_arg = args ? vpi_scan(args) : 0;
      int phase = integer(phase_arg);
      const char *two_bits = phase ? "01" : "10";
      const char *four_bits = phase ? "0101" : "1010";
      vpiHandle top = lookup(0, "top");
      vpiHandle lhs, rhs, parent, stmt, it;
      unsigned count = 0, seen = 0;
      (void)unused;

      if (phase_arg) expect(!vpi_scan(args), "one probe argument");
      if (!top) goto done;

      it = vpi_iterate(vpiAliasStmt, top);
      while (it && (stmt = vpi_scan(it))) {
            int line = vpi_get(vpiLineNo, stmt);
            lhs = vpi_handle(vpiLhs, stmt);
            rhs = vpi_handle(vpiRhs, stmt);
            ++count;
            expect(vpi_get(vpiType, stmt) == vpiAliasStmt, "object type");
            expect(vpi_handle(vpiScope, stmt) == top, "declaring scope");
            expect(!strcmp(vpi_get_str(vpiType, stmt), "vpiAliasStmt"),
                   "type name");
            expect(lhs && rhs, "two endpoint handles");
            if (!lhs || !rhs) continue;
            switch (line) {
                case 8: {
                  vpiHandle f = member(lookup(top, "record"), "f");
                  check_member(f, "f", lookup(top, "record"), 8, 1, 0);
                  parent = vpi_handle_by_index(f, 1);
                  expect(parent != 0, "packed member row");
                  expect(vpi_get(vpiSize, parent) == 4, "packed row width");
                  check_part(lhs, parent, 3, 2);
                  expect(rhs == lookup(top, "member_rhs"), "member RHS");
                  expect(seen == 0, "duplicate packed member");
                  seen |= 1u;
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  continue;
                }
                case 14: {
                  vpiHandle odd = lookup(top, "odd");
                  check_member(lhs, "field.", odd, 2, 1, 0);
                  expect(rhs == lookup(top, "odd_rhs"), "escaped member RHS");
                  expect(seen == 1, "duplicate escaped member");
                  seen |= 2u;
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  continue;
                }
                case 20: {
                  vpiHandle uni = lookup(top, "uni");
                  check_member(lhs, "u", uni, 4, 3, 0);
                  expect(lhs == member(uni, "u"), "union member identity");
                  expect(rhs == lookup(top, "union_rhs"), "union member RHS");
                  expect(seen == 3, "duplicate union member");
                  seen |= 4u;
                  bits_equal(lhs, four_bits);
                  bits_equal(rhs, four_bits);
                  continue;
                }
                case 26: {
                  parent = vpi_handle(vpiParent, lhs);
                  expect(vpi_get(vpiType, lhs) == vpiNet,
                         "unpacked member type");
                  expect(!strcmp(vpi_get_str(vpiName, lhs), "f"),
                         "unpacked member name");
                  expect(parent && !strcmp(vpi_get_str(vpiName, parent), "rec"),
                         "unpacked member parent name");
                  expect(parent && vpi_handle(vpiParent, parent) == 0,
                         "unpacked aggregate is top of path");
                  expect(vpi_get(vpiSize, lhs) == 2, "unpacked member width");
                  expect(vpi_get(vpiLeftRange, lhs) == 1 &&
                         vpi_get(vpiRightRange, lhs) == 0,
                         "unpacked member declared bounds");
                  expect(rhs == lookup(top, "unpacked_rhs"),
                         "unpacked member RHS");
                  expect(seen == 7, "duplicate unpacked member");
                  seen |= 8u;
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  continue;
                }
                case 31: {
                  parent = vpi_handle(vpiParent, lhs);
                  expect(vpi_get(vpiType, lhs) == vpiPartSelect,
                         "unpacked select type");
                  expect(parent && !strcmp(vpi_get_str(vpiName, parent), "f"),
                         "unpacked select parent name");
                  expect(parent && vpi_handle(vpiParent, parent) &&
                         !strcmp(vpi_get_str(vpiName,
                                vpi_handle(vpiParent, parent)), "rec_sel"),
                         "unpacked select aggregate name");
                  expect(vpi_get(vpiConstantSelect, lhs) == 1,
                         "unpacked select constant");
                  expect(integer(vpi_handle(vpiLeftRange, lhs)) == 1 &&
                         integer(vpi_handle(vpiRightRange, lhs)) == 0,
                         "unpacked select bounds");
                  expect(rhs == lookup(top, "unpacked_select_rhs"),
                         "unpacked select RHS");
                  expect(seen == 15, "duplicate unpacked select");
                  seen |= 16u;
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  continue;
                }
                default:
                  expect(0, "unexpected alias source line");
                  continue;
            }
      }
      expect(count == 5 && seen == 31, "exact member alias objects");

done:
      if (phase) {
            if (!failures) vpi_printf("issue4357 PASSED\n");
            vpi_control(vpiFinish, failures != 0);
      }
      return 0;
}

static void register_task(void)
{
      s_vpi_systf_data task = {0};
      task.type = vpiSysTask;
      task.tfname = "$inspect_alias";
      task.calltf = inspect;
      vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = {register_task, 0};
