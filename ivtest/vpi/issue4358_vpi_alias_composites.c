/* IEEE 1800-2017 37.74 / 1800-2023 37.76: composite alias operands. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

#define IEEE_vpiAssignmentPatternOp 75
#define IEEE_vpiDecompile 54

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

static unsigned collect_operands(vpiHandle op, vpiHandle out[8])
{
      unsigned count = 0;
      vpiHandle it = vpi_iterate(vpiOperand, op), item;
      while (it && (item = vpi_scan(it))) {
            if (count < 8) out[count] = item;
            ++count;
      }
      return count;
}

static void check_part(vpiHandle h, vpiHandle parent, int left, int right)
{
      expect(vpi_get(vpiType, h) == vpiPartSelect, "part-select type");
      expect(parent && vpi_handle(vpiParent, h) == parent, "part-select parent");
      expect(vpi_get(vpiConstantSelect, h) == 1, "constant part select");
      expect(integer(vpi_handle(vpiLeftRange, h)) == left, "left bound");
      expect(integer(vpi_handle(vpiRightRange, h)) == right, "right bound");
      expect(vpi_get(vpiSize, h) == abs(left - right) + 1, "part width");
}

static void check_operation(vpiHandle op, int op_type, int width,
                            const char *what)
{
      expect(vpi_get(vpiType, op) == vpiOperation, what);
      expect(vpi_get(vpiOpType, op) == op_type, "operation kind");
      expect(vpi_get(vpiSize, op) == width, "operation width");
      expect(vpi_get(vpiSigned, op) == 0, "operation signedness");
}

static void decompile_equal(vpiHandle op, const char *want, const char *what)
{
      const char *text = vpi_get_str(IEEE_vpiDecompile, op);
      expect(text && !strcmp(text, want), what);
}

static void check_stmt(vpiHandle stmt, vpiHandle scope, int line)
{
      const char *file = vpi_get_str(vpiFile, stmt);
      const char *name = "issue4358_vpi_alias_composites.sv";
      size_t len = file ? strlen(file) : 0;
      size_t name_len = strlen(name);
      expect(vpi_get(vpiType, stmt) == vpiAliasStmt, "object type");
      expect(vpi_handle(vpiScope, stmt) == scope, "declaring scope");
      expect(len >= name_len && !strcmp(file + len - name_len, name),
             "source file");
      expect(vpi_get(vpiLineNo, stmt) == line, "source line");
}

static PLI_INT32 inspect(PLI_BYTE8 *unused)
{
      vpiHandle call = vpi_handle(vpiSysTfCall, 0);
      vpiHandle args = vpi_iterate(vpiArgument, call);
      vpiHandle phase_arg = args ? vpi_scan(args) : 0;
      int phase = integer(phase_arg);
      const char *byte_bits = phase ? "0101111000001111" : "1010000111000011";
      const char *word_bits = phase ? "0000111101011110" : "1100001110100001";
      const char *nested_bits = phase ? "0110" : "1001";
      const char *pattern_bits = phase ? "1001" : "0110";
      const char *chain_bits = phase ? "01" : "10";
      const char *n0_bits = phase ? "0" : "1", *n1_bits = phase ? "1" : "0";
      const char *n2_bits = n1_bits, *n3_bits = n0_bits;
      const char *p0_bits = phase ? "1" : "0", *p1_bits = phase ? "0" : "1";
      const char *p2_bits = p1_bits, *p3_bits = p0_bits;
      const char *hi_bits = phase ? "0" : "1", *lo_bits = phase ? "1" : "0";
      vpiHandle top = lookup(0, "top");
      vpiHandle stmt, it, lhs, rhs;
      vpiHandle byte_rhs = lookup(top, "byte_rhs");
      vpiHandle word = lookup(top, "word");
      vpiHandle nested_rhs = lookup(top, "nested_rhs");
      vpiHandle pattern_rhs = lookup(top, "pattern_rhs");
      int total = 0, chain_stmts = 0;
      unsigned seen = 0;
      vpiHandle chain_rhs_a = 0, chain_rhs_b = 0;
      vpiHandle chain_lhs0 = 0, chain_lhs1 = 0;
      (void)unused;

      if (phase_arg) expect(!vpi_scan(args), "one probe argument");
      if (!top) goto done;

      it = vpi_iterate(vpiAliasStmt, top);
      while (it && (stmt = vpi_scan(it))) {
            int line = vpi_get(vpiLineNo, stmt);
            ++total;
            lhs = vpi_handle(vpiLhs, stmt);
            rhs = vpi_handle(vpiRhs, stmt);
            check_stmt(stmt, top, line);
            if (!lhs || !rhs) continue;
            switch (line) {
                case 5: {
                  vpiHandle ops[8];
                  unsigned n = collect_operands(lhs, ops);
                  check_operation(lhs, vpiConcatOp, 16, "byte-swap operation");
                  decompile_equal(lhs, "{word[7:0], word[15:8]}",
                                  "byte-swap decompilation");
                  expect(n == 2, "byte-swap arity");
                  if (n == 2) {
                        check_part(ops[0], word, 7, 0);
                        check_part(ops[1], word, 15, 8);
                  }
                  expect(rhs == byte_rhs, "byte-swap RHS");
                  expect(seen == 0, "duplicate byte-swap alias");
                  seen |= 1u;
                  bits_equal(lhs, byte_bits);
                  bits_equal(rhs, byte_bits);
                  bits_equal(word, word_bits);
                  continue;
                }
                case 11: {
                  vpiHandle ops[8], inner[8];
                  unsigned n = collect_operands(lhs, ops);
                  check_operation(lhs, vpiConcatOp, 4, "nested operation");
                  decompile_equal(lhs, "{n0, {n1, n2}, n3}",
                                  "nested decompilation");
                  expect(n == 3, "nested arity");
                  if (n == 3) {
                        expect(ops[0] == lookup(top, "n0"),
                               "nested first operand identity");
                        check_operation(ops[1], vpiConcatOp, 2, "inner operation");
                        decompile_equal(ops[1], "{n1, n2}",
                                        "inner decompilation");
                        expect(ops[2] == lookup(top, "n3"),
                               "nested last operand identity");
                        expect(collect_operands(ops[1], inner) == 2,
                               "inner arity");
                        expect(inner[0] == lookup(top, "n1"),
                               "inner first operand identity");
                        expect(inner[1] == lookup(top, "n2"),
                               "inner second operand identity");
                  }
                  expect(rhs == nested_rhs, "nested RHS");
                  expect(seen == 1, "duplicate nested alias");
                  seen |= 2u;
                  bits_equal(lhs, nested_bits);
                  bits_equal(rhs, nested_bits);
                  bits_equal(lookup(top, "n0"), n0_bits);
                  bits_equal(lookup(top, "n1"), n1_bits);
                  bits_equal(lookup(top, "n2"), n2_bits);
                  bits_equal(lookup(top, "n3"), n3_bits);
                  continue;
                }
                case 17: {
                  vpiHandle ops[8];
                  unsigned n = collect_operands(lhs, ops);
                  check_operation(lhs, IEEE_vpiAssignmentPatternOp, 4,
                                  "pattern operation");
                  decompile_equal(lhs, "'{p0, p1, p2, p3}",
                                  "pattern decompilation");
                  expect(n == 4, "pattern arity");
                  if (n == 4) {
                        expect(ops[0] == lookup(top, "p0"),
                               "pattern first operand identity");
                        expect(ops[1] == lookup(top, "p1"),
                               "pattern second operand identity");
                        expect(ops[2] == lookup(top, "p2"),
                               "pattern third operand identity");
                        expect(ops[3] == lookup(top, "p3"),
                               "pattern fourth operand identity");
                  }
                  expect(rhs == pattern_rhs, "pattern RHS");
                  expect(seen == 3, "duplicate pattern alias");
                  seen |= 4u;
                  bits_equal(lhs, pattern_bits);
                  bits_equal(rhs, pattern_bits);
                  bits_equal(lookup(top, "p0"), p0_bits);
                  bits_equal(lookup(top, "p1"), p1_bits);
                  bits_equal(lookup(top, "p2"), p2_bits);
                  bits_equal(lookup(top, "p3"), p3_bits);
                  continue;
                }
                case 23: {
                  vpiHandle chain0 = lookup(top, "chain0");
                  vpiHandle chain1 = lookup(top, "chain1");
                  ++chain_stmts;
                  if (chain_stmts == 1) {
                        chain_rhs_a = rhs;
                        chain_lhs0 = lhs;
                  } else {
                        chain_rhs_b = rhs;
                        chain_lhs1 = lhs;
                  }
                  expect(lhs == chain0 || lhs == chain1,
                         "chain LHS identity");
                  seen |= 8u;
                  continue;
                }
                default:
                  expect(0, "unexpected alias source line");
                  continue;
            }
      }

      expect(total == 5, "exact alias object count");
      expect(chain_stmts == 2, "chain statement count");
      expect((seen & 8u) != 0 && chain_lhs0 && chain_lhs1 &&
             chain_lhs0 != chain_lhs1, "chain endpoint identities");
      if (chain_lhs0 && chain_lhs1) {
            vpiHandle chain0 = lookup(top, "chain0");
            vpiHandle chain1 = lookup(top, "chain1");
            expect((chain_lhs0 == chain0 && chain_lhs1 == chain1) ||
                   (chain_lhs0 == chain1 && chain_lhs1 == chain0),
                   "chain LHS handle identities");
      }
      expect(chain_rhs_a && chain_rhs_a == chain_rhs_b,
             "shared composite RHS handle");
      if (chain_rhs_a) {
            vpiHandle ops[8];
            vpiHandle hi = lookup(top, "chain_hi");
            vpiHandle lo = lookup(top, "chain_lo");
            unsigned n = collect_operands(chain_rhs_a, ops);
            check_operation(chain_rhs_a, vpiConcatOp, 2, "chain RHS operation");
            decompile_equal(chain_rhs_a, "{chain_hi, chain_lo}",
                            "chain RHS decompilation");
            expect(n == 2, "chain RHS arity");
            if (n == 2) {
                  expect(ops[0] == hi, "chain RHS first identity");
                  expect(ops[1] == lo, "chain RHS second identity");
            }
            bits_equal(chain_rhs_a, chain_bits);
            bits_equal(hi, hi_bits);
            bits_equal(lo, lo_bits);
      }
      if (chain_lhs0) bits_equal(chain_lhs0, chain_bits);
      if (chain_lhs1) bits_equal(chain_lhs1, chain_bits);

done:
      if (phase) {
            if (!failures) vpi_printf("issue4358 PASSED\n");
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
