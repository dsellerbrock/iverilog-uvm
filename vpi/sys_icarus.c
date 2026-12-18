/*
 *  Copyright (C) 2008-2025  Cary R. (cygcary@yahoo.com)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#include "sys_priv.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PLI_INT32 finish_and_return_calltf(ICARUS_VPI_CONST PLI_BYTE8* name)
{
    vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
    vpiHandle argv = vpi_iterate(vpiArgument, callh);
    vpiHandle arg;
    s_vpi_value val;
    (void) name;  /* Not used! */

    /* Get the return value. */
    arg = vpi_scan(argv);
    vpi_free_object(argv);
    val.format = vpiIntVal;
    vpi_get_value(arg, &val);

    /* Set the return value. */
    vpip_set_return_value(val.value.integer);

    /* Now finish. */
    vpi_control(vpiFinish, 1);
    return 0;
}

/* PLA modeling tasks (IEEE 1800-2017 20.17 / 1800-2023 20.16). */
typedef struct pla_task_s {
      struct vpip_pla_writer *output;
      unsigned input_width, output_width;
      unsigned is_plane, is_and, invert;
      vpiHandle *words;
      unsigned word_count;
} pla_task_t;

static unsigned pla_bit(const s_vpi_vecval *vec, unsigned bit)
{
      unsigned word = bit / 32;
      unsigned offset = bit % 32;
      unsigned a = (vec[word].aval >> offset) & 1;
      unsigned b = (vec[word].bval >> offset) & 1;
      return b ? (a ? 2 : 3) : a;
}

static void pla_set_bit(s_vpi_vecval *vec, unsigned bit, unsigned value)
{
      unsigned word = bit / 32;
      unsigned offset = bit % 32;
      unsigned mask = 1u << offset;
      if (value == 1 || value == 2 || value == 3) vec[word].aval |= mask;
      if (value == 2 || value == 3) vec[word].bval |= mask;
}

static unsigned pla_logic(const pla_task_t *task, unsigned row,
                          const s_vpi_vecval *input_vec)
{
      s_vpi_value word_value;
      unsigned result = task->is_and ? 1 : 0;
      unsigned col;
      word_value.format = vpiVectorVal;
      vpi_get_value(task->words[row], &word_value);
      const s_vpi_vecval *word_vec = word_value.value.vector;
      for (col = 0; col < task->input_width; col += 1) {
            unsigned input_bit = pla_bit(input_vec,
                                          task->input_width - col - 1);
            unsigned personality = pla_bit(word_vec,
                                            task->input_width - col - 1);
            unsigned term;
            if (task->is_plane) {
                  if (personality == 3) continue; /* z: don't-care */
                  if (personality == 2) term = 2; /* x: worst case */
                  else if (personality == 1) term = input_bit;
                  else term = input_bit < 2 ? input_bit ^ 1 : 2;
            } else {
                  if (personality == 0) continue;
                  term = input_bit;
            }
            if (term == 3) term = 2;
            if (task->is_and) {
                  if (term == 0) result = 0;
                  else if (term == 2 && result != 0) result = 2;
                  else if (result == 1) result = term;
            } else {
                  if (term == 1) result = 1;
                  else if (term == 2 && result != 1) result = 2;
                  else if (result == 0) result = term;
            }
      }
      if (task->invert) {
            if (result < 2) result ^= 1;
            else result = 2;
      }
      return result;
}

static int pla_evaluate(void *data, const s_vpi_vecval *sample, s_vpi_vecval *vec)
{
      pla_task_t *task = data;
      unsigned input_words = (task->input_width + 31) / 32;
      s_vpi_vecval *input = malloc(input_words * sizeof(*input));
      unsigned row;
      if (!input) {
            vpi_printf("VVP error: could not allocate PLA evaluation vectors.\n");
            vpip_set_return_value(1);
            vpi_control(vpiFinish, 1);
            return 0;
      }
      /* Personality reads can overwrite the VPI value buffer. Keep the
       * same input sample across all rows. */
      memcpy(input, sample, input_words * sizeof(*input));
      for (row = 0; row < task->word_count; row += 1) {
            unsigned result = pla_logic(task, row, input);
            pla_set_bit(vec, task->output_width - row - 1, result);
      }
      free(input);
      return 1;
}

static void pla_cleanup(void *data)
{
      pla_task_t *task = data;
      free(task->words);
      if (task->output) vpip_pla_release_output(task->output);
      free(task);
}

static PLI_INT32 pla_compiletf(ICARUS_VPI_CONST PLI_BYTE8* name)
{
      (void)name;
      return 0;
}

static PLI_INT32 pla_calltf(ICARUS_VPI_CONST PLI_BYTE8* name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle args = vpi_iterate(vpiArgument, callh);
      vpiHandle arg[3];
      pla_task_t *task;
      unsigned idx = 0;
      PLI_INT32 mem_left, mem_right, first, step;
      if (!args) return 0;
      while (idx < 3 && (arg[idx] = vpi_scan(args)) != 0) idx += 1;
      vpi_free_object(args);
      if (idx != 3 || vpi_get(vpiType, arg[0]) != vpiMemory) {
            vpi_printf("ERROR: %s:%d: %s requires a memory, input expression, and output variable.\n",
                       vpi_get_str(vpiFile, callh), (int)vpi_get(vpiLineNo, callh), name);
            vpip_set_return_value(1);
            vpi_control(vpiFinish, 1);
            return 0;
      }
      task = calloc(1, sizeof(*task));
      if (!task) return 0;
      task->input_width = vpi_get(vpiSize, arg[1]);
      task->output_width = vpi_get(vpiSize, arg[2]);
      {
            s_vpi_value range_value;
            range_value.format = vpiIntVal;
            vpi_get_value(vpi_handle(vpiLeftRange, arg[0]), &range_value);
            mem_left = range_value.value.integer;
            vpi_get_value(vpi_handle(vpiRightRange, arg[0]), &range_value);
            mem_right = range_value.value.integer;
      }
      step = mem_left <= mem_right ? 1 : -1;
      task->word_count = (unsigned)(mem_left <= mem_right ?
                                    mem_right - mem_left + 1 : mem_left - mem_right + 1);
      task->words = calloc(task->word_count, sizeof(*task->words));
      task->is_plane = strstr(name, "$plane") != 0;
      task->is_and = strstr(name, "$and$") || strstr(name, "$nand$");
      task->invert = strstr(name, "$nand$") || strstr(name, "$nor$");
      for (idx = 0, first = mem_left; idx < task->word_count; idx += 1, first += step)
            task->words[idx] = vpi_handle_by_index(arg[0], first);
      for (idx = 0; idx < task->word_count; idx += 1) {
            if (!task->words[idx]) {
                  vpi_printf("ERROR: %s:%d: %s could not access a personality word.\n",
                             vpi_get_str(vpiFile, callh), (int)vpi_get(vpiLineNo, callh), name);
                  vpip_set_return_value(1);
                  vpi_control(vpiFinish, 1);
                  pla_cleanup(task);
                  return 0;
            }
      }
      if (!task->input_width || !task->output_width ||
          task->input_width != (unsigned)vpi_get(vpiSize, task->words[0]) ||
          task->word_count != task->output_width) {
            vpi_printf("ERROR: %s:%d: %s memory dimensions must match input and output widths.\n",
                       vpi_get_str(vpiFile, callh), (int)vpi_get(vpiLineNo, callh), name);
            vpip_set_return_value(1);
            vpi_control(vpiFinish, 1);
            pla_cleanup(task);
            return 0;
      }
      task->output = vpip_pla_bind_output(arg[2]);
      if (!task->output) {
            vpi_printf("ERROR: %s:%d: %s requires a writable PLA output.\n",
                       vpi_get_str(vpiFile, callh), (int)vpi_get(vpiLineNo, callh), name);
            vpip_set_return_value(1);
            vpi_control(vpiFinish, 1);
            pla_cleanup(task);
            return 0;
      }
      if (strncmp(name, "$async$", 7) == 0) {
            if (vpip_pla_start(arg[1], task->output, task->output_width,
                               pla_evaluate, pla_cleanup, task))
                  return 0;
            vpi_printf("ERROR: %s:%d: %s requires a live PLA input recipe.\n",
                       vpi_get_str(vpiFile, callh), (int)vpi_get(vpiLineNo, callh), name);
            vpip_set_return_value(1);
            vpi_control(vpiFinish, 1);
      } else {
            unsigned words = (task->output_width + 31) / 32;
            s_vpi_vecval *vec = calloc(words, sizeof(*vec));
            s_vpi_value value;
            value.format = vpiVectorVal;
            vpi_get_value(arg[1], &value);
            if (!vec) {
                  vpi_printf("VVP error: could not allocate PLA output vector.\n");
                  vpip_set_return_value(1);
                  vpi_control(vpiFinish, 1);
            } else if (pla_evaluate(task, value.value.vector, vec)) {
                  value.value.vector = vec;
                  if (!vpip_pla_write(task->output, &value)) {
                        vpi_printf("VVP error: PLA output store did not consume its result.\n");
                        vpip_set_return_value(1);
                        vpi_control(vpiFinish, 1);
                  }
            }
            free(vec);
      }
      pla_cleanup(task);
      return 0;
}

/*
 * Implement $system(cmd) — execute a shell command and return its status.
 */
static PLI_INT32 system_calltf(ICARUS_VPI_CONST PLI_BYTE8* name)
{
      (void)name;
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      const char *cmd = NULL;
      int ret;
      if (argv) {
	    vpiHandle arg = vpi_scan(argv);
	    if (arg) {
		  s_vpi_value val;
		  val.format = vpiStringVal;
		  vpi_get_value(arg, &val);
		  cmd = val.value.str;
	    }
      }
      /* A missing argument passes NULL to C system(), per IEEE 1800. */
      ret = system(cmd);
      if (argv) vpi_free_object(argv);
      put_integer_value(callh, ret);
      return 0;
}

/*
 * This is used to warn the user that the specified optional system
 * task/function is not available (from Annex C 1364-2005).
 */
static PLI_INT32 missing_optional_compiletf(ICARUS_VPI_CONST PLI_BYTE8* name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);

      vpi_printf("SORRY: %s:%d: %s() is not available in Icarus Verilog.\n",
                 vpi_get_str(vpiFile, callh), (int)vpi_get(vpiLineNo, callh),
                 name);
      vpip_set_return_value(1);
      vpi_control(vpiFinish, 1);
      return 0;
}

/*
 * Issue #4300 (part 5 of #3057, IEEE 1800-2017 37.77 / 1800-2023 37.79):
 * expose the operands of the object-backed force statement nodes (scalar
 * static class handles, singular members of an unpacked struct variable and
 * whole nets of a struct nettype) to the tests. $ivl_force_operands is a
 * built-in query, so a regression test can pin the vpiLhs/vpiRhs exposure
 * of a scope without linking a user VPI module at compile time.
 */
typedef struct force_operand_str_s {
      char*buf;
      size_t len;
      size_t cap;
} force_operand_str_t;

static void fo_append_(force_operand_str_t*out, const char*fmt, ...)
{
      va_list ap;
      int n;

      if (out->len >= out->cap - 1) return;
      va_start(ap, fmt);
      n = vsnprintf(out->buf + out->len, out->cap - out->len, fmt, ap);
      va_end(ap);
      if (n > 0) out->len += (size_t)n < out->cap - out->len - 1
	? (size_t)n : out->cap - out->len - 1;
}

static const char*fo_type_name_(PLI_INT32 type)
{
      switch (type) {
      case vpiConstant:  return "Constant";
      case vpiClassVar:  return "ClassVar";
      case vpiIntVar:    return "IntVar";
      case vpiNet:       return "Net";
      case vpiParameter: return "Parameter";
      case vpiRealVar:   return "RealVar";
      case vpiReg:       return "Reg";
      case vpiStructVar: return "StructVar";
      case vpiStructNet: return "StructNet";
      case vpiUnionNet:  return "UnionNet";
      default:           return 0;
      }
}

static void fo_operand_(vpiHandle h, force_operand_str_t*out)
{
      s_vpi_value val;
      PLI_INT32 type;
      const char*oname;

      if (!h) {
	    fo_append_(out, "nil");
	    return;
      }
      type = vpi_get(vpiType, h);
      if (fo_type_name_(type))
	    fo_append_(out, "%s", fo_type_name_(type));
      else
	    fo_append_(out, "Type%ld", (long)type);
      oname = vpi_get_str(vpiName, h);
      if (oname) fo_append_(out, ":%s", oname);
      if (type == vpiConstant) {
	    if (vpi_get(vpiConstType, h) == vpiNullConst)
		  fo_append_(out, ":null");
	    return;
      }
      memset(&val, 0, sizeof val);
      if (type == vpiRealVar) {
	    val.format = vpiRealVal;
	    vpi_get_value(h, &val);
	    fo_append_(out, "=%g", val.value.real);
      } else if (type == vpiIntVar || type == vpiNet || type == vpiReg) {
	    val.format = vpiIntVal;
	    vpi_get_value(h, &val);
	    fo_append_(out, "=%d", (int)val.value.integer);
      }
}

static PLI_INT32 ivl_force_operands_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle arg = argv ? vpi_scan(argv) : 0;
      vpiHandle scope = 0, root = 0, iter, s;
      s_vpi_value sv;
      char buf[1024];
      force_operand_str_t out;

      (void)name;
      out.buf = buf;
      out.len = 0;
      out.cap = sizeof buf;
      buf[0] = '\0';

      if (!arg)
	    fo_append_(&out, "error:missing scope name");
      else {
	    memset(&sv, 0, sizeof sv);
	    sv.format = vpiStringVal;
	    vpi_get_value(arg, &sv);
	    scope = sv.value.str ? vpi_handle_by_name(sv.value.str, 0) : 0;
      }
      if (scope && !(root = vpi_handle(vpiStmt, scope)))
	    fo_append_(&out, "error:no statement tree");
      else if (!scope)
	    fo_append_(&out, "error:unknown scope");
      else {
	    iter = vpi_iterate(vpiStmt, root);
	    while (iter && (s = vpi_scan(iter))) {
		  if (vpi_get(vpiType, s) != vpiForce) continue;
		  if (out.len) fo_append_(&out, ";");
		  fo_append_(&out, "L=");
		  fo_operand_(vpi_handle(vpiLhs, s), &out);
		  fo_append_(&out, "|R=");
		  fo_operand_(vpi_handle(vpiRhs, s), &out);
	    }
	    vpi_free_object(root);
      }
      if (argv) vpi_free_object(argv);
      if (scope) vpi_free_object(scope);
      vpip_set_counted_string_result(callh, out.buf, out.len);
      return 0;
}

/*
 * Register the function with Verilog.
 */
void sys_special_register(void)
{
      s_vpi_systf_data tf_data;
      vpiHandle res;

      tf_data.type        = vpiSysTask;
      tf_data.calltf      = finish_and_return_calltf;
      tf_data.compiletf   = sys_one_numeric_arg_compiletf;
      tf_data.sizetf      = 0;
      tf_data.tfname      = "$finish_and_return";
      tf_data.user_data   = "$finish_and_return";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type        = vpiSysFunc;
      tf_data.sysfunctype = vpiStringFunc;
      tf_data.calltf      = ivl_force_operands_calltf;
      tf_data.compiletf   = sys_one_string_arg_compiletf;
      tf_data.sizetf      = 0;
      tf_data.tfname      = "$ivl_force_operands";
      tf_data.user_data   = "$ivl_force_operands";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

	/* Register the IEEE programmable logic array tasks. */
      tf_data.type        = vpiSysTask;
      tf_data.calltf      = pla_calltf;
      tf_data.sizetf      = 0;
      tf_data.compiletf   = pla_compiletf;

      tf_data.tfname      = "$async$and$array";
      tf_data.user_data   = "$async$and$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$nand$array";
      tf_data.user_data   = "$async$nand$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$or$array";
      tf_data.user_data   = "$async$or$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$nor$array";
      tf_data.user_data   = "$async$nor$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$and$plane";
      tf_data.user_data   = "$async$and$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$nand$plane";
      tf_data.user_data   = "$async$nand$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$or$plane";
      tf_data.user_data   = "$async$or$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$async$nor$plane";
      tf_data.user_data   = "$async$nor$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$and$array";
      tf_data.user_data   = "$sync$and$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$nand$array";
      tf_data.user_data   = "$sync$nand$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$or$array";
      tf_data.user_data   = "$sync$or$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$nor$array";
      tf_data.user_data   = "$sync$nor$array";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$and$plane";
      tf_data.user_data   = "$sync$and$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$nand$plane";
      tf_data.user_data   = "$sync$nand$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$or$plane";
      tf_data.user_data   = "$sync$or$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sync$nor$plane";
      tf_data.user_data   = "$sync$nor$plane";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

	/* The following optional system tasks/functions are not implemented
	 * in Icarus Verilog (from Annex C 1364-2005). */
      tf_data.type        = vpiSysTask;
      tf_data.calltf      = 0;
      tf_data.sizetf      = 0;
      tf_data.compiletf   = missing_optional_compiletf;

      tf_data.tfname      = "$input";
      tf_data.user_data   = "$input";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$key";
      tf_data.user_data   = "$key";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$nokey";
      tf_data.user_data   = "$nokey";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$list";
      tf_data.user_data   = "$list";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$log";
      tf_data.user_data   = "$log";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$nolog";
      tf_data.user_data   = "$nolog";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$save";
      tf_data.user_data   = "$save";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$restart";
      tf_data.user_data   = "$restart";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$incsave";
      tf_data.user_data   = "$incsave";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$scope";
      tf_data.user_data   = "$scope";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$showscopes";
      tf_data.user_data   = "$showscopes";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$showvars";
      tf_data.user_data   = "$showvars";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sreadmemb";
      tf_data.user_data   = "$sreadmemb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$sreadmemh";
      tf_data.user_data   = "$sreadmemh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

	/* Optional functions. */
      tf_data.type = vpiSysFunc;
      tf_data.sysfunctype = vpiIntFunc;

      tf_data.tfname      = "$getpattern";
      tf_data.user_data   = "$getpattern";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname      = "$scale";
      tf_data.user_data   = "$scale";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /* $system(cmd) — execute a shell command, return exit status. */
      tf_data.type        = vpiSysFunc;
      tf_data.sysfunctype = vpiIntFunc;
      tf_data.calltf      = system_calltf;
      tf_data.compiletf   = 0;
      tf_data.sizetf      = 0;
      tf_data.tfname      = "$system";
      tf_data.user_data   = "$system";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);
}
