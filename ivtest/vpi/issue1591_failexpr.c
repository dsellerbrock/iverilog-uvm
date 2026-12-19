/*
 * #1591: cbAssertionFailure detail.failExpr must identify the predicate
 * that failed for an immediate assertion, just as it does for a
 * concurrent assertion property.
 */
#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

#define MAX_ASSERTIONS 4

static vpiHandle assertions[MAX_ASSERTIONS];
static char names[MAX_ASSERTIONS][64];
static unsigned assertion_count;
static PLI_INT32 failure_time[MAX_ASSERTIONS];
static vpiHandle failure_expr[MAX_ASSERTIONS];
static unsigned identity_errors;

static int index_of(vpiHandle assertion)
{
      for (unsigned idx = 0; idx < assertion_count; idx++)
            if (vpi_compare_objects(assertions[idx], assertion))
                  return (int)idx;
      return -1;
}

static PLI_INT32 assertion_callback(PLI_INT32 reason, p_vpi_time time,
                                    vpiHandle assertion,
                                    p_vpi_attempt_info info,
                                    PLI_BYTE8 *user_data)
{
      int idx;
      (void)user_data;
      if (reason != cbAssertionFailure) return 0;
      idx = index_of(assertion);
      if (idx < 0) {
            identity_errors++;
            return 0;
      }
      /* Every later clock tick repeats the failure of the same assertion. */
      if (failure_expr[idx]) return 0;
      failure_time[idx] = time ? (PLI_INT32)time->low : 0;
      failure_expr[idx] = info ? info->detail.failExpr : 0;
      return 0;
}

static PLI_INT32 setup_calltf(PLI_BYTE8 *name)
{
      vpiHandle iterator = vpi_iterate(vpiAssertion, 0);
      vpiHandle assertion;
      (void)name;
      while (iterator && (assertion = vpi_scan(iterator))) {
            const char *nm;
            if (assertion_count == MAX_ASSERTIONS) continue;
            nm = vpi_get_str(vpiName, assertion);
            if (nm) snprintf(names[assertion_count], sizeof names[0],
                             "%s", nm);
            else names[assertion_count][0] = 0;
            assertions[assertion_count++] = assertion;
            vpi_register_assertion_cb(assertion, cbAssertionFailure,
                                      assertion_callback, 0);
      }
      vpi_printf("REGISTERED=%u\n", assertion_count);
      return 0;
}

static unsigned operand_names(vpiHandle expr, char *buf, size_t cap)
{
      vpiHandle iterator = vpi_iterate(vpiOperand, expr);
      vpiHandle operand;
      unsigned count = 0;
      size_t used = 0;
      buf[0] = 0;
      while (iterator && (operand = vpi_scan(iterator))) {
            const char *nm = vpi_get_str(vpiName, operand);
            int wrote = snprintf(buf + used, cap - used, "%s%s",
                                 count ? "," : "",
                                 nm && nm[0] ? nm : "?");
            if (wrote > 0) used += (size_t)wrote;
            if (used >= cap) used = cap - 1;
            count++;
      }
      return count;
}

static PLI_INT32 check_calltf(PLI_BYTE8 *name)
{
      unsigned errors = 0;
      (void)name;
      for (unsigned idx = 0; idx < assertion_count; idx++) {
            vpiHandle expr = failure_expr[idx];
            char list[128];
            unsigned count = expr ? operand_names(expr, list, sizeof list) : 0;
            const char *nm = expr ? vpi_get_str(vpiName, expr) : "";
            int type = expr ? (int)vpi_get(vpiType, expr) : -1;
            int op = expr && type == vpiOperation
                  ? (int)vpi_get(vpiOpType, expr) : -1;
            vpi_printf("FAILURE %s time=%d type=%d op=%d name=%s operands=%u"
                       " list=%s\n",
                       names[idx], (int)failure_time[idx], type, op,
                       nm ? nm : "", count, list);
            if (strcmp(names[idx], "immediate_signal") == 0) {
                  if (!expr) {
                        vpi_printf("ERROR immediate_signal: failExpr is null\n");
                        errors++;
                  } else if (type == vpiOperation) {
                        vpi_printf("ERROR immediate_signal: failExpr is a wrapper operation\n");
                        errors++;
                  } else if (!nm || strcmp(nm, "a") != 0) {
                        vpi_printf("ERROR immediate_signal: failExpr names '%s', expected 'a'\n",
                                   nm ? nm : "");
                        errors++;
                  }
            } else if (strcmp(names[idx], "immediate_and") == 0) {
                  if (!expr) {
                        vpi_printf("ERROR immediate_and: failExpr is null\n");
                        errors++;
                  } else if (type != vpiOperation) {
                        vpi_printf("ERROR immediate_and: failExpr is not an operation\n");
                        errors++;
                  } else if (op != vpiLogAndOp) {
                        vpi_printf("ERROR immediate_and: failExpr op is %d, expected vpiLogAndOp\n",
                                   op);
                        errors++;
                  } else if (count != 2 || strcmp(list, "a,b") != 0) {
                        vpi_printf("ERROR immediate_and: failExpr operands are %u (%s)\n",
                                   count, list);
                        errors++;
                  }
            } else {
                  errors++;
            }
      }
      if (assertion_count != 2) {
            vpi_printf("ERROR: %u assertions registered, expected 2\n",
                       assertion_count);
            errors++;
      }
      if (identity_errors) {
            vpi_printf("ERROR: %u failure callbacks had unknown identity\n",
                       identity_errors);
            errors++;
      }
      vpi_printf("ERRORS=%u\n", errors);
      if (errors) {
            vpi_printf("FAILED: immediate failExpr does not identify the predicate\n");
      } else {
            vpi_printf("PASSED: immediate failExpr identifies the failed predicate\n");
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data task = {0};
      task.type = vpiSysTask;
      task.tfname = "$setup_issue1591_failexpr";
      task.calltf = setup_calltf;
      vpi_register_systf(&task);
      task.tfname = "$check_issue1591_failexpr";
      task.calltf = check_calltf;
      vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
