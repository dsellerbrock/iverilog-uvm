/* Issue #3858: source wait conditions must keep their original typed
   expression and expose literals, parameters, unary, binary and ternary
   conditions through VPI, including constant waits. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failed;
static vpiHandle saved_vec, saved_and, saved_unary, saved_ternary;
static vpiHandle saved_param, saved_true, saved_four, saved_false;

static void fail(const char *name, const char *message)
{
      vpi_printf("FAIL %s: %s\n", name, message);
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

static int has_bits(vpiHandle expr, int type, const char *bits)
{
      s_vpi_value value;
      if (!expr || vpi_get(vpiType, expr) != type
          || vpi_get(vpiSize, expr) != (int)strlen(bits))
            return 0;
      value.format = vpiBinStrVal;
      vpi_get_value(expr, &value);
      return value.value.str && !strcmp(value.value.str, bits);
}

static int has_const_int(vpiHandle expr, int expected, int size)
{
      s_vpi_value value;
      if (!expr || vpi_get(vpiType, expr) != vpiConstant
          || vpi_get(vpiSize, expr) != size)
            return 0;
      value.format = vpiIntVal;
      vpi_get_value(expr, &value);
      return value.value.integer == expected;
}

static int check_op2(vpiHandle expr, int op, vpiHandle left, vpiHandle right)
{
      vpiHandle iter, first, second;
      if (!expr || vpi_get(vpiType, expr) != vpiOperation
          || vpi_get(vpiOpType, expr) != op || vpi_get(vpiSize, expr) != 1)
            return 0;
      iter = vpi_iterate(vpiOperand, expr);
      if (!iter) return 0;
      first = vpi_scan(iter);
      second = vpi_scan(iter);
      if (vpi_scan(iter)) {
            vpi_free_object(iter);
            return 0;
      }
      return first == left && second == right;
}

static int check_op1(vpiHandle expr, int op, vpiHandle operand)
{
      vpiHandle iter, first;
      if (!expr || vpi_get(vpiType, expr) != vpiOperation
          || vpi_get(vpiOpType, expr) != op || vpi_get(vpiSize, expr) != 1)
            return 0;
      iter = vpi_iterate(vpiOperand, expr);
      if (!iter) return 0;
      first = vpi_scan(iter);
      if (vpi_scan(iter)) {
            vpi_free_object(iter);
            return 0;
      }
      return first == operand;
}

static int check_op3(vpiHandle expr, int op, vpiHandle first_operand,
                     vpiHandle second_operand, vpiHandle third_operand)
{
      vpiHandle iter, first, second, third;
      if (!expr || vpi_get(vpiType, expr) != vpiOperation
          || vpi_get(vpiOpType, expr) != op || vpi_get(vpiSize, expr) != 1)
            return 0;
      iter = vpi_iterate(vpiOperand, expr);
      if (!iter) return 0;
      first = vpi_scan(iter);
      second = vpi_scan(iter);
      third = vpi_scan(iter);
      if (vpi_scan(iter)) {
            vpi_free_object(iter);
            return 0;
      }
      return first == first_operand && second == second_operand
             && third == third_operand;
}

static void check_metadata(void)
{
      vpiHandle vec = vpi_handle_by_name((PLI_BYTE8*)"top.vec", 0);
      vpiHandle a = vpi_handle_by_name((PLI_BYTE8*)"top.a", 0);
      vpiHandle b = vpi_handle_by_name((PLI_BYTE8*)"top.b", 0);
      vpiHandle sel = vpi_handle_by_name((PLI_BYTE8*)"top.sel", 0);

      if (condition_of("top.wait_vec") != vec
          || !has_bits(vec, vpiReg, "0000"))
            fail("wait_vec", "condition is not the original four-state vec");

      if (!check_op2(condition_of("top.wait_and"), vpiLogAndOp, a, b))
            fail("wait_and", "condition is not a && b");
      if (!check_op1(condition_of("top.wait_unary"), vpiNotOp, a))
            fail("wait_unary", "condition is not !a");
      if (!check_op3(condition_of("top.wait_ternary"), vpiConditionOp,
                     sel, a, b))
            fail("wait_ternary", "condition is not sel ? a : b");

      if (!has_bits(condition_of("top.wait_param"), vpiParameter, "0011"))
            fail("wait_param", "condition lost parameter P");
      if (!has_const_int(condition_of("top.wait_true"), 1, 32))
            fail("wait_true", "condition lost literal 1");
      if (!has_bits(condition_of("top.wait_four"), vpiConstant, "10xz"))
            fail("wait_four", "condition lost four-state literal");
      if (!has_const_int(condition_of("top.wait_false"), 0, 32))
            fail("wait_false", "condition lost literal 0");

      saved_vec = condition_of("top.wait_vec");
      saved_and = condition_of("top.wait_and");
      saved_unary = condition_of("top.wait_unary");
      saved_ternary = condition_of("top.wait_ternary");
      saved_param = condition_of("top.wait_param");
      saved_true = condition_of("top.wait_true");
      saved_four = condition_of("top.wait_four");
      saved_false = condition_of("top.wait_false");
}

static void check_values(int phase)
{
      vpiHandle vec = vpi_handle_by_name((PLI_BYTE8*)"top.vec", 0);
      vpiHandle a = vpi_handle_by_name((PLI_BYTE8*)"top.a", 0);
      vpiHandle b = vpi_handle_by_name((PLI_BYTE8*)"top.b", 0);
      vpiHandle sel = vpi_handle_by_name((PLI_BYTE8*)"top.sel", 0);
      const char *vec_bits = phase ? "1010" : "0000";
      const char *and_bits = phase ? "1" : "0";
      const char *unary_bits = "0";
      const char *ternary_bits = "1";

      if (condition_of("top.wait_vec") != vec
          || condition_of("top.wait_vec") != saved_vec
          || !has_bits(saved_vec, vpiReg, vec_bits))
            fail("wait_vec", "condition value or identity changed");
      if (!check_op2(condition_of("top.wait_and"), vpiLogAndOp, a, b)
          || condition_of("top.wait_and") != saved_and
          || !has_bits(saved_and, vpiOperation, and_bits))
            fail("wait_and", "compound condition value is stale");
      if (!check_op1(condition_of("top.wait_unary"), vpiNotOp, a)
          || condition_of("top.wait_unary") != saved_unary
          || !has_bits(saved_unary, vpiOperation, unary_bits))
            fail("wait_unary", "unary condition value is stale");
      if (!check_op3(condition_of("top.wait_ternary"), vpiConditionOp,
                     sel, a, b)
          || condition_of("top.wait_ternary") != saved_ternary
          || !has_bits(saved_ternary, vpiOperation, ternary_bits))
            fail("wait_ternary", "ternary condition value is stale");
      if (phase && !has_bits(sel, vpiReg, "0"))
            fail("wait_ternary", "selector did not change to zero");

      if (condition_of("top.wait_param") != saved_param
          || !has_bits(saved_param, vpiParameter, "0011"))
            fail("wait_param", "parameter condition changed");
      if (condition_of("top.wait_true") != saved_true
          || !has_const_int(saved_true, 1, 32))
            fail("wait_true", "literal 1 condition changed");
      if (condition_of("top.wait_four") != saved_four
          || !has_bits(saved_four, vpiConstant, "10xz"))
            fail("wait_four", "four-state literal condition changed");
      if (condition_of("top.wait_false") != saved_false
          || !has_const_int(saved_false, 0, 32))
            fail("wait_false", "literal 0 condition changed");
}

static PLI_INT32 check_before(PLI_BYTE8 *user)
{
      (void)user;
      check_metadata();
      check_values(0);
      if (failed) {
            vpi_printf("issue3858 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static PLI_INT32 check_after(PLI_BYTE8 *user)
{
      (void)user;
      check_values(1);
      if (failed) {
            vpi_printf("issue3858 FAILED\n");
            vpi_control(vpiFinish, 0);
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$issue3858_check_before";
      d.calltf = check_before;
      vpi_register_systf(&d);
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$issue3858_check_after";
      d.calltf = check_after;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
