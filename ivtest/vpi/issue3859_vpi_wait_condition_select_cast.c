/* Issue #3859: source wait conditions expose variable packed selects,
   indexed part selects, array-word selects and explicit casts through VPI. */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

static int failed;
static vpiHandle saved_varbit, saved_pos, saved_neg, saved_nzbit;
static vpiHandle saved_ascbit, saved_ascpos, saved_arrword;
static vpiHandle saved_cast, saved_compound;

static void fail(const char *what, const char *message)
{
      vpi_printf("FAIL %s: %s\n", what, message);
      failed = 1;
}

static vpiHandle wait_of(const char *name)
{
      vpiHandle task, stmt, body;
      task = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      stmt = task ? vpi_handle(vpiStmt, task) : 0;
      if (!stmt || vpi_get(vpiType, stmt) != vpiWait) {
            fail(name, "missing source vpiWait root");
            return 0;
      }
      body = vpi_handle(vpiStmt, stmt);
      if (!body || vpi_get(vpiType, body) != vpiAssignment
          || vpi_handle(vpiParent, body) != stmt)
            fail(name, "missing source assignment body");
      return stmt;
}

static vpiHandle condition_of(const char *name)
{
      vpiHandle stmt = wait_of(name);
      vpiHandle cond = stmt ? vpi_handle(vpiCondition, stmt) : 0;
      if (!cond)
            fail(name, "missing vpiCondition");
      return cond;
}

static int has_bits(vpiHandle expr, const char *bits)
{
      s_vpi_value value;
      if (!expr || vpi_get(vpiSize, expr) != (int)strlen(bits))
            return 0;
      value.format = vpiBinStrVal;
      vpi_get_value(expr, &value);
      return value.format == vpiBinStrVal && value.value.str
             && !strcmp(value.value.str, bits);
}

static int expect_bits(vpiHandle expr, const char *bits, const char *what)
{
      if (!has_bits(expr, bits)) {
            char message[160];
            s_vpi_value value;
            value.format = vpiBinStrVal;
            if (expr)
                  vpi_get_value(expr, &value);
            snprintf(message, sizeof message, "expected %s, got %s", bits,
                     expr && value.value.str ? value.value.str : "<null>");
            fail(what, message);
            return 0;
      }
      return 1;
}

static int int_value(vpiHandle expr)
{
      s_vpi_value value;
      if (!expr)
            return -9999;
      value.format = vpiIntVal;
      vpi_get_value(expr, &value);
      return value.format == vpiIntVal ? value.value.integer : -9999;
}

static void expect_int(vpiHandle expr, int expected, const char *what)
{
      int actual = int_value(expr);
      if (actual != expected) {
            char message[128];
            snprintf(message, sizeof message, "expected %d, got %d",
                     expected, actual);
            fail(what, message);
      }
}

static void expect_name(vpiHandle handle, const char *expected,
                        const char *what)
{
      const char *actual = handle ? vpi_get_str(vpiName, handle) : 0;
      if (!actual || strcmp(actual, expected)) {
            char message[128];
            snprintf(message, sizeof message, "expected name %s, got %s",
                     expected, actual ? actual : "<null>");
            fail(what, message);
      }
}

static void expect_decompile(vpiHandle expr, const char *expected,
                             const char *what)
{
      const char *actual = expr ? vpi_get_str(vpiDecompile, expr) : 0;
      if (!actual || strcmp(actual, expected)) {
            char message[160];
            snprintf(message, sizeof message, "expected %s, got %s",
                     expected, actual ? actual : "<null>");
            fail(what, message);
      }
}

static vpiHandle expect_parent(vpiHandle expr, const char *name,
                               const char *what)
{
      vpiHandle parent = expr ? vpi_handle(vpiParent, expr) : 0;
      if (!parent) {
            fail(what, "missing vpiParent");
            return 0;
      }
      expect_name(parent, name, what);
      return parent;
}

static vpiHandle expect_index(vpiHandle expr, int expected, const char *what)
{
      vpiHandle index = expr ? vpi_handle(vpiIndex, expr) : 0;
      if (!index) {
            fail(what, "missing vpiIndex handle");
            return 0;
      }
      expect_name(index, "idx", what);
      expect_int(index, expected, what);
      return index;
}

static void check_bit_select(vpiHandle expr, const char *parent_name,
                             int expected_index, const char *bits,
                             const char *decompile, const char *what)
{
      if (!expr || vpi_get(vpiType, expr) != vpiBitSelect
          || vpi_get(vpiSize, expr) != 1)
            fail(what, "not a one-bit vpiBitSelect");
      expect_parent(expr, parent_name, what);
      expect_index(expr, expected_index, what);
      expect_bits(expr, bits, what);
      expect_decompile(expr, decompile, what);
}

static void check_indexed_select(vpiHandle expr, const char *parent_name,
                                 int expected_base, int direction,
                                 const char *bits, const char *decompile,
                                 const char *what)
{
      vpiHandle base, width;
      if (!expr || vpi_get(vpiType, expr) != vpiIndexedPartSelect
          || vpi_get(vpiSize, expr) != 3)
            fail(what, "not a three-bit vpiIndexedPartSelect");
      if (vpi_get(vpiIndexedPartSelectType, expr) != direction)
            fail(what, "wrong indexed part-select direction");
      expect_parent(expr, parent_name, what);
      base = expr ? vpi_handle(vpiBaseExpr, expr) : 0;
      if (!base)
            fail(what, "missing vpiBaseExpr handle");
      else {
            expect_name(base, "idx", what);
            expect_int(base, expected_base, what);
      }
      width = expr ? vpi_handle(vpiWidthExpr, expr) : 0;
      if (!width || vpi_get(vpiType, width) != vpiConstant)
            fail(what, "missing constant vpiWidthExpr");
      expect_int(width, 3, what);
      expect_bits(expr, bits, what);
      expect_decompile(expr, decompile, what);
}

static void check_cast(vpiHandle expr, const char *bits, const char *what)
{
      vpiHandle iter, operand, bus;
      vpiHandle typespec;
      if (!expr || vpi_get(vpiType, expr) != vpiOperation
          || vpi_get(vpiOpType, expr) != vpiCastOp
          || vpi_get(vpiSize, expr) != 32
          || vpi_get(vpiSigned, expr) != 1)
            fail(what, "not a 32-bit signed vpiCastOp");
      expect_decompile(expr, "int'(bus)", what);
      bus = vpi_handle_by_name((PLI_BYTE8*)"top.bus", 0);
      iter = expr ? vpi_iterate(vpiOperand, expr) : 0;
      operand = iter ? vpi_scan(iter) : 0;
      if (!operand || operand != bus)
            fail(what, "cast operand is not bus");
      else if (vpi_scan(iter)) {
            fail(what, "cast has an extra operand");
            vpi_free_object(iter);
      }
      typespec = expr ? vpi_handle(vpiTypespec, expr) : 0;
      if (!typespec || vpi_get(vpiType, typespec) != vpiIntTypespec
          || vpi_get(vpiSize, typespec) != 32
          || vpi_get(vpiSigned, typespec) != 1)
            fail(what, "cast has no vpiIntTypespec");
      expect_bits(expr, bits, what);
}

static void check_metadata(void)
{
      vpiHandle cond;

      cond = condition_of("top.wait_varbit");
      saved_varbit = cond;
      check_bit_select(cond, "bus", 3, "0", "bus[idx]", "wait_varbit");

      cond = condition_of("top.wait_pos");
      saved_pos = cond;
      check_indexed_select(cond, "bus", 3, vpiPosIndexed, "000",
                           "bus[idx +: 3]", "wait_pos");

      cond = condition_of("top.wait_neg");
      saved_neg = cond;
      check_indexed_select(cond, "bus", 3, vpiNegIndexed, "000",
                           "bus[idx -: 3]", "wait_neg");

      cond = condition_of("top.wait_nzbit");
      saved_nzbit = cond;
      check_bit_select(cond, "nz", 3, "0", "nz[idx]", "wait_nzbit");

      cond = condition_of("top.wait_ascbit");
      saved_ascbit = cond;
      check_bit_select(cond, "asc", 3, "0", "asc[idx]", "wait_ascbit");

      cond = condition_of("top.wait_ascpos");
      saved_ascpos = cond;
      check_indexed_select(cond, "asc", 3, vpiPosIndexed, "000",
                           "asc[idx +: 3]", "wait_ascpos");

      cond = condition_of("top.wait_arrword");
      saved_arrword = cond;
      expect_name(cond, "mem[3]", "wait_arrword");
      expect_parent(cond, "mem", "wait_arrword");
      expect_index(cond, 3, "wait_arrword");
      expect_bits(cond, "0000", "wait_arrword");

      cond = condition_of("top.wait_cast");
      saved_cast = cond;
      check_cast(cond, "00000000000000000000000000000000", "wait_cast");

      cond = condition_of("top.wait_cast_compound");
      saved_compound = cond;
      if (!cond || vpi_get(vpiType, cond) != vpiOperation
          || vpi_get(vpiOpType, cond) != vpiNeqOp
          || vpi_get(vpiSize, cond) != 1)
            fail("wait_cast_compound", "condition is not int'(bus) != 0");
      expect_decompile(cond, "int'(bus) != 0", "wait_cast_compound");
      {
            vpiHandle iter = vpi_iterate(vpiOperand, cond);
            vpiHandle left = iter ? vpi_scan(iter) : 0;
            vpiHandle right = iter ? vpi_scan(iter) : 0;
            if (!left || !right)
                  fail("wait_cast_compound", "wrong compound operands");
            else if (vpi_scan(iter)) {
                  fail("wait_cast_compound", "extra compound operand");
                  vpi_free_object(iter);
            }
            check_cast(left, "00000000000000000000000000000000",
                       "wait_cast_compound left");
            if (!right || vpi_get(vpiType, right) != vpiConstant
                || int_value(right) != 0)
                  fail("wait_cast_compound", "right operand is not zero");
      }
      expect_bits(cond, "0", "wait_cast_compound");
}

static void check_phase(int phase)
{
      vpiHandle cond;

      cond = condition_of("top.wait_varbit");
      if (cond != saved_varbit) fail("wait_varbit", "condition identity changed");
      if (phase == 1)
            check_bit_select(cond, "bus", 4, "1", "bus[idx]", "wait_varbit");
      else if (phase == 2)
            check_bit_select(cond, "bus", 9, "x", "bus[idx]", "wait_varbit");

      cond = condition_of("top.wait_pos");
      if (cond != saved_pos) fail("wait_pos", "condition identity changed");
      if (phase == 1)
            check_indexed_select(cond, "bus", 4, vpiPosIndexed, "011",
                                 "bus[idx +: 3]", "wait_pos");
      else if (phase == 2)
            check_indexed_select(cond, "bus", 9, vpiPosIndexed, "xxx",
                                 "bus[idx +: 3]", "wait_pos");

      cond = condition_of("top.wait_neg");
      if (cond != saved_neg) fail("wait_neg", "condition identity changed");
      if (phase == 1)
            check_indexed_select(cond, "bus", 4, vpiNegIndexed, "101",
                                 "bus[idx -: 3]", "wait_neg");
      else if (phase == 2)
            check_indexed_select(cond, "bus", 9, vpiNegIndexed, "xx1",
                                 "bus[idx -: 3]", "wait_neg");

      cond = condition_of("top.wait_nzbit");
      if (cond != saved_nzbit) fail("wait_nzbit", "condition identity changed");
      if (phase == 1)
            check_bit_select(cond, "nz", 4, "1", "nz[idx]", "wait_nzbit");
      else if (phase == 2)
            check_bit_select(cond, "nz", 9, "x", "nz[idx]", "wait_nzbit");

      cond = condition_of("top.wait_ascbit");
      if (cond != saved_ascbit)
            fail("wait_ascbit", "condition identity changed");
      if (phase == 1)
            check_bit_select(cond, "asc", 4, "1", "asc[idx]", "wait_ascbit");
      else if (phase == 2)
            check_bit_select(cond, "asc", 9, "x", "asc[idx]", "wait_ascbit");

      cond = condition_of("top.wait_ascpos");
      if (cond != saved_ascpos)
            fail("wait_ascpos", "condition identity changed");
      if (phase == 1)
            check_indexed_select(cond, "asc", 4, vpiPosIndexed, "110",
                                 "asc[idx +: 3]", "wait_ascpos");
      else if (phase == 2)
            check_indexed_select(cond, "asc", 9, vpiPosIndexed, "xxx",
                                 "asc[idx +: 3]", "wait_ascpos");

      cond = condition_of("top.wait_arrword");
      if (cond != saved_arrword)
            fail("wait_arrword", "condition identity changed");
      if (phase == 1) {
            expect_name(cond, "mem[4]", "wait_arrword");
            expect_parent(cond, "mem", "wait_arrword");
            expect_index(cond, 4, "wait_arrword");
            expect_bits(cond, "1011", "wait_arrword");
      } else if (phase == 2) {
            expect_index(cond, 9, "wait_arrword");
            expect_bits(cond, "xxxx", "wait_arrword");
      }

      cond = condition_of("top.wait_cast");
      if (cond != saved_cast) fail("wait_cast", "condition identity changed");
      if (phase == 1)
            check_cast(cond, "00000000000000000000000010110110", "wait_cast");
      else if (phase == 2)
            check_cast(cond, "00000000000000000000000011111111", "wait_cast");

      cond = condition_of("top.wait_cast_compound");
      if (cond != saved_compound)
            fail("wait_cast_compound", "condition identity changed");
      if (phase == 1) {
            vpiHandle iter = vpi_iterate(vpiOperand, cond);
            vpiHandle left = iter ? vpi_scan(iter) : 0;
            vpiHandle right = iter ? vpi_scan(iter) : 0;
            if (iter && vpi_scan(iter))
                  vpi_free_object(iter);
            (void)right;
            check_cast(left, "00000000000000000000000010110110",
                       "wait_cast_compound left");
            expect_bits(cond, "1", "wait_cast_compound");
      } else if (phase == 2) {
            expect_bits(cond, "1", "wait_cast_compound");
      }
}

static PLI_INT32 check_before(PLI_BYTE8 *user)
{
      (void)user;
      check_metadata();
      if (failed) {
            vpi_printf("issue3859 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_after(PLI_BYTE8 *user)
{
      (void)user;
      check_phase(1);
      if (failed) {
            vpi_printf("issue3859 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_oob(PLI_BYTE8 *user)
{
      (void)user;
      check_phase(2);
      if (failed) {
            vpi_printf("issue3859 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$issue3859_check_before";
      d.calltf = check_before;
      vpi_register_systf(&d);
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$issue3859_check_after";
      d.calltf = check_after;
      vpi_register_systf(&d);
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$issue3859_check_oob";
      d.calltf = check_oob;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
