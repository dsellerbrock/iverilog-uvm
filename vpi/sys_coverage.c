/*
 * Copyright (c) 2026 Stephen Williams (steve@icarus.com)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

/*
 * IEEE 1800-2017 40.3 code-coverage access.
 *
 * VVP collects and persists assertion coverage and supplies opt-in
 * live statement, toggle, and FSM state coverage. For uninstrumented
 * coverage, queries and starts return SV_COV_NOCOV, and stops and resets
 * are successful no-ops after argument validation.
 */

# include "sys_priv.h"
# include <assert.h>
# include <limits.h>
# include <string.h>

enum {
      SV_COV_START = vpipCovStart,
      SV_COV_STOP = vpipCovStop,
      SV_COV_RESET = vpipCovReset,
      SV_COV_CHECK = vpipCovCheck,
      SV_COV_MODULE = 10,
      SV_COV_HIER = 11,
      SV_COV_ASSERTION = 20,
      SV_COV_FSM_STATE = 21,
      SV_COV_STATEMENT = 22,
      SV_COV_TOGGLE = 23,
      SV_COV_OVERFLOW = -2,
      SV_COV_ERROR = -1,
      SV_COV_NOCOV = 0,
      SV_COV_OK = 1
};

enum coverage_call_kind {
      COVERAGE_CONTROL,
      COVERAGE_QUERY,
      COVERAGE_DATABASE
};

static void coverage_compile_error(vpiHandle callh, const char*name,
                                   const char*message)
{
      vpi_printf("ERROR: %s:%d: %s %s.\n",
                 vpi_get_str(vpiFile, callh),
                 (int)vpi_get(vpiLineNo, callh), name, message);
      vpip_set_return_value(1);
      vpi_control(vpiFinish, 1);
}

static void coverage_runtime_warning(vpiHandle callh, const char*name,
                                     const char*message)
{
      vpi_printf("WARNING: %s:%d: %s %s.\n",
                 vpi_get_str(vpiFile, callh),
                 (int)vpi_get(vpiLineNo, callh), name, message);
}

static int coverage_is_integral(vpiHandle arg)
{
      PLI_INT32 type = vpi_get(vpiType, arg);

      switch (type) {
          case vpiConstant:
          case vpiParameter:
            return vpi_get(vpiConstType, arg) != vpiRealConst
                && vpi_get(vpiConstType, arg) != vpiStringConst;

          case vpiIntegerVar:
          case vpiBitVar:
          case vpiByteVar:
          case vpiShortIntVar:
          case vpiIntVar:
          case vpiLongIntVar:
          case vpiMemoryWord:
          case vpiNet:
          case vpiBitSelect:
          case vpiPartSelect:
          case vpiIndexedPartSelect:
          case vpiReg:
          case vpiTimeVar:
            return 1;

          default:
            return 0;
      }
}

static int coverage_is_string(vpiHandle arg)
{
      PLI_INT32 type = vpi_get(vpiType, arg);
      if (type == vpiStringVar)
            return 1;
      return (type == vpiConstant || type == vpiParameter)
          && vpi_get(vpiConstType, arg) == vpiStringConst;
}

static int coverage_is_target(vpiHandle arg)
{
      return vpi_get(vpiType, arg) == vpiModule || coverage_is_string(arg);
}

static int coverage_get_int(vpiHandle arg, int*result);

static int coverage_may_select_toggle(vpiHandle arg)
{
      PLI_INT32 type = vpi_get(vpiType, arg);
      if (type != vpiConstant && type != vpiParameter)
            return 1;
      int value;
      if (!coverage_get_int(arg, &value))
            return 1;
      return value == SV_COV_TOGGLE;
}

static enum coverage_call_kind coverage_kind(const char*name)
{
      if (strcmp(name, "$coverage_control") == 0)
            return COVERAGE_CONTROL;
      if (strcmp(name, "$coverage_get") == 0
          || strcmp(name, "$coverage_get_max") == 0)
            return COVERAGE_QUERY;
      return COVERAGE_DATABASE;
}

static PLI_INT32 coverage_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      enum coverage_call_kind kind = coverage_kind((const char*)name);
      unsigned expected = kind == COVERAGE_CONTROL ? 4
                        : kind == COVERAGE_QUERY ? 3 : 2;
      unsigned type_index = kind == COVERAGE_CONTROL ? 1 : 0;
      vpiHandle type_arg = 0;
      unsigned idx;

      assert(callh);
      for (idx = 0 ; idx < expected ; idx += 1) {
            vpiHandle arg = argv ? vpi_scan(argv) : 0;
            int valid;
            if (!arg) {
                  coverage_compile_error(callh, (const char*)name,
                                         "requires more arguments");
                  return 0;
            }
            if (idx == type_index)
                  type_arg = arg;

            if ((kind == COVERAGE_CONTROL && idx == 3)
                || (kind == COVERAGE_QUERY && idx == 2))
                  valid = coverage_is_target(arg);
            else if (kind == COVERAGE_DATABASE && idx == 1)
                  valid = coverage_is_string(arg);
            else
                  valid = coverage_is_integral(arg);

            if (!valid) {
                  coverage_compile_error(callh, (const char*)name,
                       ((kind == COVERAGE_CONTROL && idx == 3)
                        || (kind == COVERAGE_QUERY && idx == 2))
                         ? "requires a module instance or string target"
                         : (kind == COVERAGE_DATABASE && idx == 1)
                             ? "requires a string database name"
                             : "requires integral control arguments");
                  return 0;
            }
      }

      if (argv && vpi_scan(argv)) {
            coverage_compile_error(callh, (const char*)name,
                                   "has too many arguments");
            return 0;
      }
      if (type_arg && coverage_may_select_toggle(type_arg))
            vpip_toggle_coverage(VPIP_TOGGLE_REQUEST, 0, 0, 0);
      return 0;
}

/* Read an exact, known, nonnegative integer without truncating a wide value. */
static int coverage_get_int(vpiHandle arg, int*result)
{
      s_vpi_value val;
      const char*cp;
      unsigned long accum = 0;

      val.format = vpiBinStrVal;
      vpi_get_value(arg, &val);
      cp = val.value.str;
      if (!cp || !*cp)
            return 0;

      while (*cp) {
            if (*cp != '0' && *cp != '1')
                  return 0;
            if (accum > ((unsigned long)INT_MAX >> 1))
                  return 0;
            accum = (accum << 1) | (*cp == '1');
            cp += 1;
      }

      *result = (int)accum;
      return 1;
}

static int coverage_type_valid(int value)
{
      return value == SV_COV_ASSERTION || value == SV_COV_FSM_STATE
          || value == SV_COV_STATEMENT || value == SV_COV_TOGGLE;
}

static int coverage_scope_valid(int value)
{
      return value == SV_COV_MODULE || value == SV_COV_HIER;
}

static int coverage_control_valid(int value)
{
      return value == SV_COV_START || value == SV_COV_STOP
          || value == SV_COV_RESET || value == SV_COV_CHECK;
}

static int coverage_has_module_definition(const char*name, vpiHandle scope)
{
      vpiHandle iter = vpi_iterate(vpiModule, scope);
      vpiHandle item;

      while (iter && (item = vpi_scan(iter))) {
            const char*defname = vpi_get_str(vpiDefName, item);
            if (defname && strcmp(defname, name) == 0)
                  return 1;
            if (coverage_has_module_definition(name, item))
                  return 1;
      }
      return 0;
}

static int coverage_target_valid(vpiHandle arg)
{
      s_vpi_value val;

      if (vpi_get(vpiType, arg) == vpiModule)
            return 1;
      if (!coverage_is_string(arg))
            return 0;

      val.format = vpiStringVal;
      vpi_get_value(arg, &val);
      if (!val.value.str || !*val.value.str)
            return 0;
      if (strcmp(val.value.str, "$root") == 0)
            return 1;
      return coverage_has_module_definition(val.value.str, 0);
}

static void coverage_put_result(vpiHandle callh, int result)
{
      s_vpi_value val;
      val.format = vpiIntVal;
      val.value.integer = result;
      vpi_put_value(callh, &val, 0, vpiNoDelay);
}

static int coverage_toggle(int op, int scope, vpiHandle arg)
{
      if (vpi_get(vpiType, arg) == vpiModule)
            return vpip_toggle_coverage(op, scope == SV_COV_HIER, arg, 0);
      if (coverage_is_string(arg)) {
            s_vpi_value val;
            val.format = vpiStringVal;
            vpi_get_value(arg, &val);
            return vpip_toggle_coverage(op, scope == SV_COV_HIER, 0,
                                        val.value.str);
      }
      return SV_COV_ERROR;
}

static int statement_coverage_call(vpiHandle arg, int op, int scope)
{
      if (vpi_get(vpiType, arg) == vpiModule)
            return vpip_stmt_coverage(op, scope == SV_COV_HIER, arg, 0);
      if (coverage_is_string(arg)) {
            s_vpi_value val;
            val.format = vpiStringVal;
            vpi_get_value(arg, &val);
            return vpip_stmt_coverage(op, scope == SV_COV_HIER, 0, val.value.str);
      }
      return SV_COV_ERROR;
}

static int coverage_fsm_target(int op, int scope, vpiHandle arg, int*available)
{
      vpiHandle instance = 0;
      const char*definition = 0;
      if (vpi_get(vpiType, arg) == vpiModule) {
            instance = arg;
      } else if (coverage_is_string(arg)) {
            s_vpi_value val;
            val.format = vpiStringVal;
            vpi_get_value(arg, &val);
            definition = val.value.str;
      }
      return vpi_control(VPIP_FSM_COVERAGE, op, scope == SV_COV_HIER,
                         instance, definition, available);
}

static PLI_INT32 coverage_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      enum coverage_call_kind kind = coverage_kind((const char*)name);
      vpiHandle arg;
      vpiHandle target = 0;
      vpiHandle database = 0;
      int control = -1;
      int type = -1;
      int scope = -1;
      int valid = 1;
      int result = SV_COV_ERROR;
      int fsm_result = SV_COV_NOCOV;
      int fsm_available = 0;

      assert(callh);
      assert(argv);

      if (kind == COVERAGE_CONTROL) {
            arg = vpi_scan(argv);
            valid = coverage_get_int(arg, &control)
                 && coverage_control_valid(control);
      }

      arg = vpi_scan(argv);
      valid = valid && coverage_get_int(arg, &type)
           && coverage_type_valid(type);

      if (kind != COVERAGE_DATABASE) {
            arg = vpi_scan(argv);
            valid = valid && coverage_get_int(arg, &scope)
                 && coverage_scope_valid(scope);
            target = vpi_scan(argv);
            if (valid && type == SV_COV_STATEMENT) {
                  int op = control;
                  if (kind == COVERAGE_QUERY)
                        op = strcmp((const char*)name, "$coverage_get_max") == 0
                              ? VPIP_STMT_COV_GET_MAX : VPIP_STMT_COV_GET;
                  result = statement_coverage_call(target, op, scope);
                  valid = result != SV_COV_ERROR;
            } else if (valid && type == SV_COV_FSM_STATE) {
                  int op = control;
                  if (kind == COVERAGE_QUERY)
                        op = strcmp((const char*)name, "$coverage_get") == 0
                           ? VPIP_FSM_GET : VPIP_FSM_GET_MAX;
                  fsm_result = coverage_fsm_target(op, scope, target, &fsm_available);
                  valid = fsm_result != SV_COV_ERROR;
            } else {
                  valid = valid && (type == SV_COV_ASSERTION
                                  ? coverage_is_target(target)
                                  : (type == SV_COV_TOGGLE
                                     ? target != 0 : coverage_target_valid(target)));
            }
      } else {
            database = vpi_scan(argv);
            valid = valid && coverage_is_string(database);
      }

      vpi_free_object(argv);

      if (valid && target && type == SV_COV_TOGGLE) {
            int op = kind == COVERAGE_CONTROL ? control
                   : strcmp((const char*)name, "$coverage_get_max") == 0
                     ? VPIP_TOGGLE_GET_MAX : VPIP_TOGGLE_GET;
            result = coverage_toggle(op, scope, target);
            valid = result != SV_COV_ERROR;
            if (valid && result != VPIP_TOGGLE_DISABLED) {
                  coverage_put_result(callh, result);
                  return 0;
            }
      }

      if (valid && target && type == SV_COV_ASSERTION) {
            const char*definition = 0;
            vpiHandle instance = target;
            if (coverage_is_string(target)) {
                  s_vpi_value val;
                  val.format = vpiStringVal;
                  vpi_get_value(target, &val);
                  definition = val.value.str;
                  instance = 0;
            }
            int op = kind == COVERAGE_CONTROL ? control
                   : strcmp((const char*)name, "$coverage_get_max") == 0
                     ? vpipCovGetMax : vpipCovGet;
            result = vpip_assertion_coverage(op, scope == SV_COV_HIER,
                                            instance, definition);
            valid = result != SV_COV_ERROR;
            if (valid) {
                  coverage_put_result(callh, result);
                  return 0;
            }
      }

      if (!valid) {
            coverage_runtime_warning(callh, (const char*)name,
                                     "received an invalid argument and returns SV_COV_ERROR");
            coverage_put_result(callh, SV_COV_ERROR);
            return 0;
      }

      if (fsm_available) {
            result = fsm_result;
      } else if (type == SV_COV_STATEMENT && kind != COVERAGE_DATABASE) {
            if (result == VPIP_STMT_COV_UNAVAILABLE
                || (kind == COVERAGE_CONTROL && result == SV_COV_NOCOV)) {
                  result = SV_COV_NOCOV;
                  coverage_runtime_warning(callh, (const char*)name,
                       "returns SV_COV_NOCOV because code coverage is not instrumented");
            }
      } else if (kind == COVERAGE_QUERY) {
            result = SV_COV_NOCOV;
            coverage_runtime_warning(callh, (const char*)name,
                 "returns SV_COV_NOCOV because code coverage is not instrumented");
      } else if (kind == COVERAGE_DATABASE) {
            if (type == SV_COV_STATEMENT) {
                  if (strcmp((const char*)name, "$coverage_save") == 0) {
                        int statement_max = vpip_stmt_coverage(VPIP_STMT_COV_GET_MAX, 1, 0, "$root");
                        if (statement_max > 0 || statement_max == SV_COV_OVERFLOW) {
                              result = SV_COV_ERROR;
                              coverage_runtime_warning(callh, (const char*)name,
                                   "returns SV_COV_ERROR because no code-coverage database backend is available");
                        } else {
                              result = SV_COV_NOCOV;
                              coverage_runtime_warning(callh, (const char*)name,
                                   "returns SV_COV_NOCOV because no code coverage is available to save");
                        }
                  } else {
                        result = SV_COV_ERROR;
                        coverage_runtime_warning(callh, (const char*)name,
                             "returns SV_COV_ERROR because no code-coverage database backend is available");
                  }
                  coverage_put_result(callh, result);
                  return 0;
            }
            if (type == SV_COV_FSM_STATE) {
                  if (strcmp((const char*)name, "$coverage_save") == 0
                      && !vpi_control(VPIP_FSM_COVERAGE, VPIP_FSM_CHECK, 1,
                                      (vpiHandle)0, (const char*)"$root", (int*)0)) {
                        result = SV_COV_NOCOV;
                        coverage_runtime_warning(callh, (const char*)name,
                             "returns SV_COV_NOCOV because no code coverage is available to save");
                  } else {
                        result = SV_COV_ERROR;
                        coverage_runtime_warning(callh, (const char*)name,
                             "returns SV_COV_ERROR because no code-coverage database backend is available");
                  }
                  coverage_put_result(callh, result);
                  return 0;
            }
            int save = strcmp((const char*)name, "$coverage_save") == 0;
            s_vpi_value val;
            val.format = vpiStringVal;
            vpi_get_value(database, &val);
            result = vpip_coverage_snapshot(save, type, val.value.str);
            if (save && result == SV_COV_NOCOV) {
                  coverage_runtime_warning(callh, (const char*)name,
                       "returns SV_COV_NOCOV because no code coverage is available to save");
            } else if (result == SV_COV_ERROR) {
                  coverage_runtime_warning(callh, (const char*)name,
                       save ? "returns SV_COV_ERROR because the coverage snapshot could not be saved"
                            : "returns SV_COV_ERROR because the coverage snapshot is missing, invalid, or from a different design");
            }
      } else if (control == SV_COV_START || control == SV_COV_CHECK) {
            result = SV_COV_NOCOV;
            coverage_runtime_warning(callh, (const char*)name,
                 "returns SV_COV_NOCOV because code coverage is not instrumented");
      } else {
            result = SV_COV_OK;
      }

      coverage_put_result(callh, result);
      return 0;
}

static PLI_INT32 coverage_db_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle arg = argv ? vpi_scan(argv) : 0;

      assert(callh);
      if (!arg) {
            coverage_compile_error(callh, (const char*)name,
                                   "requires one string argument");
            return 0;
      }
      if (!coverage_is_string(arg)) {
            coverage_compile_error(callh, (const char*)name,
                                   "requires one string argument");
            return 0;
      }
      if (argv && vpi_scan(argv))
            coverage_compile_error(callh, (const char*)name,
                                   "takes exactly one argument");
      return 0;
}

static PLI_INT32 coverage_db_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv;
      vpiHandle arg;
      s_vpi_value value;
      int op;

      assert(callh);
      op = strcmp((const char*)name, "$set_coverage_db_name") == 0
            ? VPIP_COVGRP_DB_SET_NAME : VPIP_COVGRP_DB_LOAD;
      argv = vpi_iterate(vpiArgument, callh);
      arg = argv ? vpi_scan(argv) : 0;
      if (!arg) {
            vpip_covgrp_db(op, 0);
            return 0;
      }
      memset(&value, 0, sizeof value);
      value.format = vpiStringVal;
      vpi_get_value(arg, &value);
      vpip_covgrp_db(op, value.value.str);
      return 0;
}

static void coverage_register_function(const char*name)
{
      s_vpi_systf_data tf_data;
      vpiHandle res;

      memset(&tf_data, 0, sizeof tf_data);
      tf_data.type = vpiSysFunc;
      tf_data.sysfunctype = vpiIntFunc;
      tf_data.tfname = (PLI_BYTE8*)name;
      tf_data.calltf = coverage_calltf;
      tf_data.compiletf = coverage_compiletf;
      tf_data.user_data = (PLI_BYTE8*)name;
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);
}

static void coverage_register_task(const char*name)
{
      s_vpi_systf_data tf_data;
      vpiHandle res;

      memset(&tf_data, 0, sizeof tf_data);
      tf_data.type = vpiSysTask;
      tf_data.tfname = (PLI_BYTE8*)name;
      tf_data.calltf = coverage_db_calltf;
      tf_data.compiletf = coverage_db_compiletf;
      tf_data.user_data = (PLI_BYTE8*)name;
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);
}

void sys_coverage_register(void)
{
      coverage_register_function("$coverage_control");
      coverage_register_function("$coverage_get_max");
      coverage_register_function("$coverage_get");
      coverage_register_function("$coverage_merge");
      coverage_register_function("$coverage_save");
      coverage_register_task("$set_coverage_db_name");
      coverage_register_task("$load_coverage_db");
}
