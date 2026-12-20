/* IEEE 1800-2017 37.74 / 1800-2023 37.76: selected alias operands. */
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

static void check_location(vpiHandle stmt, vpiHandle scope, int line)
{
      const char *file = vpi_get_str(vpiFile, stmt);
      const char *name = "issue4356_vpi_alias_selects.sv";
      size_t len = file ? strlen(file) : 0;
      size_t name_len = strlen(name);
      expect(len >= name_len && !strcmp(file + len - name_len, name),
             "source file");
      expect(vpi_get(vpiType, stmt) == vpiAliasStmt, "object type");
      expect(!strcmp(vpi_get_str(vpiType, stmt), "vpiAliasStmt"),
             "type name");
      expect(vpi_handle(vpiScope, stmt) == scope, "declaring scope");
      expect(vpi_get(vpiLineNo, stmt) == line, "source line");
}

static void check_part(vpiHandle lhs, vpiHandle parent, int indexed,
                       int direction, int left, int right)
{
      expect(vpi_get(vpiType, lhs) ==
             (indexed ? vpiIndexedPartSelect : vpiPartSelect), "select type");
      expect(parent && vpi_handle(vpiParent, lhs) == parent, "select parent");
      expect(vpi_get(vpiConstantSelect, lhs) == 1, "constant select");
      expect(integer(vpi_handle(indexed ? vpiBaseExpr : vpiLeftRange, lhs))
             == left, "select left bound or base");
      expect(integer(vpi_handle(indexed ? vpiWidthExpr : vpiRightRange, lhs))
             == right, "select right bound or width");
      expect(vpi_get(vpiSize, lhs) ==
             (indexed ? right : abs(left - right) + 1), "select width");
      if (indexed)
            expect(vpi_get(vpiIndexedPartSelectType, lhs) == direction,
                   "indexed select direction");
}

static PLI_INT32 inspect(PLI_BYTE8 *unused)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle args = vpi_iterate(vpiArgument, call);
      vpiHandle phase_arg = args ? vpi_scan(args) : 0;
      int phase = integer(phase_arg);
      const char *two_bits = phase ? "01" : "10";
      const char *chain_bit = phase ? "0" : "1";
      const char *simple_bit = phase ? "1" : "0";
      const char *row_bits = phase ? "0101" : "0110";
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
            check_location(stmt, top, line);
            expect(lhs && rhs, "two endpoint handles");
            if (!lhs || !rhs) continue;
            switch (line) {
                case 8: {
                  parent = vpi_handle(vpiParent, lhs);
                  if (parent == lookup(top, "chain_a")) {
                        check_part(lhs, parent, 0, 0, 1, 0);
                        if (seen & 1u) expect(0, "duplicate chain_a");
                        seen |= 1u;
                  } else if (parent == lookup(top, "chain_b")) {
                        check_part(lhs, parent, 0, 0, 3, 2);
                        if (seen & 2u) expect(0, "duplicate chain_b");
                        seen |= 2u;
                  } else if (parent == lookup(top, "chain_c")) {
                        check_part(lhs, parent, 0, 0, 1, 0);
                        if (seen & 4u) expect(0, "duplicate chain_c");
                        seen |= 4u;
                  } else {
                        expect(0, "chain lhs parent");
                  }
                  expect(rhs == lookup(top, "chain_rhs"), "chain RHS");
                  break;
                }
                case 13:
                  parent = lookup(top, "ascending");
                  check_part(lhs, parent, 0, 0, 3, 4);
                  expect(rhs == lookup(top, "slice_rhs"), "slice RHS");
                  seen |= 8u;
                  break;
                case 18:
                  parent = vpi_handle_by_index(lookup(top, "bank"), 2);
                  check_part(lhs, parent, 0, 0, 4, 3);
                  expect(rhs == lookup(top, "word_rhs"), "word slice RHS");
                  seen |= 16u;
                  break;
                case 23:
                  parent = vpi_handle_by_index(lookup(top, "packed_bus"), 1);
                  check_part(lhs, parent, 1, vpiPosIndexed, 3, 2);
                  expect(rhs == lookup(top, "packed_rhs"), "packed up RHS");
                  seen |= 32u;
                  break;
                case 24:
                  parent = vpi_handle_by_index(lookup(top, "packed_bus"), 0);
                  check_part(lhs, parent, 1, vpiNegIndexed, 4, 2);
                  expect(rhs == lookup(top, "packed_down_rhs"),
                         "packed down RHS");
                  seen |= 64u;
                  break;
                case 30:
                  parent = lookup(top, "rows");
                  expect(lhs == vpi_handle_by_index(parent, 0), "packed row");
                  expect(rhs == lookup(top, "row_rhs"), "packed row RHS");
                  bits_equal(lhs, row_bits);
                  bits_equal(rhs, row_bits);
                  seen |= 128u;
                  continue;
                case 31:
                  parent = vpi_handle_by_index(lookup(top, "rows"), 1);
                  check_part(lhs, parent, 0, 0, 4, 3);
                  expect(rhs == lookup(top, "row_slice_rhs"),
                         "row slice RHS");
                  seen |= 256u;
                  break;
                case 38:
                  check_part(lhs, lookup(top, "onebit_net"), 0, 0, 2, 2);
                  expect(vpi_get(vpiSize, lhs) == 1, "one-bit part width");
                  expect(rhs == lookup(top, "onebit_rhs"), "one-bit RHS");
                  bits_equal(lhs, simple_bit);
                  seen |= 512u;
                  continue;
                case 39:
                  check_part(lhs, lookup(top, "idxbit_net"), 1,
                             vpiPosIndexed, 1, 1);
                  expect(vpi_get(vpiSize, lhs) == 1, "one-bit indexed width");
                  expect(rhs == lookup(top, "idxbit_rhs"), "idxbit RHS");
                  bits_equal(lhs, chain_bit);
                  bits_equal(rhs, chain_bit);
                  seen |= 1024u;
                  continue;
                case 45:
                  parent = lookup(top, "bits");
                  expect(lhs == vpi_handle_by_index(parent, -1), "net bit");
                  expect(rhs == lookup(top, "bit_rhs"), "bit RHS");
                  bits_equal(lhs, simple_bit);
                  bits_equal(rhs, simple_bit);
                  seen |= 2048u;
                  continue;
                case 49:
                  expect(vpi_get(vpiType, lhs) == vpiNetArray &&
                         vpi_get(vpiType, rhs) == vpiNetArray,
                         "unpacked subarray operands");
                  expect(vpi_handle(vpiParent, lhs) == lookup(top, "matrix") &&
                         vpi_handle(vpiParent, rhs) == lookup(top, "matrix_rhs"),
                         "unpacked subarray parents");
                  expect(integer(vpi_handle(vpiLeftRange, lhs)) == 1 &&
                         integer(vpi_handle(vpiRightRange, lhs)) == 1,
                         "remaining unpacked dimension");
                  parent = vpi_handle_by_index(lhs, 1);
                  expect(parent != 0, "unpacked subarray word");
                  bits_equal(parent, two_bits);
                  parent = vpi_handle_by_index(rhs, 1);
                  expect(parent != 0, "unpacked subarray RHS word");
                  bits_equal(parent, two_bits);
                  seen |= 4096u;
                  continue;
                case 54:
                  expect(vpi_get(vpiType, lhs) == vpiOperation &&
                         vpi_get(vpiOpType, lhs) == vpiConcatOp,
                         "concat alias operand");
                  expect(rhs == lookup(top, "cat_rhs"), "concat RHS");
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  seen |= 16384u;
                  continue;
                case 59:
                  expect(vpi_get(vpiType, lhs) == vpiOperation &&
                         vpi_get(vpiOpType, lhs) == 75,
                         "pattern alias operand");
                  expect(rhs == lookup(top, "pat_rhs"), "pattern RHS");
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  seen |= 32768u;
                  continue;
                case 65:
                  expect(rhs == lookup(top, "member_rhs"), "member RHS");
                  bits_equal(lhs, two_bits);
                  bits_equal(rhs, two_bits);
                  seen |= 8192u;
                  continue;
                default:
                  expect(0, "unexpected alias source line");
                  continue;
            }
            bits_equal(lhs, two_bits);
            bits_equal(rhs, two_bits);
      }
      expect(count == 16 && seen == 65535, "exact selected alias objects");

      for (unsigned i = 0; i < 2; ++i) {
            char path[64];
            vpiHandle gen, gen_stmt, gen_lhs, gen_rhs;
            snprintf(path, sizeof path, "top.g[%u]", i);
            gen = lookup(top, path);
            if (!gen) continue;
            it = vpi_iterate(vpiAliasStmt, gen);
            gen_stmt = it ? vpi_scan(it) : 0;
            expect(gen_stmt != 0, "generate alias");
            if (!gen_stmt) continue;
            check_location(gen_stmt, gen, 74);
            gen_lhs = vpi_handle(vpiLhs, gen_stmt);
            gen_rhs = vpi_handle(vpiRhs, gen_stmt);
            snprintf(path, sizeof path, "top.g[%u].gx", i);
            expect(gen_lhs == vpi_handle_by_index(lookup(0, path), 0),
                   "generate selected lhs");
            snprintf(path, sizeof path, "top.g[%u].gy", i);
            expect(gen_rhs == vpi_handle_by_index(lookup(0, path), 1),
                   "generate selected rhs");
            bits_equal(gen_rhs, i ? chain_bit : simple_bit);
            expect(!vpi_scan(it), "one alias in generate scope");
      }

      {
            vpiHandle empty = lookup(top, "no_alias");
            if (empty) expect(!vpi_iterate(vpiAliasStmt, empty),
                              "alias-free instance");
      }

      {
            unsigned prims = 0;
            it = vpi_iterate(vpiPrimitive, top);
            while (it && (parent = vpi_scan(it))) {
                  const char *name = vpi_get_str(vpiName, parent);
                  expect(name && !strcmp(name, "unit_switch") &&
                         vpi_get(vpiPrimType, parent) == vpiTranPrim,
                         "only the source tran is a primitive");
                  ++prims;
            }
            expect(prims == 1, "one source tran");
      }

done:
      if (phase) {
            if (!failures) vpi_printf("issue4356 PASSED\n");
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
