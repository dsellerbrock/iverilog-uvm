/*
 * Copyright (c) 2016-2025 Stephen Williams (steve@icarus.com)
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

# include  "vvp_priv.h"
# include  <assert.h>
# include  <stdlib.h>
# include  <string.h>


/*
 * This function draws a BUFT to drive a constant delay value.
 */
static char* draw_const_net(const void*ptr, const char*suffix, uint64_t value)
{
      char tmp[64];
      char c4_value[69];
      unsigned idx;
      c4_value[0] = 'C';
      c4_value[1] = '4';
      c4_value[2] = '<';
      for (idx = 0; idx < 64; idx += 1) {
	    c4_value[66-idx] = (value & 1) ? '1' : '0';
	    value >>= 1;
      }
      c4_value[67] = '>';
      c4_value[68] = 0;

	/* Make the constant an argument to a BUFT, which is
	   what we use to drive the value. */
      fprintf(vvp_out, "L_%p/%s .functor BUFT 1, %s, C4<0>, C4<0>, C4<0>;\n",
	      ptr, suffix, c4_value);
      snprintf(tmp, sizeof tmp, "L_%p/%s", ptr, suffix);
      return strdup(tmp);
}

static void draw_delay_member_path(ivl_expr_t member)
{
      ivl_signal_t sig = ivl_expr_signal(member);
      if (!sig) {
	    ivl_expr_t base = ivl_expr_oper2(member);
	    if (ivl_expr_type(base) == IVL_EX_PROPERTY) {
		  draw_delay_member_path(base);
		  fputc(',', vvp_out);
	    } else {
		  assert(ivl_expr_type(base) == IVL_EX_SIGNAL);
		  sig = ivl_expr_signal(base);
	    }
      }
      if (sig)
	    fprintf(vvp_out, "v%p_0 [", sig);
      fprintf(vvp_out, "%d", ivl_expr_property_idx(member));
}

static void draw_member_delay(const void*ptr, unsigned width, const char*input,
			      ivl_expr_t*delays, unsigned whole_vector,
			      const char*output_suffix)
{
      const char*signals[3] = {0, 0, 0};
      for (unsigned idx = 0; idx < 3; idx += 1) {
	    ivl_expr_t exp = delays[idx];
	    if (exp && ivl_expr_type(exp) == IVL_EX_SIGNAL) {
		  ivl_signal_t sig = ivl_expr_signal(exp);
		  assert(ivl_signal_dimensions(sig) == 0);
		  signals[idx] = draw_net_input(ivl_signal_nex(sig, 0));
	    }
      }

      fprintf(vvp_out, "L_%p%s .delay/member %u, %u, %s",
	      ptr, output_suffix, width, whole_vector, input);
      for (unsigned idx = 0; idx < 3; idx += 1) {
	    ivl_expr_t exp = delays[idx];
	    fputs(", ", vvp_out);
	    if (!exp) {
		  fputc('-', vvp_out);
	    } else if (signals[idx]) {
		  fprintf(vvp_out, "%s %d", signals[idx], !!ivl_expr_signed(exp));
	    } else if (ivl_expr_type(exp) == IVL_EX_PROPERTY) {
		  draw_delay_member_path(exp);
		  unsigned type = ivl_expr_value(exp) == IVL_VT_REAL
			? 2 : !!ivl_expr_signed(exp);
		  fprintf(vvp_out, "] %u", type);
	    } else {
		  assert(number_is_immediate(exp, 64, 0));
		  fprintf(vvp_out, "%" PRIu64, get_number_immediate64(exp));
	    }
      }
      fputs(";\n", vvp_out);
}

/*
 * Draw the appropriate delay statement.
 */
void draw_delay_with_suffix(const void*ptr, unsigned wid, const char*input, ivl_expr_t rise_exp,
		ivl_expr_t fall_exp, ivl_expr_t decay_exp,
		unsigned per_bit, unsigned whole_vector, const char*output_suffix)
{
      char tmp[64];
      assert(!(per_bit && whole_vector));
      const char*mode = per_bit ? "/v" : whole_vector ? "/w" : "";
      if (input == 0) {
	    snprintf(tmp, sizeof tmp, "L_%p/d", ptr);
	    input = tmp;
      }

      ivl_expr_t delays[] = {rise_exp, fall_exp, decay_exp};
      for (unsigned idx = 0; idx < 3; idx += 1) {
	    if (delays[idx] && ivl_expr_type(delays[idx]) == IVL_EX_PROPERTY) {
		  assert(!per_bit);
		  draw_member_delay(ptr, wid, input, delays, whole_vector,
				    output_suffix);
		  return;
	    }
      }

	/* If the delays are all constants then process them here. */
      if (number_is_immediate(rise_exp, 64, 0) &&
	  number_is_immediate(fall_exp, 64, 0) &&
	  number_is_immediate(decay_exp, 64, 0)) {

	    assert(! number_is_unknown(rise_exp));
	    assert(! number_is_unknown(fall_exp));
	    assert(! number_is_unknown(decay_exp));

	    fprintf(vvp_out, "L_%p%s .delay%s %u "
			     "(%" PRIu64 ",%" PRIu64 ",%" PRIu64 ") %s;\n",
			     ptr, output_suffix, mode, wid,
			     get_number_immediate64(rise_exp),
			     get_number_immediate64(fall_exp),
			     get_number_immediate64(decay_exp),
			     input);

	/* For a variable delay we indicate only two delays by setting the
	 * decay time to zero. */
      } else {
	    char*rise_const = 0;
	    char*fall_const = 0;
	    char*decay_const = 0;
	    const char*rise_str;
	    const char*fall_str;
	    const char*decay_str;

	    if (number_is_immediate(rise_exp, 64, 0)) {
		  uint64_t value = get_number_immediate64(rise_exp);
		  rise_str = rise_const = draw_const_net(ptr, "tr", value);
	    } else {
		  ivl_signal_t sig = ivl_expr_signal(rise_exp);
		  assert(sig && ivl_signal_dimensions(sig) == 0);
		  rise_str = draw_net_input(ivl_signal_nex(sig,0));
	    }

	    if (number_is_immediate(fall_exp, 64, 0)) {
		  uint64_t value = get_number_immediate64(fall_exp);
		  fall_str = fall_const = draw_const_net(ptr, "tf", value);
	    } else {
		  ivl_signal_t sig = ivl_expr_signal(fall_exp);
		  assert(sig && ivl_signal_dimensions(sig) == 0);
		  fall_str = draw_net_input(ivl_signal_nex(sig,0));
	    }

	    if (decay_exp == 0) {
		  decay_str = "0";
	    } else if (number_is_immediate(decay_exp, 64, 0)) {
		  uint64_t value = get_number_immediate64(decay_exp);
		  decay_str = decay_const = draw_const_net(ptr, "td", value);
	    } else {
		  ivl_signal_t sig = ivl_expr_signal(decay_exp);
		  assert(sig && ivl_signal_dimensions(sig) == 0);
		  decay_str = draw_net_input(ivl_signal_nex(sig,0));
	    }

	    fprintf(vvp_out, "L_%p%s .delay%s %u %s, %s, %s, %s;\n",
		    ptr, output_suffix, mode, wid, input,
		    rise_str, fall_str, decay_str);

	    free(rise_const);
	    free(fall_const);
	    free(decay_const);
      }
}

void draw_delay(const void*ptr, unsigned wid, const char*input, ivl_expr_t rise_exp,
                ivl_expr_t fall_exp, ivl_expr_t decay_exp,
                unsigned per_bit, unsigned whole_vector)
{
      draw_delay_with_suffix(ptr, wid, input, rise_exp, fall_exp, decay_exp,
                             per_bit, whole_vector, "");
}

/* A continuous assignment reads dynamic delays when its RHS changes.
 * Emit one typed evaluation thunk for each distinct dynamic operand. */
void draw_sampled_delay(ivl_net_logic_t lptr, unsigned wid,
			const char*output_suffix)
{
      unsigned saved_local_count = local_count;
      ivl_expr_t exprs[3];
      unsigned labels[3];
      unsigned idx, prev;

      assert(!ivl_logic_delay_is_per_bit(lptr));
      local_count = 0;
      for (idx = 0; idx < 3; idx += 1) {
	    exprs[idx] = ivl_logic_delay(lptr, idx);
	    if (!exprs[idx] || number_is_immediate(exprs[idx], 64, 0))
		  continue;
	    for (prev = 0; prev < idx && exprs[prev] != exprs[idx]; prev += 1)
		  ;
	    if (prev < idx) {
		  labels[idx] = labels[prev];
		  continue;
	    }
	    labels[idx] = local_count++;
	    fprintf(vvp_out, "T_%u.%u ;\n", thread_count, labels[idx]);
	    if (ivl_expr_value(exprs[idx]) == IVL_VT_REAL)
		  draw_eval_real(exprs[idx]);
	    else
		  draw_eval_vec4(exprs[idx]);
	    fprintf(vvp_out, "    %%end;\n");
      }

      fprintf(vvp_out, "L_%p%s .delay/e %u %u L_%p/d", lptr, output_suffix,
	      wid, ivl_logic_delay_is_whole_vector(lptr), lptr);
      for (idx = 0; idx < 3 && exprs[idx]; idx += 1) {
	    if (number_is_immediate(exprs[idx], 64, 0))
		  fprintf(vvp_out, ", %" PRIu64, get_number_immediate64(exprs[idx]));
	    else
		  fprintf(vvp_out, ", \"%c\" T_%u.%u",
			  ivl_expr_value(exprs[idx]) == IVL_VT_REAL ? 'r' : 'v',
			  thread_count, labels[idx]);
      }
      fprintf(vvp_out, ";\n");
      thread_count += 1;
      local_count = saved_local_count;
}
