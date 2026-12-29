/* Probe explicit unpacked struct member defaults through vpiExpr
   (IEEE 1800-2017 37.23 detail 7, IEEE 1800-2023 37.25 detail 7). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiAssignmentPatternOp
#define vpiAssignmentPatternOp 75
#endif
#ifndef vpiBinaryConst
#define vpiBinaryConst 2
#endif
#ifndef vpiRealConst
#define vpiRealConst 3
#endif
#ifndef vpiStringConst
#define vpiStringConst 4
#endif
#ifndef vpiNullConst
#define vpiNullConst 6
#endif

static unsigned failures;
static unsigned checks;
static vpiHandle saved_u8_ts;
static vpiHandle saved_u16_ts;
static vpiHandle saved_u8_val;
static vpiHandle saved_u16_val;
static vpiHandle saved_u8_four;
static vpiHandle saved_u8_arr;
static vpiHandle saved_u16_arr;

static void expect(int condition, const char *what)
{
      checks += 1;
      if (!condition) {
            vpi_printf("FAIL: %s\n", what);
            failures += 1;
      }
}

static vpiHandle lookup(const char *name)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      expect(h != 0, name);
      return h;
}

static vpiHandle member_named(vpiHandle ts, const char *name)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, ts);
      vpiHandle m;
      while (it && (m = vpi_scan(it))) {
            const char *n = vpi_get_str(vpiName, m);
            if (n && strcmp(n, name) == 0) {
                  vpi_free_object(it);
                  return m;
            }
      }
      return 0;
}

static vpiHandle member_expr(vpiHandle member)
{
      return member ? vpi_handle(vpiExpr, member) : 0;
}

static int int_value(vpiHandle h)
{
      s_vpi_value value;
      if (!h) return -1;
      value.format = vpiIntVal;
      vpi_get_value(h, &value);
      return value.value.integer;
}

static void check_bin(vpiHandle expr, unsigned width, const char *want,
                      const char *what)
{
      s_vpi_value value;
      char label[128];
      snprintf(label, sizeof label, "%s type", what);
      expect(expr && vpi_get(vpiType, expr) == vpiConstant &&
             vpi_get(vpiConstType, expr) == vpiBinaryConst, label);
      snprintf(label, sizeof label, "%s width", what);
      expect(expr && vpi_get(vpiSize, expr) == (int)width, label);
      if (!expr) return;
      value.format = vpiBinStrVal;
      vpi_get_value(expr, &value);
      snprintf(label, sizeof label, "%s value", what);
      expect(value.value.str && strcmp(value.value.str, want) == 0, label);
}

static void check_array_pattern(vpiHandle expr, const char *what)
{
      char label[256];
      vpiHandle it;
      vpiHandle operands[4] = { 0, 0, 0, 0 };
      unsigned count = 0;
      snprintf(label, sizeof label, "%s operation", what);
      expect(expr && vpi_get(vpiType, expr) == vpiOperation, label);
      snprintf(label, sizeof label, "%s pattern op", what);
      expect(expr && vpi_get(vpiOpType, expr) == vpiAssignmentPatternOp,
             label);
      it = expr ? vpi_iterate(vpiOperand, expr) : 0;
      while (it && count < 4 && (operands[count] = vpi_scan(it)))
            count += 1;
      snprintf(label, sizeof label, "%s three operands", what);
      expect(count == 3, label);
      snprintf(label, sizeof label, "%s first item", what);
      expect(int_value(operands[0]) == 11, label);
      snprintf(label, sizeof label, "%s second item", what);
      expect(int_value(operands[1]) == 22, label);
      snprintf(label, sizeof label, "%s third item", what);
      expect(int_value(operands[2]) == 33, label);
}

static void check_instance(const char *base, unsigned width,
                           const char *val_bits, int first_call)
{
      char path[96];
      char label[128];
      vpiHandle sig, ts, val, four, arr, plain, rv, msg, expr;
      s_vpi_value value;

      snprintf(path, sizeof path, "%s.r", base);
      sig = lookup(path);
      ts = sig ? vpi_handle(vpiTypespec, sig) : 0;
      snprintf(label, sizeof label, "%s struct typespec", base);
      expect(ts && vpi_get(vpiType, ts) == vpiStructTypespec, label);

      val = member_named(ts, "val");
      four = member_named(ts, "four");
      arr = member_named(ts, "arr");
      plain = member_named(ts, "plain");
      rv = member_named(ts, "rv");
      msg = member_named(ts, "msg");

      snprintf(label, sizeof label, "%s val default", base);
      check_bin(member_expr(val), width, val_bits, label);
      snprintf(label, sizeof label, "%s val type", base);
      expect(val && vpi_handle(vpiTypespec, val) &&
             vpi_get(vpiSize, vpi_handle(vpiTypespec, val)) == (int)width,
             label);

      snprintf(label, sizeof label, "%s four-state default", base);
      check_bin(member_expr(four), 4, "10xz", label);

      snprintf(label, sizeof label, "%s fixed-array default", base);
      check_array_pattern(member_expr(arr), label);

      snprintf(label, sizeof label, "%s plain default is NULL", base);
      expect(plain && vpi_handle(vpiExpr, plain) == 0, label);

      expr = member_expr(rv);
      snprintf(label, sizeof label, "%s real default", base);
      expect(expr && vpi_get(vpiType, expr) == vpiConstant &&
             vpi_get(vpiConstType, expr) == vpiRealConst, label);
      if (expr) {
            value.format = vpiRealVal;
            vpi_get_value(expr, &value);
            snprintf(label, sizeof label, "%s real value", base);
            expect(value.value.real == 1.5, label);
      }

      expr = member_expr(msg);
      snprintf(label, sizeof label, "%s string default", base);
      expect(expr && vpi_get(vpiType, expr) == vpiConstant &&
             vpi_get(vpiConstType, expr) == vpiStringConst, label);
      if (expr) {
            value.format = vpiStringVal;
            vpi_get_value(expr, &value);
            snprintf(label, sizeof label, "%s string value", base);
            expect(value.value.str && strcmp(value.value.str, "seed") == 0,
                   label);
      }

      snprintf(label, sizeof label, "%s defaults stable", base);
      expect(member_expr(val) == member_expr(val) &&
             member_expr(plain) == 0, label);
      if (width == 8) {
            if (first_call) {
                  saved_u8_val = member_expr(val);
                  saved_u8_four = member_expr(four);
                  saved_u8_arr = member_expr(arr);
            } else {
                  expect(member_expr(val) == saved_u8_val,
                         "u8 val expression stable after overwrite");
                  expect(member_expr(four) == saved_u8_four,
                         "u8 four expression stable after overwrite");
                  expect(member_expr(arr) == saved_u8_arr,
                         "u8 array expression stable after overwrite");
            }
      } else {
            if (first_call) {
                  saved_u16_val = member_expr(val);
                  saved_u16_arr = member_expr(arr);
            } else {
                  expect(member_expr(val) == saved_u16_val,
                         "u16 val expression stable after overwrite");
                  expect(member_expr(arr) == saved_u16_arr,
                         "u16 array expression stable after overwrite");
            }
      }

      if (first_call) {
            if (width == 8) {
                  saved_u8_ts = ts;
                  saved_u16_ts = 0;
            } else {
                  saved_u16_ts = ts;
            }
      } else {
            if (width == 8)
                  expect(ts == saved_u8_ts, "u8 typespec stable");
            else
                  expect(ts == saved_u16_ts, "u16 typespec stable");
      }
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      static unsigned call_count;
      unsigned first_call = call_count++ == 0;
      (void)user_data;
      check_instance("issue4052_struct_member_default_vpi.u8", 8, "10100101",
                     first_call);
      check_instance("issue4052_struct_member_default_vpi.u16", 16,
                     "1111000000001101", first_call);
      if (!failures && first_call)
            vpi_printf("PASSED (%u checks)\nPASSED\n", checks);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4052";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
