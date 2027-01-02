/*
 * Copyright (c) 2001-2025 Stephen Williams (steve@icarus.com)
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
# include  "vpi_user.h"
# include  "sv_vpi_user.h"
# include  <stdlib.h>
# include  <math.h>
# include  <string.h>
# include  <inttypes.h>
# include  <assert.h>
# include  <ctype.h>
# include  "ivl_alloc.h"

struct deferred_array_decl_s {
      ivl_signal_t sig;
      unsigned needed : 1;
      unsigned emitted : 1;
      struct deferred_array_decl_s*next;
};

static struct deferred_array_decl_s*deferred_array_decls = 0;

static struct deferred_array_decl_s*find_deferred_array_decl_(ivl_signal_t sig)
{
      struct deferred_array_decl_s*cur;

      for (cur = deferred_array_decls ; cur ; cur = cur->next)
	    if (cur->sig == sig)
		  return cur;

      cur = calloc(1, sizeof(*cur));
      cur->sig = sig;
      cur->next = deferred_array_decls;
      deferred_array_decls = cur;
      return cur;
}

static void note_array_signal_emitted_(ivl_signal_t sig)
{
      if (!sig || ivl_signal_dimensions(sig) == 0)
	    return;

      find_deferred_array_decl_(sig)->emitted = 1;
}

void note_array_signal_use(ivl_signal_t sig)
{
      if (!sig || ivl_signal_dimensions(sig) == 0)
	    return;

      find_deferred_array_decl_(sig)->needed = 1;
}

/*
 *  Escape non-symbol characters in ids, and quotes in strings.
 */

__inline__ static char hex_digit(unsigned i)
{
      i &= 0xf;
      return i>=10 ? i-10+'A' : i+'0';
}

const char *vvp_mangle_id(const char *id)
{
      static char *out = 0x0;
      static size_t out_len;

      int nesc = 0;
      int iout = 0;
      const char *inp = id;

      const char nosym[] = "!\"#%&'()*+,-/:;<=>?@[\\]^`{|}~";

      const char *se = strpbrk(inp, nosym);
      if (!se)
	    return id;

      do {
	    int n = se - inp;
	    unsigned int nlen = strlen(id) + 4*(++nesc) + 1;
	    if (out_len < nlen) {
		  out = realloc(out, nlen);
		  out_len = nlen;
	    }
	    if (n) {
		  strncpy(out+iout, inp, n);
		  iout += n;
	    }
	    inp += n+1;
	    out[iout++] = '\\';
	    switch (*se) {
		case '\\':
		case '/':
		case '<':
		case '>':
		  out[iout++] = *se;
		  break;
		default:
		  out[iout++] = 'x';
		  out[iout++] = hex_digit(*se >> 4);
		  out[iout++] = hex_digit(*se);
		  break;
	    }

	    se = strpbrk(inp, nosym);
      } while (se);

      strcpy(out+iout, inp);
      return out;
}

const char *vvp_mangle_name(const char *id)
{
      static char *out = 0x0;
      static size_t out_len;

      int nesc = 0;
      int iout = 0;
      const char *inp = id;

      const char nosym[] = "\"\\";

      const char *se = strpbrk(inp, nosym);
      if (!se)
	    return id;

      do {
	    int n = se - inp;
	    unsigned int nlen = strlen(id) + 2*(++nesc) + 1;
	    if (out_len < nlen) {
		  out = realloc(out, nlen);
		  out_len = nlen;
	    }
	    if (n) {
		  strncpy(out+iout, inp, n);
		  iout += n;
	    }
	    inp += n+1;
	    out[iout++] = '\\';
	    out[iout++] = *se;

	    se = strpbrk(inp, nosym);
      } while (se);

      strcpy(out+iout, inp);
      return out;
}

static ivl_signal_t signal_of_nexus(ivl_nexus_t nex, unsigned*word)
{
      unsigned idx;
      ivl_signal_t match = 0;
      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
            ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
            ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
            if (sig == 0)
                  continue;
            if (ivl_signal_local(sig))
                  continue;
            *word = ivl_nexus_ptr_pin(ptr);
            match = sig;
      }

      return match;
}

static ivl_signal_t signal_of_nexus_in_scope(ivl_nexus_t nex, ivl_scope_t scope,
                                             unsigned*word, ivl_variable_type_t data_type)
{
      unsigned idx;
      ivl_signal_t match = 0;
      for (idx = 0 ; idx < ivl_nexus_ptrs(nex) ; idx += 1) {
            ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
            ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
            if (sig == 0)
                  continue;
            if (ivl_signal_scope(sig) != scope)
                  continue;
            if ((data_type != IVL_VT_NO_TYPE) && (ivl_signal_data_type(sig) != data_type))
                  continue;
            *word = ivl_nexus_ptr_pin(ptr);
            match = sig;
      }

      return match;
}

unsigned width_of_nexus(ivl_nexus_t nex)
{
      unsigned idx;

      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig != 0)
		  return ivl_signal_width(sig);
      }

      return 0;
}

ivl_variable_type_t data_type_of_nexus(ivl_nexus_t nex)
{
      unsigned idx;
      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig != 0)
		  return ivl_signal_data_type(sig);
      }

	/* shouldn't happen! */
      return IVL_VT_NO_TYPE;
}


static ivl_nexus_ptr_t ivl_logic_pin_ptr(ivl_net_logic_t net, unsigned pin)
{
      ivl_nexus_t nex = ivl_logic_pin(net, pin);
      unsigned idx;

      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_net_logic_t tmp = ivl_nexus_ptr_log(ptr);
	    if (tmp == 0)
		  continue;
	    if (tmp != net)
		  continue;
	    if (ivl_nexus_ptr_pin(ptr) != pin)
		  continue;

	    return ptr;
      }
      assert(0);
      return 0;
}

#if 0
const char*drive_string(ivl_drive_t drive)
{
      switch (drive) {
	  case IVL_DR_HiZ:
	    return "";
	  case IVL_DR_SMALL:
	    return "sm";
	  case IVL_DR_MEDIUM:
	    return "me";
	  case IVL_DR_WEAK:
	    return "we";
	  case IVL_DR_LARGE:
	    return "la";
	  case IVL_DR_PULL:
	    return "pu";
	  case IVL_DR_STRONG:
	    return "";
	  case IVL_DR_SUPPLY:
	    return "su";
      }

      return "";
}
#endif


/*
 * The draw_scope function draws the major functional items within a
 * scope. This includes the scopes themselves, of course. All the
 * other functions in this file are in support of that task.
 */


/*
 * NEXUS
 * ivl builds up the netlist into objects connected together by
 * ivl_nexus_t objects. The nexus receives all the drivers of the
 * point in the net and resolves the value. The result is then sent to
 * all the nets that are connected to the nexus. The nets, then, are
 * read to get the value of the nexus.
 *
 * NETS
 * Nets are interesting and special, because a nexus may be connected
 * to several of them at once. This can happen, for example, as an
 * artifact of module port connects, where the inside and the outside
 * of the module are connected through an in-out port. (In fact, ivl
 * will simply connect signals that are bound through a port, because
 * the input/output/inout properties are enforced as compile time.)
 *
 * This case is handled by choosing one to receive the value of the
 * nexus. This one then feeds to another net at the nexus, and so
 * on. The last net is selected as the output of the nexus.
 */

/*
 * When checking if we can elide a buffer we need to keep the buffer
 * if both the input and output for the buffer are connected only
 * to netlist signals. This routine performs this check on the
 * given nexus.
 */
static unsigned is_netlist_signal(const ivl_net_logic_t net, ivl_nexus_t nex)
{
      unsigned idx, rtn;

	/* Assume that this is a netlist signal. */
      rtn = 1;

      for (idx = 0; idx < ivl_nexus_ptrs(nex); idx += 1) {
	    ivl_nexus_ptr_t nptr;
	    ivl_signal_t sptr;

	    nptr = ivl_nexus_ptr(nex, idx);

	      /* Skip a pointer to the buffer we're checking. */
            if (ivl_nexus_ptr_log(nptr) == net) continue;

	      /* Check to see if this is a netlist signal. */
	    sptr = ivl_nexus_ptr_sig(nptr);
	    if (sptr && !ivl_signal_local(sptr)) continue;

	      /* If we get here then this is not just a netlist signal. */
	    rtn = 0;
	    break;
      }

      return rtn;
}

int signal_is_function_result(ivl_signal_t sig)
{
      if (!sig) return 0;
      ivl_scope_t scope = ivl_signal_scope(sig);

      /* A constructor returns its receiver, which is an input port. */
      return ivl_scope_type(scope) == IVL_SCT_FUNCTION
	  && ivl_scope_ports(scope) > 0
	  && ivl_scope_port(scope, 0) == sig
	  && ivl_signal_port(sig) != IVL_SIP_INPUT;
}

int signal_is_materialized_return(ivl_signal_t sig)
{
      return signal_is_function_result(sig)
	  && ivl_signal_dimensions(sig) == 0
	  && (ivl_signal_data_type(sig) == IVL_VT_BOOL
	      || ivl_signal_data_type(sig) == IVL_VT_LOGIC)
	  && ivl_signal_attr(sig, "_ivl_materialize_return") != 0;
}

/* Return variables backed by the call stack can omit ordinary signal storage. */
int signal_is_return_value(ivl_signal_t sig)
{
      return signal_is_function_result(sig) && !signal_is_materialized_return(sig);
}

/* Whether draw_reg_in_scope or draw_net_in_scope defines the VPI handle
   "v%p_0" for this signal. A signal the scope drawing omits has no VPI
   object, so a relation that would name it must not be emitted.
   This mirrors the elision cases in those two functions. */
int signal_has_vpi_handle(ivl_signal_t sig)
{
      ivl_variable_type_t type;

      if (!sig) return 0;
      if (ivl_signal_type(sig) == IVL_SIT_REG) {
            type = ivl_signal_data_type(sig);
            if (ivl_signal_dimensions(sig) == 0 && signal_is_return_value(sig)
                && (type == IVL_VT_REAL || type == IVL_VT_STRING
                    || type == IVL_VT_LOGIC || type == IVL_VT_BOOL))
                  return 0;
            return 1;
      }
      /* A local/automatic net is elided: it has no storage of its own. */
      if (ivl_signal_dimensions(sig) == 0 && ivl_signal_local(sig)
          && ivl_scope_is_auto(ivl_signal_scope(sig)))
            return 0;
      return 1;
}

/*
 * This tests a bufz device against an output receiver, and determines
 * if the device can be skipped. If this function returns false, then a
 * gate will be generated for this node. Otherwise, the code generator
 * will connect its input to its output and skip the gate.
 */
int can_elide_bufz(ivl_net_logic_t net, ivl_nexus_ptr_t nptr)
{
	// If bufz is a module input/output buffer do not elide
      if (ivl_logic_port_buffer(net)) return 0;

      ivl_nexus_t in_n, out_n;
      unsigned idx;

	/* These are the drives we expect. */
      ivl_drive_t dr0 = ivl_nexus_ptr_drive0(nptr);
      ivl_drive_t dr1 = ivl_nexus_ptr_drive1(nptr);
      int drive_count = 0;

	/* If the gate carries a delay, it must remain. */
      if (ivl_logic_delay(net, 0) != 0)
	    return 0;

	/* The driver of an undelayed assignment from a whole packed
	   variable stages a time-zero Active delivery (IEEE
	   1800-2017/2023 4.9.1, 9.4.2), so it must remain. */
      if (ivl_logic_active_preload(net))
	    return 0;

	/* If the input is connected to the output, then do not elide
	   the gate. This is some sort of cycle. */
      if (ivl_logic_pin(net, 0) == ivl_logic_pin(net, 1))
	    return 0;

      in_n = ivl_logic_pin(net, 1);
      for (idx = 0 ;  idx < ivl_nexus_ptrs(in_n) ;  idx += 1) {
	    ivl_nexus_ptr_t in_np = ivl_nexus_ptr(in_n, idx);
	    if (ivl_nexus_ptr_log(in_np) == net)
		  continue;

            /* A select may carry input strength; the BUFZ establishes
               the continuous assignment's own drive strength. */
            ivl_lpm_t lpm = ivl_nexus_ptr_lpm(in_np);
            if (lpm && ivl_lpm_type(lpm) == IVL_LPM_PART_VP)
                  return 0;

	      /* If the driver for the source does not match the
		 expected drive, then we need to keep the bufz. This
		 test also catches the case that the input device is
		 really also an input, as that device will have a
		 drive of HiZ. We need to keep BUFZ devices in that
		 case in order to prevent back-flow of data. */
	    if (ivl_nexus_ptr_drive0(in_np) != dr0)
		  return 0;
	    if (ivl_nexus_ptr_drive1(in_np) != dr1)
		  return 0;

	    drive_count += 1;
      }

	/* If the BUFZ input has multiple drivers on its input, then
	   we need to keep this device in order to hide the
	   resolution. */
      if (drive_count != 1)
	    return 0;

	/* If the BUFZ output is connected to a net that is subject
	   to a force statement, we need to keep the BUFZ to prevent
	   back-flow of the forced value. */
      out_n = ivl_logic_pin(net, 0);
      for (idx = 0 ;  idx < ivl_nexus_ptrs(out_n) ;  idx += 1) {
	    ivl_nexus_ptr_t out_np = ivl_nexus_ptr(out_n, idx);
	    ivl_signal_t out_sig = ivl_nexus_ptr_sig(out_np);
	    if (out_sig && ivl_signal_forced_net(out_sig))
		  return 0;
      }

	/* If both the input and output are netlist signal then we cannot
	   elide a BUFZ since it represents a continuous assignment. */
      if (is_netlist_signal(net, ivl_logic_pin(net, 0)) &&
          is_netlist_signal(net, ivl_logic_pin(net, 1)) &&
          (ivl_logic_type(net) == IVL_LO_BUFZ)) {
	     return 0;
      }

      return 1;
}

char* draw_Cr_to_string(double value)
{
      char tmp[256];

      uint64_t mant = 0;
      int sign, expo, vexp;
      double fract;

      if (isinf(value)) {
	    if (value > 0)
		  snprintf(tmp, sizeof(tmp), "Cr<m0g3fff>");
	    else
		  snprintf(tmp, sizeof(tmp), "Cr<m0g7fff>");
	    return strdup(tmp);
      }
      if (value != value) {
	    snprintf(tmp, sizeof(tmp), "Cr<m1g3fff>");
	    return strdup(tmp);
      }

      sign = 0;
      if (value < 0.0 || (value == 0.0 && 1.0/value < 0.0)) {
	    sign = 0x4000;
	    value *= -1;
      }

      fract = frexp(value, &expo);
      fract = ldexp(fract, 63);
      mant = fract;
      expo -= 63;

      vexp = expo + 0x1000;
      assert(vexp >= 0);
      assert(vexp < 0x2000);
      vexp += sign;

      snprintf(tmp, sizeof(tmp), "Cr<m%" PRIx64 "g%x>", mant, vexp);
      return strdup(tmp);
}

static int is_struct_member_projection(ivl_nexus_t nex)
{
      if (!nex)
            return 0;
      for (unsigned idx = 0; idx < ivl_nexus_ptrs(nex); idx += 1) {
            ivl_lpm_t lpm = ivl_nexus_ptr_lpm(ivl_nexus_ptr(nex, idx));
            if (lpm && ivl_lpm_type(lpm) == IVL_LPM_VIF_PROXY
                && ivl_lpm_q(lpm) == nex
                && ivl_lpm_vif_struct_leaf_type(lpm) != IVL_VT_NO_TYPE)
                  return 1;
      }
      return 0;
}

const char*draw_input_from_net(ivl_nexus_t nex, ivl_scope_t scope)
{
      static char result[32];
      static int trace_event_input = -1;
      unsigned word;
      ivl_signal_t sig = 0;
      unsigned idx;
      if (trace_event_input < 0) {
            const char*env = getenv("IVL_EVENT_INPUT_TRACE");
            trace_event_input = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      if (trace_event_input) {
            fprintf(stderr, "trace event-input nex=%p ptrs=%u\n",
                    (void*)nex, ivl_nexus_ptrs(nex));
            for (idx = 0 ; idx < ivl_nexus_ptrs(nex) ; idx += 1) {
                  ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
                  ivl_signal_t trace_sig = ivl_nexus_ptr_sig(ptr);
                  fprintf(stderr,
                          "  ptr[%u] sig=%p name=%s scope=%s local=%d dtype=%d pin=%u log=%p\n",
                          idx,
                          (void*)trace_sig,
                          trace_sig ? ivl_signal_basename(trace_sig) : "-",
                          trace_sig ? ivl_scope_name(ivl_signal_scope(trace_sig)) : "-",
                          trace_sig ? ivl_signal_local(trace_sig) : -1,
                          trace_sig ? ivl_signal_data_type(trace_sig) : -1,
                          ivl_nexus_ptr_pin(ptr),
                          (void*)ivl_nexus_ptr_log(ptr));
            }
      }
      if (scope != 0) {
            ivl_scope_t cur;
            for (cur = scope ; (sig == 0) && cur ; cur = ivl_scope_parent(cur))
                  sig = signal_of_nexus_in_scope(nex, cur, &word, IVL_VT_CLASS);
            for (cur = scope ; (sig == 0) && cur ; cur = ivl_scope_parent(cur))
                  sig = signal_of_nexus_in_scope(nex, cur, &word, IVL_VT_NO_TYPE);
      }
      for (idx = 0 ; (sig == 0) && (idx < ivl_nexus_ptrs(nex)) ; idx += 1) {
            ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
            ivl_signal_t local_sig = ivl_nexus_ptr_sig(ptr);
            if (local_sig == 0)
                  continue;
            if (!ivl_signal_local(local_sig))
                  continue;
            if (ivl_signal_data_type(local_sig) != IVL_VT_CLASS)
                  continue;
            word = ivl_nexus_ptr_pin(ptr);
            sig = local_sig;
            break;
      }
      if (sig == 0)
            sig = signal_of_nexus(nex, &word);
      if (sig == 0)
	    return draw_net_input(nex);
      if (ivl_signal_local(sig) && is_struct_member_projection(nex))
            return draw_net_input(nex);
      if (ivl_signal_type(sig)==IVL_SIT_REG && ivl_signal_dimensions(sig)>0)
	    return draw_net_input(nex);

	/* A local/automatic net is elided when the scope is drawn (see the
	   "Elide local/automatic net" case in draw_scope's net emission),
	   so nothing defines its "v%p_%u" label. An event that senses such a
	   net (e.g. a bit-select of an automatic vector, @(posedge x[i]),
	   which lowers to a synthesized local .part net) must therefore
	   reference the nexus driver (the .part functor) instead of the
	   absent net, matching the reference behaviour. Class/object signals
	   are exempt: value-change and virtual-interface events load them as
	   objects by their net name. */
      if (ivl_signal_local(sig) && ivl_scope_is_auto(ivl_signal_scope(sig))
	  && ivl_signal_data_type(sig) != IVL_VT_CLASS)
	    return draw_net_input(nex);

      snprintf(result, sizeof result, "v%p_%u", sig, word);
      return result;
}

void draw_object_from_net(ivl_nexus_t nex, ivl_scope_t scope)
{
      ivl_signal_t sig = 0;
      unsigned word = 0;
      unsigned idx;

      /* Prefer the class signal in the lexical scope (or one of its
         parents), matching draw_input_from_net(). This matters when a port
         nexus also contains the actual interface instance handle. */
      if (scope != 0) {
            ivl_scope_t cur;
            for (cur = scope ; (sig == 0) && cur ; cur = ivl_scope_parent(cur))
                  sig = signal_of_nexus_in_scope(nex, cur, &word, IVL_VT_CLASS);
      }
      for (idx = 0 ; (sig == 0) && (idx < ivl_nexus_ptrs(nex)) ; idx += 1) {
            ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
            ivl_signal_t candidate = ivl_nexus_ptr_sig(ptr);
            if (!candidate || ivl_signal_data_type(candidate) != IVL_VT_CLASS)
                  continue;
            sig = candidate;
            word = ivl_nexus_ptr_pin(ptr);
      }

      if (sig && ivl_signal_dimensions(sig) > 0) {
            int index_reg = allocate_word();
              /* A nexus pin is already the canonical zero-based array word.
               * %load/obja uses that same storage address; adding the declared
               * base made nonzero-bound interface-port arrays read a nil slot. */
            fprintf(vvp_out, "    %%ix/load %d, %u, 0; vif array word\n",
                    index_reg, word);
            note_array_signal_use(sig);
            fprintf(vvp_out, "    %%load/obja v%p, %d;\n", sig, index_reg);
            clr_word(index_reg);
            return;
      }

      fprintf(vvp_out, "    %%load/obj %s;\n",
              draw_input_from_net(nex, scope));
}


static const char *local_flag_str( ivl_signal_t sig )
{
    return ivl_signal_local(sig)? "*" : "";
}

static const char *storage_flag_str(ivl_signal_t sig)
{
      switch (ivl_signal_lifetime(sig)) {
	  case IVL_VLT_STATIC:
	    return "!";
	  case IVL_VLT_AUTOMATIC:
	    return "^";
	  default:
	    return "";
      }
}

static void emit_declared_packed_dims_(ivl_signal_t sig, const char*suffix)
{
      unsigned rank = ivl_signal_interconnect_packed_rank(sig);
      unsigned dims = rank ? rank : ivl_signal_packed_dimensions(sig);
      if (dims == 0)
            return;
      fprintf(vvp_out, " .packed_dims v%p%s, \"", sig, suffix);
      for (unsigned idx = 0; idx < dims; idx += 1) {
            if (idx) fputc(',', vvp_out);
            int left, right;
            if (rank)
                  ivl_signal_interconnect_packed_bounds(sig, idx, &left, &right);
            else {
                  left = ivl_signal_packed_msb(sig, idx);
                  right = ivl_signal_packed_lsb(sig, idx);
            }
            fprintf(vvp_out, "%d:%d", left, right);
      }
      fprintf(vvp_out, "\";\n");
}

static void emit_unpacked_dims_(ivl_signal_t sig)
{
      unsigned dims = ivl_signal_dimensions(sig);
      if (dims == 0)
            return;
      fprintf(vvp_out, " .packed_dims v%p, \"U:", sig);
      for (unsigned idx = 0; idx < dims; idx += 1) {
            if (idx) fputc(',', vvp_out);
            fprintf(vvp_out, "%d:%d", ivl_signal_array_dim_msb(sig, idx),
                    ivl_signal_array_dim_lsb(sig, idx));
      }
      fprintf(vvp_out, "\";\n");
}

/*
 * .vartype <signal>, "<type>"; gives VPI (vpiTypespec) the enum or packed
 * struct/union type of a signal or the element type of an array.
 * .vartype <class>, <index>, "<type>";
 * describes a packed-struct property or its packed-struct leaf type.
 * The type string is
 *    type   ::= E<width>:<enum label> | S{member,...} | U{member,...}
 *             | V<msb>:<lsb> | B<msb>:<lsb>       (4-state / 2-state vector)
 *    member ::= <name>=<type>
 * Struct members are listed most significant first.
 */
struct vartype_note_s {
      ivl_signal_t sig;
      ivl_type_t type;
      char suffix[16];
};
static struct vartype_note_s*vartype_notes = 0;
static unsigned nvartype_notes = 0;

struct interconnect_vartype_note_s {
      ivl_signal_t sig;
      unsigned word;
      unsigned bit;
      ivl_type_t type;
      char**aliases;
      unsigned naliases;
};
static struct interconnect_vartype_note_s*interconnect_vartype_notes = 0;
static unsigned ninterconnect_vartype_notes = 0;

static void note_interconnect_leaf_vartypes(ivl_signal_t sig)
{
      unsigned count = ivl_signal_interconnect_leaf_types(sig);
      for (unsigned idx = 0; idx < count; idx += 1) {
            ivl_type_t type = ivl_signal_interconnect_leaf_type(sig, idx);
            if (!type) continue;
            unsigned word = 0, bit = 0;
            ivl_signal_interconnect_leaf_position(sig, idx, &word, &bit);
            unsigned naliases =
                  ivl_signal_interconnect_leaf_typedef_aliases(sig, idx);
            char**aliases = 0;
            if (naliases > 0) {
                  aliases = malloc(naliases * sizeof(*aliases));
                  if (!aliases) continue;
                  for (unsigned adx = 0; adx < naliases; adx += 1)
                        aliases[adx] = strdup(
			      ivl_signal_interconnect_leaf_typedef_alias(
				    sig, idx, adx));
            }
            interconnect_vartype_notes = realloc(interconnect_vartype_notes,
                  (ninterconnect_vartype_notes + 1) * sizeof(*interconnect_vartype_notes));
            interconnect_vartype_notes[ninterconnect_vartype_notes++] =
                  (struct interconnect_vartype_note_s){sig, word, bit, type,
							aliases, naliases};
      }
}

struct property_vartype_note_s {
      ivl_type_t classtype;
      ivl_type_t type;
      unsigned idx;
};
static struct property_vartype_note_s*property_vartype_notes = 0;
static unsigned nproperty_vartype_notes = 0;

struct expr_vartype_note_s {
      ivl_type_t type;
      char*text;
};
static struct expr_vartype_note_s*expr_vartype_notes = 0;
static unsigned nexpr_vartype_notes = 0;

void note_property_vartype(ivl_type_t classtype, unsigned idx)
{
      ivl_type_t type = ivl_type_prop_type(classtype, idx);
      if (type_is_fixed_uarray_property_(type))
	    type = ivl_type_element(type);
      ivl_type_t assoc_leaf = ivl_type_base(classtype) == IVL_VT_CLASS
	    ? assoc_property_packed_leaf_(type) : 0;
      if (assoc_leaf) {
	    type = assoc_leaf;
      } else {
	    if (ivl_type_base(type) == IVL_VT_QUEUE || ivl_type_base(type) == IVL_VT_DARRAY)
		  type = packed_struct_container_leaf_(type);
	    if (!type || (ivl_type_base(type) != IVL_VT_LOGIC
			  && ivl_type_base(type) != IVL_VT_BOOL))
		  return;
	    if (ivl_type_properties(type) == 0 || ivl_type_is_union(type))
		  return;
      }
      property_vartype_notes = realloc(property_vartype_notes,
            (nproperty_vartype_notes + 1) * sizeof(*property_vartype_notes));
      property_vartype_notes[nproperty_vartype_notes++] =
            (struct property_vartype_note_s){classtype, type, idx};
}

static int type_has_vartype_(ivl_type_t type)
{
      /* Class properties are emitted in .class metadata; they are not a
         struct/union typespec for an array of class handles. */
      return type && ivl_type_base(type) != IVL_VT_CLASS
          && (ivl_type_enum(type) || ivl_type_properties(type) > 0 ||
              ivl_type_typedef_vpi_type(type) == vpiTimeTypespec ||
              ivl_type_is_packed_array(type) ||
              (ivl_type_packed_dimensions(type) > 1
               && (ivl_type_base(type) == IVL_VT_LOGIC
                   || ivl_type_base(type) == IVL_VT_BOOL)));
}

static void note_signal_vartype_rec_(ivl_signal_t sig, ivl_type_t type,
                                     const char*suffix)
{
      vartype_notes = realloc(vartype_notes,
                              (nvartype_notes+1) * sizeof(*vartype_notes));
      vartype_notes[nvartype_notes].sig = sig;
      vartype_notes[nvartype_notes].type = type;
      snprintf(vartype_notes[nvartype_notes].suffix,
               sizeof vartype_notes[nvartype_notes].suffix, "%s", suffix);
      nvartype_notes += 1;
}

/* A scalar or single-range declaration whose type is a plain built-in
 * atom only needs a typespec when the declaration names its type. */
static int vartype_atom_kind_(ivl_type_t type)
{
      switch (ivl_type_typedef_vpi_type(type)) {
	  case vpiIntegerTypespec:
	  case vpiLongIntTypespec:
	  case vpiByteTypespec:
	  case vpiShortIntTypespec:
	  case vpiIntTypespec:
	    return ivl_type_packed_width(type) > 0;
	  case vpiLogicTypespec:
	  case vpiBitTypespec:
	    return ivl_type_packed_width(type) > 0;
	  default:
	    return 0;
      }
}

void note_signal_vartype(ivl_signal_t sig, const char*suffix)
{
      ivl_type_t declared_array = ivl_signal_declared_array_type(sig);
      if (declared_array) {
	    note_signal_vartype_rec_(sig, declared_array, suffix);
	    return;
      }
      ivl_type_t type = ivl_signal_net_type(sig);
      if (ivl_signal_dimensions(sig) == 0 && type &&
          (ivl_signal_data_type(sig) == IVL_VT_DARRAY ||
           ivl_signal_data_type(sig) == IVL_VT_QUEUE)) {
	    note_signal_vartype_rec_(sig, type, suffix);
	    return;
      }
      if (type && ivl_signal_dimensions(sig) == 0 &&
          ivl_signal_packed_dimensions(sig) > 1 &&
          ivl_type_typedef_vpi_type(type) == vpiArrayTypespec &&
          !ivl_type_is_packed_array(type))
	    type = ivl_type_element(type);
      if (!type_has_vartype_(type)
	  && !(ivl_signal_typedef_aliases(sig) > 0 && vartype_atom_kind_(type)))
	    return;
      note_signal_vartype_rec_(sig, type, suffix);
}

/* #4016 (part 1 of #3566): an ordinary scalar/vector net exposes its
   declared typespec (IEEE 1800-2017 37.16, 37.23; 2023 37.25) through the
   same deferred .vartype path used for enums and packed aggregates, with
   typedef aliases and the exact declared range. A dimensionless
   interconnect declaration (#3959, #4018) uses this path for the connected
   typespec; explicitly shaped interconnect declarations keep their own
   shape emission. */
void note_net_signal_vartype(ivl_signal_t sig, const char*suffix)
{
      if (ivl_signal_is_interconnect(sig) &&
          ivl_signal_interconnect_declared_shape(sig))
            return;
      ivl_type_t type = ivl_signal_net_type(sig);
      if (type_has_vartype_(type)) {
            note_signal_vartype_rec_(sig, type, suffix);
            return;
      }
      if (!type || ivl_type_enum(type) || ivl_type_properties(type) > 0 ||
          ivl_type_base(type) == IVL_VT_CLASS)
            return;
      switch (ivl_type_typedef_vpi_type(type)) {
          case vpiLogicTypespec:
          case vpiBitTypespec:
          case vpiIntegerTypespec:
          case vpiByteTypespec:
          case vpiShortIntTypespec:
          case vpiIntTypespec:
          case vpiLongIntTypespec:
                note_signal_vartype_rec_(sig, type, suffix);
                return;
          default:
                return;
      }
}

struct vartype_buf_s {
      char*text;
      size_t len, cap;
};

static void vartype_put_(struct vartype_buf_s*buf, const char*text)
{
      size_t add = strlen(text);
      if (buf->len + add + 1 > buf->cap) {
	    buf->cap = 2 * (buf->len + add + 1);
	    buf->text = realloc(buf->text, buf->cap);
      }
      memcpy(buf->text + buf->len, text, add + 1);
      buf->len += add;
}

/* N<len>:<name> -- a length-delimited typedef name. Quote backslashes
 * and double quotes for the enclosing VVP string literal; the lexer
 * unescapes only those two sequences before parse_vartype() reads it. */
static void vartype_put_name_(struct vartype_buf_s*buf, const char*name)
{
      size_t len;
      char tmp[32];
      if (!name || !*name) return;
      len = strlen(name);
      snprintf(tmp, sizeof tmp, "N%lu:", (unsigned long)len);
      vartype_put_(buf, tmp);
      while (*name) {
	    char one[2];
	    if (*name == '"' || *name == '\\') vartype_put_(buf, "\\");
	    one[0] = *name++;
	    one[1] = 0;
	    vartype_put_(buf, one);
      }
}

/* ?<kind><len>:<payload> -- an explicit unpacked-struct member default,
 * kept separately from the member's type. The payload is length-delimited
 * so strings and source text cannot terminate the aggregate descriptor. */
static int vartype_put_default_(struct vartype_buf_s*buf, ivl_expr_t value)
{
      char header[64];
      char*payload = 0;
      size_t len = 0;
      char kind = 0;
      if (!value) return 1;
      switch (ivl_expr_type(value)) {
	  case IVL_EX_NUMBER: {
		unsigned width = ivl_expr_width(value);
		const char*bits = ivl_expr_bits(value);
		if (!width || !bits) return 0;
		payload = malloc(width + 32);
		if (!payload) return 0;
		char*dp = payload + snprintf(payload, width + 32, "%u:%d:",
					     width, ivl_expr_signed(value) ? 1 : 0);
		for (unsigned bit = width; bit > 0; --bit)
		      *dp++ = bits[bit - 1];
		len = dp - payload;
		kind = 'I';
		break;
	  }
	  case IVL_EX_REALNUM: {
		payload = malloc(64);
		if (!payload) return 0;
		snprintf(payload, 64, "%.17g", ivl_expr_dvalue(value));
		len = strlen(payload);
		kind = 'R';
		break;
	  }
	  case IVL_EX_STRING: {
		const char*text = ivl_expr_string(value);
		if (!text) text = "";
		len = strlen(text);
		payload = strdup(text);
		if (!payload) return 0;
		kind = 'S';
		break;
	  }
	  case IVL_EX_NULL:
		payload = strdup("");
		if (!payload) return 0;
		kind = 'N';
		break;
	  case IVL_EX_ARRAY_PATTERN: {
		payload = draw_vpi_member_default_expr(value);
		if (!payload) return 0;
		len = strlen(payload);
		kind = 'P';
		break;
	  }
	  default:
		return 0;
      }
      snprintf(header, sizeof header, "?%c%lu:", kind, (unsigned long)len);
      vartype_put_(buf, header);
      for (size_t idx = 0; idx < len; idx += 1) {
	    if (payload[idx] == '"' || payload[idx] == '\\')
		  vartype_put_(buf, "\\");
	    char one[2] = { payload[idx], 0 };
	    vartype_put_(buf, one);
      }
      free(payload);
      return 1;
}

static unsigned vartype_spec_(struct vartype_buf_s*buf, ivl_type_t type,
			      bool allow_atom);
static unsigned vartype_spec_body_(struct vartype_buf_s*buf, ivl_type_t type,
				   bool allow_atom, bool emit_name);
static unsigned vartype_uarray_(struct vartype_buf_s*buf, ivl_type_t type,
				const char*const*chain, unsigned nchain);
static unsigned vartype_parray_(struct vartype_buf_s*buf, ivl_type_t type,
				const char*const*chain, unsigned nchain);
static unsigned vartype_named_leaf_(struct vartype_buf_s*buf, ivl_type_t type,
				    bool allow_atom,
				    const char*const*chain, unsigned nchain);

/* Append the type string for an element boundary. CHAIN, when present,
 * carries the lexical typedef names for this boundary, outermost first
 * and ending in the defining name. */
static unsigned vartype_named_leaf_(struct vartype_buf_s*buf, ivl_type_t type,
				    bool allow_atom,
				    const char*const*chain, unsigned nchain)
{
      if (nchain > 0) {
	    const char*own = chain[nchain - 1];
	    for (unsigned idx = 0; idx < nchain - 1; idx += 1) {
		  const char*alias = chain[idx];
		  if (!alias || (own && strcmp(alias, own) == 0)) continue;
		  vartype_put_name_(buf, alias);
	    }
	    vartype_put_name_(buf, own);
	    return vartype_spec_body_(buf, type, allow_atom, false);
      }
      return vartype_spec_body_(buf, type, allow_atom, true);
}

/* Emit one fixed unpacked-array dimension layer and recurse through its
 * element boundary so typedef names stay on the right dimension node. */
static unsigned vartype_uarray_(struct vartype_buf_s*buf, ivl_type_t type,
				const char*const*chain, unsigned nchain)
{
      char tmp[64];
      const char*own = nchain > 0 ? chain[nchain - 1]
				  : ivl_type_typedef_name(type);
      if (nchain > 0) {
	    for (unsigned idx = 0; idx < nchain - 1; idx += 1) {
		  const char*alias = chain[idx];
		  if (!alias || (own && strcmp(alias, own) == 0)) continue;
		  vartype_put_name_(buf, alias);
	    }
      }
      vartype_put_name_(buf, own);
      vartype_put_(buf, "R");
      unsigned dims = ivl_type_static_array_dimensions(type);
      for (unsigned idx = 0; idx < dims; idx += 1) {
	    if (idx) vartype_put_(buf, "|");
	    snprintf(tmp, sizeof tmp, "%d:%d",
		     ivl_type_static_array_dim_msb(type, idx),
		     ivl_type_static_array_dim_lsb(type, idx));
	    vartype_put_(buf, tmp);
      }
      vartype_put_(buf, ";");
      ivl_type_t elem = ivl_type_element(type);
      if (!elem) return 0;

      unsigned en = ivl_type_element_typedef_aliases(type);
      const char**edge = 0;
      if (en > 0) {
	    edge = malloc(en * sizeof(*edge));
	    if (!edge) return 0;
	    for (unsigned idx = 0; idx < en; idx += 1)
		  edge[idx] = ivl_type_element_typedef_alias(type, idx);
      }
      unsigned width;
      if (ivl_type_static_array_dimensions(elem) > 0)
	    width = vartype_uarray_(buf, elem, edge, en);
      else if (ivl_type_is_packed_array(elem))
	    width = vartype_parray_(buf, elem, edge, en);
      else
	    width = vartype_named_leaf_(buf, elem, true, edge, en);
      free(edge);
      return width;
}

/* Emit one packed-array dimension layer inside a fixed unpacked-array
 * declaration descriptor, preserving its own declared ranges and typedef
 * boundary before recursing to its element. */
static unsigned vartype_parray_(struct vartype_buf_s*buf, ivl_type_t type,
				const char*const*chain, unsigned nchain)
{
      char tmp[64];
      const char*own = nchain > 0 ? chain[nchain - 1]
				  : ivl_type_typedef_name(type);
      if (nchain > 0) {
	    for (unsigned idx = 0; idx < nchain - 1; idx += 1) {
		  const char*alias = chain[idx];
		  if (!alias || (own && strcmp(alias, own) == 0)) continue;
		  vartype_put_name_(buf, alias);
		}
      }
      vartype_put_name_(buf, own);
      unsigned dims = ivl_type_packed_array_dimensions(type);
      if (dims == 0) return 0;
      for (unsigned idx = 0; idx < dims; idx += 1) {
	    snprintf(tmp, sizeof tmp, "P%d:%d;",
		     ivl_type_packed_array_msb(type, idx),
		     ivl_type_packed_array_lsb(type, idx));
	    vartype_put_(buf, tmp);
      }
      ivl_type_t elem = ivl_type_element(type);
      if (!elem) return 0;

      unsigned en = ivl_type_element_typedef_aliases(type);
      const char**edge = 0;
      if (en > 0) {
	    edge = malloc(en * sizeof(*edge));
	    if (!edge) return 0;
	    for (unsigned idx = 0; idx < en; idx += 1)
		  edge[idx] = ivl_type_element_typedef_alias(type, idx);
      }
      unsigned width;
      if (ivl_type_is_packed_array(elem))
	    width = vartype_parray_(buf, elem, edge, en);
      else
	    width = vartype_named_leaf_(buf, elem, true, edge, en);
      free(edge);
      if (!width) return 0;
      unsigned long long total = width;
      for (unsigned idx = 0; idx < dims; idx += 1) {
	    long long left = ivl_type_packed_array_msb(type, idx);
	    long long right = ivl_type_packed_array_lsb(type, idx);
	    unsigned long long size = llabs(left - right) + 1;
	    if (!size || total > UINT_MAX / size) return 0;
	    total *= size;
      }
      return (unsigned)total;
}

/* Append the type string for TYPE and return its width. Return 0 for a
 * type it cannot describe: a member name that needs escaping, or an
 * enumeration that was not drawn. Packed tagged unions report their full
 * storage width separately from the payload widths of their members. */
static unsigned vartype_spec_(struct vartype_buf_s*buf, ivl_type_t type,
			      bool allow_atom)
{
      if (ivl_type_static_array_dimensions(type) > 0)
	    return vartype_uarray_(buf, type, 0, 0);
      if (ivl_type_is_packed_array(type))
	    return vartype_parray_(buf, type, 0, 0);
      return vartype_spec_body_(buf, type, allow_atom, true);
}

static unsigned vartype_spec_body_(struct vartype_buf_s*buf, ivl_type_t type,
				   bool allow_atom, bool emit_name)
{
      char tmp[64];
      ivl_enumtype_t enumtype = ivl_type_enum(type);
      int nmembers = ivl_type_properties(type);

	/* A declared built-in atom: its exact kind, width and signedness
	   (37.23 detail 1). Only the declared type of a variable uses this;
	   a struct member keeps its compact vector representation. */
      switch (allow_atom ? ivl_type_typedef_vpi_type(type) : 0) {
	  case vpiIntegerTypespec:
	  case vpiLongIntTypespec:
	  case vpiByteTypespec:
	  case vpiShortIntTypespec:
	  case vpiIntTypespec: {
		unsigned width = ivl_type_packed_width(type);
		if (width == 0) return 0;
		snprintf(tmp, sizeof tmp, "A%d:%u:%d",
			 ivl_type_typedef_vpi_type(type), width,
			 ivl_type_signed(type) ? 1 : 0);
		vartype_put_(buf, tmp);
		return width;
	  }
	    case vpiRealTypespec:
  case vpiShortRealTypespec:
	vartype_put_(buf, ivl_type_typedef_vpi_type(type)
				    == vpiShortRealTypespec ? "A626:1:0"
							     : "A637:1:0");
	return 1;
  case vpiStringTypespec:
	vartype_put_(buf, "A631:1:0");
	return 1;
  case vpiChandleTypespec:
	vartype_put_(buf, "A632:1:0");
	return 1;
  default:
    break;
      }

	/* Unpacked dynamic, queue and associative arrays carry their own
	   declared container kind and element type. A typed associative key
	   also carries its index typespec; wildcard keys do not. */
      ivl_variable_type_t base = ivl_type_base(type);
      if (base == IVL_VT_DARRAY) {
	    ivl_type_t elem = ivl_type_element(type);
	    if (!elem) return 0;
	    vartype_put_(buf, "d");
	    return vartype_spec_(buf, elem, true);
      }
      if (base == IVL_VT_QUEUE) {
	    ivl_type_t elem = ivl_type_element(type);
	    if (!elem) return 0;
	    if (ivl_type_queue_assoc_compat(type)) {
		  vartype_put_(buf, "a");
		  if (ivl_type_assoc_wildcard(type)) {
			vartype_put_(buf, "w");
		  } else {
			ivl_type_t index_type = ivl_type_assoc_index(type);
			if (!index_type) return 0;
			vartype_put_(buf, "t");
			if (!vartype_spec_(buf, index_type, true)) return 0;
		  }
		  return vartype_spec_(buf, elem, true);
	    }
	    vartype_put_(buf, "q");
	    return vartype_spec_(buf, elem, true);
      }

	/* A packed type, or an object-backed unpacked struct/union, has a type
	   string. A class also has properties, and one can hold a handle of its
	   own type: treating it as a struct would recurse without end. */
      bool unpacked_aggregate = ivl_type_base(type) == IVL_VT_NO_TYPE
				&& ivl_type_properties(type) > 0;
      if (ivl_type_base(type) != IVL_VT_LOGIC
	  && ivl_type_base(type) != IVL_VT_BOOL
	  && !unpacked_aggregate)
	    return 0;

	/* N<len>:<name> -- the typedef name (37.25 detail 1). */
      if (emit_name) vartype_put_name_(buf, ivl_type_typedef_name(type));

      if (ivl_type_typedef_vpi_type(type) == vpiTimeTypespec) {
	    vartype_put_(buf, ivl_type_signed(type) ? "Ts" : "T");
	    return 64;
      }

      if (enumtype) {
	    draw_enumeration_in_scope(enumtype);
	    snprintf(tmp, sizeof tmp, "E%u:enum%p", ivl_enum_width(enumtype),
	             enumtype);
	    vartype_put_(buf, tmp);
	    return ivl_enum_width(enumtype);
      }

      if (nmembers > 0) {
	    int idx;
	    unsigned width = 0;
	    const bool tagged_union = ivl_type_is_tagged_union(type) != 0;
	    const bool packed_tagged_union = tagged_union && !unpacked_aggregate;
	    unsigned storage_width = 0;
	    char open_buf[48];
	    const char*open = "S{";
	    if (tagged_union) {
		  if (unpacked_aggregate) {
			open = "t{";
		  } else {
			storage_width = ivl_type_packed_width(type);
			if (!storage_width) return 0;
			snprintf(open_buf, sizeof open_buf, "G%u{", storage_width);
			open = open_buf;
		  }
	    } else if (ivl_type_is_union(type)) {
		  if (!unpacked_aggregate && ivl_type_is_soft_union(type))
			open = "W{";
		  else
			open = unpacked_aggregate ? "u{" : "U{";
	    }
	    else if (unpacked_aggregate)
		  open = "s{";
	    vartype_put_(buf, open);
	    for (idx = 0 ; idx < nmembers ; idx += 1) {
		  const char*name = ivl_type_prop_name(type, idx);
		  const char*cp;
		  unsigned member_width;
		  ivl_type_t member_type = ivl_type_prop_type(type, idx);
		  for (cp = name ; *cp ; cp += 1)
			if (!(isalnum((unsigned char)*cp) || *cp == '_' || *cp == '$'))
			      return 0;
		  if (idx) vartype_put_(buf, ",");
		  vartype_put_(buf, name);
		  unsigned qual = ivl_type_prop_qual(type, idx);
		  if (qual & 16) vartype_put_(buf, "@c");
		  else if (qual & 8) vartype_put_(buf, "@r");
		  vartype_put_(buf, "=");
		  const char*member_own = ivl_type_typedef_name(member_type);
		  for (unsigned adx = 0
			     ; adx < ivl_type_prop_typedef_aliases(type, idx)
			     ; adx += 1) {
			const char*alias = ivl_type_prop_typedef_alias(type, idx, adx);
			if (member_own && alias && strcmp(member_own, alias) == 0)
			      continue;
			vartype_put_name_(buf, alias);
		  }
		  if (ivl_type_base(member_type) == IVL_VT_VOID) {
			if (!tagged_union) return 0;
			vartype_put_(buf, "Z");
			member_width = 0;
		  } else {
			member_width = vartype_spec_(buf, member_type, true);
			if (!member_width) return 0;
		  }
		  if (!vartype_put_default_(buf,
					 ivl_type_prop_default_expr(type, idx)))
			return 0;
		  if (!ivl_type_is_union(type)) width += member_width;
		  else if (member_width > width) width = member_width;
	    }
	    vartype_put_(buf, "}");
	    if (packed_tagged_union) {
		  if (storage_width < width) return 0;
		  return storage_width;
	    }
	    return width;
      }

	/* Any other packed type is a vector. Preserve each declared packed
	   dimension so vpiElemTypespec can remove the leftmost range. */
      vartype_put_(buf, ivl_type_base(type) == IVL_VT_BOOL ? "B" : "V");
      if (ivl_type_signed(type)) vartype_put_(buf, "s");
      { unsigned dims = ivl_type_packed_dimensions(type);
	if (dims == 0) {
	      vartype_put_(buf, "*");
	} else {
	      for (unsigned idx = 0; idx < dims; idx += 1) {
		    if (idx) vartype_put_(buf, "|");
		    snprintf(tmp, sizeof tmp, "%d:%d",
			     ivl_type_packed_msb(type, idx),
			     ivl_type_packed_lsb(type, idx));
		    vartype_put_(buf, tmp);
	      }
	}
      }
      return ivl_type_packed_width(type);
}

/* True when a parameter type needs the packed-array descriptor: a packed
 * array node (typedef dimensions over another type) or a vector with more
 * than one declared packed dimension. */
static bool packed_param_needs_spec_(ivl_type_t type)
{
      if (!type) return false;
      if (ivl_type_is_packed_array(type)) return true;
      return ivl_type_packed_dimensions(type) > 1;
}

/* Emit a parameter typespec descriptor that preserves each packed-array
 * range and typedef boundary. Leaf types reuse the ordinary vartype encoder. */
static unsigned param_packed_spec_(struct vartype_buf_s*buf, ivl_type_t type)
{
      char tmp[64];
      if (ivl_type_is_packed_array(type)) {
	    const char*own_name = ivl_type_typedef_name(type);
	    if (own_name) vartype_put_name_(buf, own_name);
	    unsigned dims = ivl_type_packed_array_dimensions(type);
	    if (dims == 0) return 0;
	    for (unsigned idx = 0; idx < dims; idx += 1) {
		  snprintf(tmp, sizeof tmp, "P%d:%d;",
			   ivl_type_packed_array_msb(type, idx),
			   ivl_type_packed_array_lsb(type, idx));
		  vartype_put_(buf, tmp);
	    }
	    ivl_type_t elem = ivl_type_element(type);
	    if (!elem) return 0;
	    unsigned elem_width = param_packed_spec_(buf, elem);
	    if (!elem_width) return 0;
	    unsigned long long total = elem_width;
	    for (unsigned idx = 0; idx < dims; idx += 1) {
		  long long left = ivl_type_packed_array_msb(type, idx);
		  long long right = ivl_type_packed_array_lsb(type, idx);
		  unsigned long long size = llabs(left - right) + 1;
		  if (!size || total > UINT_MAX / size) return 0;
		  total *= size;
	    }
	    return (unsigned)total;
      }
      unsigned dims = ivl_type_packed_dimensions(type);
      ivl_variable_type_t base = ivl_type_base(type);
      if ((base == IVL_VT_LOGIC || base == IVL_VT_BOOL) && dims > 1) {
	    const char*own_name = ivl_type_typedef_name(type);
	    if (own_name) vartype_put_name_(buf, own_name);
	    for (unsigned idx = 0; idx + 1 < dims; idx += 1) {
		  snprintf(tmp, sizeof tmp, "P%d:%d;",
			   ivl_type_packed_msb(type, idx),
			   ivl_type_packed_lsb(type, idx));
		  vartype_put_(buf, tmp);
	    }
	    vartype_put_(buf, base == IVL_VT_BOOL ? "B" : "V");
	    if (ivl_type_signed(type)) vartype_put_(buf, "s");
	    snprintf(tmp, sizeof tmp, "%d:%d",
		     ivl_type_packed_msb(type, dims - 1),
		     ivl_type_packed_lsb(type, dims - 1));
	    vartype_put_(buf, tmp);
	    return ivl_type_packed_width(type);
      }
      return vartype_spec_(buf, type, true);
}

/* One deferred definition per resolved struct type, shared by the live
 * select and stack handles that carry it. */
ivl_type_t note_packed_expr_vartype(ivl_type_t type, unsigned width)
{
      if (!type || !ivl_type_properties(type) || ivl_type_is_union(type) ||
          (ivl_type_base(type) != IVL_VT_LOGIC && ivl_type_base(type) != IVL_VT_BOOL) ||
          !width || width != ivl_type_packed_width(type))
	    return 0;
      for (unsigned idx = 0; idx < nexpr_vartype_notes; idx += 1)
	    if (expr_vartype_notes[idx].type == type) return type;

      struct vartype_buf_s buf = {0, 0, 0};
      if (vartype_spec_(&buf, type, true) != width) {
	    free(buf.text);
	    return 0;
      }
      expr_vartype_notes = realloc(expr_vartype_notes,
            (nexpr_vartype_notes + 1) * sizeof(*expr_vartype_notes));
      expr_vartype_notes[nexpr_vartype_notes++] =
            (struct expr_vartype_note_s){type, buf.text};
      return type;
}

/* The declared target type of an explicit cast, for vpiTypespec. */
ivl_type_t note_cast_expr_vartype(ivl_type_t type, unsigned width)
{
      (void)width;
      if (!type) return 0;
      for (unsigned idx = 0; idx < nexpr_vartype_notes; idx += 1)
	    if (expr_vartype_notes[idx].type == type) return type;

      struct vartype_buf_s buf = {0, 0, 0};
      if (!vartype_spec_(&buf, type, true)) {
	    free(buf.text);
	    return 0;
      }
      expr_vartype_notes = realloc(expr_vartype_notes,
            (nexpr_vartype_notes + 1) * sizeof(*expr_vartype_notes));
      expr_vartype_notes[nexpr_vartype_notes++] =
            (struct expr_vartype_note_s){type, buf.text};
      return type;
}

void emit_vartypes(void)
{
      unsigned idx;
      struct vartype_buf_s buf = { 0, 0, 0 };

      for (idx = 0 ; idx < nvartype_notes ; idx += 1) {
	    ivl_signal_t sig = vartype_notes[idx].sig;
	    ivl_type_t type = vartype_notes[idx].type;
	    buf.len = 0;
	    vartype_put_(&buf, "");
	    const bool array_word = ivl_signal_dimensions(sig) > 0 &&
		  vartype_notes[idx].suffix[0] != 0;
	    unsigned type_width;
	    if (ivl_type_static_array_dimensions(type) > 0) {
		  const char**chain = 0;
		  unsigned nchain = 0;
		  if (!array_word &&
		      !ivl_type_static_array_declarator_root(type)) {
			nchain = ivl_signal_typedef_aliases(sig);
			if (nchain > 0) {
			      chain = malloc(nchain * sizeof(*chain));
			      for (unsigned adx = 0; adx < nchain; adx += 1)
				    chain[adx] = ivl_signal_typedef_alias(sig, adx);
			}
		  }
		  type_width = vartype_uarray_(&buf, type, chain, nchain);
		  free(chain);
	    } else {
		  /* The typedef aliases the signal was declared with, outermost
		     first: each N prefix on an already named type is an alias. */
		  const char*own_name = ivl_type_typedef_name(type);
		  ivl_type_t leaf_type = type;
		  while (ivl_type_static_array_dimensions(leaf_type) > 0) {
			ivl_type_t elem = ivl_type_element(leaf_type);
			if (!elem) break;
			leaf_type = elem;
		  }
		  const char*leaf_name = ivl_type_typedef_name(leaf_type);
		  const bool container_type =
			ivl_type_base(type) == IVL_VT_DARRAY ||
			ivl_type_base(type) == IVL_VT_QUEUE;
		  if (container_type) {
			if (own_name) {
			      for (unsigned adx = 0; !array_word &&
				   adx < ivl_signal_typedef_aliases(sig); adx += 1) {
				    const char*alias = ivl_signal_typedef_alias(sig, adx);
				    if (!alias) continue;
				    if (strcmp(alias, own_name) == 0) break;
				    vartype_put_name_(&buf, alias);
			      }
			      vartype_put_name_(&buf, own_name);
			}
		  } else {
			for (unsigned adx = 0; !array_word &&
			     adx < ivl_signal_typedef_aliases(sig); adx += 1) {
			      const char*alias = ivl_signal_typedef_alias(sig, adx);
			      if (own_name && alias && strcmp(own_name, alias) == 0)
				    break; // the type and its element chain append lower names
			      if (leaf_name && alias && strcmp(leaf_name, alias) == 0)
				    break; // an element typedef does not name the array root
			      vartype_put_name_(&buf, alias);
			}
		  }
		  type_width = ivl_type_is_packed_array(type)
			    ? param_packed_spec_(&buf, type)
			    : vartype_spec_(&buf, type,
			        ivl_signal_typedef_aliases(sig) > 0);
	    }
	    int packed_aggregate = ivl_type_enum(type) ||
	                           ivl_type_properties(type) > 0;
	    if ((ivl_signal_dimensions(sig) == 0 &&
	         (ivl_signal_data_type(sig) == IVL_VT_DARRAY ||
	          ivl_signal_data_type(sig) == IVL_VT_QUEUE) && type_width > 0) ||
	        type_width == ivl_signal_width(sig) ||
	        (ivl_signal_dimensions(sig) == 0 &&
	         ivl_signal_data_type(sig) == IVL_VT_NO_TYPE && type_width > 0) ||
	        (packed_aggregate && ivl_signal_dimensions(sig) == 0 &&
	         ivl_signal_packed_dimensions(sig) > 1 && type_width > 0 &&
	         ivl_signal_width(sig) % type_width == 0))
		        fprintf(vvp_out, " .vartype v%p%s, \"%s\";\n", sig,
		          vartype_notes[idx].suffix, buf.text);
      }
      for (idx = 0; idx < ninterconnect_vartype_notes; idx += 1) {
	    const struct interconnect_vartype_note_s*note =
		  &interconnect_vartype_notes[idx];
	    ivl_signal_t sig = note->sig;
	    ivl_type_t type = note->type;
	    buf.len = 0;
	    vartype_put_(&buf, "");
	    const char*own_name = ivl_type_typedef_name(type);
	    for (unsigned adx = 0; adx < note->naliases; adx += 1) {
		  const char*alias = note->aliases[adx];
		  if (!alias) continue;
		  if (own_name && strcmp(own_name, alias) == 0) break;
		  vartype_put_name_(&buf, alias);
	    }
	    unsigned type_width = ivl_type_is_packed_array(type)
		  ? param_packed_spec_(&buf, type)
		  : vartype_spec_(&buf, type, note->naliases > 0);
	    unsigned leaf_width = ivl_signal_interconnect_packed_rank(sig)
		  ? 1 : ivl_signal_width(sig);
	    if (type_width && type_width == leaf_width)
		  fprintf(vvp_out, " .interconnect_vartype v%p_%u, %u, \"%s\";\n",
		          sig, note->word, note->bit, buf.text);
	    for (unsigned adx = 0; adx < note->naliases; adx += 1)
		  free(note->aliases[adx]);
	    free(note->aliases);
      }
      free(interconnect_vartype_notes);
      interconnect_vartype_notes = 0;
      ninterconnect_vartype_notes = 0;
      for (idx = 0 ; idx < nproperty_vartype_notes ; idx += 1) {
	    const struct property_vartype_note_s*note = &property_vartype_notes[idx];
	    buf.len = 0;
	    for (unsigned adx = 0
	         ; adx < ivl_type_prop_typedef_aliases(note->classtype, note->idx)
	         ; adx += 1)
		  vartype_put_name_(&buf,
		        ivl_type_prop_typedef_alias(note->classtype, note->idx, adx));
	    unsigned width = vartype_spec_(&buf, note->type, false);
	    if (width && width == ivl_type_packed_width(note->type))
		  fprintf(vvp_out, " .vartype C%p, %u, \"%s\";\n",
		          note->classtype, note->idx, buf.text);
      }
      for (idx = 0; idx < nexpr_vartype_notes; idx += 1) {
	    const struct expr_vartype_note_s*note = &expr_vartype_notes[idx];
	    fprintf(vvp_out, " .vartype/packed PT_%p, \"%s\";\n",
	            note->type, note->text);
	    free(note->text);
      }
      free(expr_vartype_notes);
      expr_vartype_notes = 0;
      nexpr_vartype_notes = 0;
      free(buf.text);
      free(vartype_notes);
      vartype_notes = 0;
      nvartype_notes = 0;
      free(property_vartype_notes);
      property_vartype_notes = 0;
      nproperty_vartype_notes = 0;
}

static void emit_signal_source_location_(ivl_signal_t sig, const char*suffix)
{
      const char*file = ivl_signal_file(sig);
      unsigned line = ivl_signal_lineno(sig);
      if (!file || !*file)
	    return;
      fprintf(vvp_out, "v%p%s .vpi_source_location %u %u;\n", sig, suffix,
	      ivl_file_table_index(file), line);
}

static const char *event_storage_flag_str(ivl_event_t event)
{
      switch (ivl_event_lifetime(event)) {
	  case IVL_VLT_STATIC:
	    return "!";
	  case IVL_VLT_AUTOMATIC:
	    return "^";
	  default:
	    return "";
      }
}

/*
 * This function draws a reg/int/variable in the scope. This is a very
 * simple device to draw as there are no inputs to connect so no need
 * to scan the nexus. We do have to account for the possibility that
 * the device is arrayed, though, by making a node for each array element.
 */
static void draw_reg_attributes(ivl_signal_t sig, const char*suffix)
{
      const struct ivl_decl_attr_s*attr;
      for (unsigned idx = 0; (attr = ivl_signal_decl_attr(sig, idx)); ++idx) {
	    ivl_expr_t value = attr->value;
	    fprintf(vvp_out, "    .attribute v%p%s, \"%s\" %u %u, ",
		    sig, suffix, vvp_mangle_name(attr->name),
		    ivl_file_table_index(attr->file), attr->lineno);
	    switch (ivl_expr_type(value)) {
		case IVL_EX_STRING:
		  fprintf(vvp_out, "\"%s\";\n", ivl_expr_string(value));
		  break;
		case IVL_EX_REALNUM: {
		  char*real = draw_Cr_to_string(ivl_expr_dvalue(value));
		  fprintf(vvp_out, "real %s;\n", real);
		  free(real);
		  break;
		}
		case IVL_EX_NUMBER: {
		  const char*kind = "vector";
		  switch (attr->integral_kind) {
		      case IVL_DECL_ATTR_VECTOR: break;
		      case IVL_DECL_ATTR_SCALAR: kind = "scalar"; break;
		      case IVL_DECL_ATTR_INTEGER: kind = "integer"; break;
		      case IVL_DECL_ATTR_TIME: kind = "time"; break;
		  }
		  fprintf(vvp_out, "%s %sC4<", kind, ivl_expr_signed(value) ? "+" : "");
		  const char*bits = ivl_expr_bits(value);
		  for (unsigned bit = ivl_expr_width(value); bit > 0; --bit)
			fputc(bits[bit-1], vvp_out);
		  fputs(">;\n", vvp_out);
		  break;
		}
		default:
		  assert(0);
	    }
      }
}

static void draw_scope_decl_attributes(ivl_scope_t net)
{
      const struct ivl_decl_attr_s*attr;
      for (unsigned idx = 0; (attr = ivl_scope_decl_attr(net, idx)); ++idx) {
	    ivl_expr_t value = attr->value;
	    fprintf(vvp_out, " .vpi_attribute S_%p, \"%s\" %u %u %u, ",
		    net, vvp_mangle_name(attr->name),
		    ivl_file_table_index(attr->file), attr->lineno,
		    attr->origin);
	    switch (ivl_expr_type(value)) {
		case IVL_EX_STRING:
		  fprintf(vvp_out, "\"%s\";\n", ivl_expr_string(value));
		  break;
		case IVL_EX_REALNUM: {
		  char*real = draw_Cr_to_string(ivl_expr_dvalue(value));
		  fprintf(vvp_out, "real %s;\n", real);
		  free(real);
		  break;
		}
		case IVL_EX_NUMBER: {
		  const char*kind = "vector";
		  switch (attr->integral_kind) {
		      case IVL_DECL_ATTR_VECTOR: break;
		      case IVL_DECL_ATTR_SCALAR: kind = "scalar"; break;
		      case IVL_DECL_ATTR_INTEGER: kind = "integer"; break;
		      case IVL_DECL_ATTR_TIME: kind = "time"; break;
		  }
		  fprintf(vvp_out, "%s %sC4<", kind, ivl_expr_signed(value) ? "+" : "");
		  const char*bits = ivl_expr_bits(value);
		  for (unsigned bit = ivl_expr_width(value); bit > 0; --bit)
			fputc(bits[bit-1], vvp_out);
		  fputs(">;\n", vvp_out);
		  break;
		}
		default:
		  assert(0);
	    }
      }
}

static void draw_reg_in_scope(ivl_signal_t sig)
{
      int msb;
      int lsb;
      switch (ivl_signal_packed_dimensions(sig)) {
	  case 0:
	    msb = 0;
	    lsb = 0;
	    break;
	  case 1:
	    msb = ivl_signal_packed_msb(sig, 0);
	    lsb = ivl_signal_packed_lsb(sig, 0);
	    break;
	  default:
	    msb = ivl_signal_width(sig) - 1;
	    lsb = 0;
	    break;
      }

	/* Special Case: If this variable is the return value of a function,
	   then it need not exist as an actual variable — the value is
	   delivered through the %ret machinery. EXCEPT when the return type
	   is an unpacked array: %ret has no array representation, so the
	   return signal must be emitted as a real array below; the function
	   body stores the elements into it and the caller copies them out
	   after the call (while the callee frame is still allocated). */
      if ((ivl_signal_data_type(sig)==IVL_VT_REAL)
	  && ivl_signal_dimensions(sig) == 0
	  && signal_is_return_value(sig)) {
	    fprintf(vvp_out, "; Variable %s is REAL return value of scope S_%p\n",
		    ivl_signal_basename(sig), ivl_signal_scope(sig));
	    return;
      }
      if ((ivl_signal_data_type(sig)==IVL_VT_STRING)
	  && ivl_signal_dimensions(sig) == 0
	  && signal_is_return_value(sig)) {
	    fprintf(vvp_out, "; Variable %s is string return value of scope S_%p\n",
		    ivl_signal_basename(sig), ivl_signal_scope(sig));
	    return;
      }
      if ((ivl_signal_data_type(sig)==IVL_VT_LOGIC)
	  && ivl_signal_dimensions(sig) == 0
	  && signal_is_return_value(sig)) {
	    fprintf(vvp_out, "; Variable %s is vec4 return value of scope S_%p\n",
		    ivl_signal_basename(sig), ivl_signal_scope(sig));
	    return;
      }
      if ((ivl_signal_data_type(sig)==IVL_VT_BOOL)
	  && ivl_signal_dimensions(sig) == 0
	  && signal_is_return_value(sig)) {
	    fprintf(vvp_out, "; Variable %s is bool return value of scope S_%p\n",
		    ivl_signal_basename(sig), ivl_signal_scope(sig));
	    return;
      }

	/* A `ref' formal (IEEE 1800-2017 13.5.2) is a name, not storage:
	   %ref/bind points it at the caller's variable and every access
	   is forwarded there. The core only marks a port IVL_SIP_REF
	   when it also emits the bind, so an unbound .ref cannot occur.

	   REAL and STRING formals need declaration keywords (.ref/real and
	   .ref/str,
	   R25 stretch): a real functor never implements the int/vec4
	   accessors (there is no meaningful width or bit for a real), only
	   real_value()/get_signal_value(), so the VPI handle vvp attaches
	   to it must be the real-flavored one (__vpiRealVar) rather than
	   the integer one plain .ref always requested -- see
	   compile_ref_variable_real() in vvp/words.cc. */
      if (ivl_signal_port(sig) == IVL_SIP_REF
	  && ivl_signal_data_type(sig) == IVL_VT_REAL) {
	    fprintf(vvp_out, "v%p_0 .ref/real %s\"%s\", %d %d;\n",
		    sig, local_flag_str(sig),
		    vvp_mangle_name(ivl_signal_basename(sig)), msb, lsb);
	    if (!ivl_signal_local(sig))
		  draw_reg_attributes(sig, "_0");
	    return;
      }
      if (ivl_signal_port(sig) == IVL_SIP_REF
	  && ivl_signal_data_type(sig) == IVL_VT_STRING) {
	    fprintf(vvp_out, "v%p_0 .ref/str %s\"%s\", %d %d;\n",
		    sig, local_flag_str(sig),
		    vvp_mangle_name(ivl_signal_basename(sig)), msb, lsb);
	    draw_reg_attributes(sig, "_0");
	    return;
      }
      if (ivl_signal_port(sig) == IVL_SIP_REF) {
	    fprintf(vvp_out, "v%p_0 %s %s\"%s\", %d %d;\n",
		    sig, ivl_signal_data_type(sig) == IVL_VT_BOOL ? ".ref/2s" : ".ref",
		    local_flag_str(sig),
		    vvp_mangle_name(ivl_signal_basename(sig)), msb, lsb);
	    if (!ivl_signal_local(sig))
		  draw_reg_attributes(sig, "_0");
	      /* A companion word in the same frame, for a call whose
		 actual cannot be named -- an array element, a class
		 property, a part select. Such a call copies the actual
		 into the companion, binds the formal to it, and copies
		 it back, which is the copy-in/copy-out those shapes had
		 before. It is per-frame like everything else here, so
		 recursion and concurrent calls each get their own.

		 A class-handle formal's companion has to be an object
		 variable (.var/cobj), not a vector reg: vvp_ref_signal_aa
		 answers the object accessor interface (get_object() and
		 friends), not the vec4 one, for a class-typed binding, and
		 a .var/2s companion would not carry the type the runtime's
		 class-cast/property opcodes expect. Every other type here
		 keeps the original vector companion. */
	    if (ivl_signal_data_type(sig) == IVL_VT_CLASS) {
		  ivl_type_t ref_type = ivl_signal_net_type(sig);
		  if (ref_type && ivl_type_base(ref_type) == IVL_VT_CLASS) {
			draw_class_in_scope(ref_type);
			fprintf(vvp_out, "v%p_R .var/cobj *%s\"%s$ref\", TC%p;\n",
				sig, storage_flag_str(sig),
				vvp_mangle_name(ivl_signal_basename(sig)),
				ref_type);
		  } else {
			fprintf(vvp_out, "v%p_R .var/cobj *%s\"%s$ref\";\n",
				sig, storage_flag_str(sig),
				vvp_mangle_name(ivl_signal_basename(sig)));
		  }
	    } else {
		  fprintf(vvp_out, "v%p_R .var/2s *%s\"%s$ref\", %d %d;\n",
			  sig, storage_flag_str(sig),
			  vvp_mangle_name(ivl_signal_basename(sig)), msb, lsb);
	    }
	    return;
      }

      const char *datatype_flag = ivl_signal_integer(sig) ? "/i" :
			       ivl_signal_signed(sig)? "/s" : "";
      const char *local_flag = local_flag_str(sig);
      const char *storage_flag = storage_flag_str(sig);
      const bool virtual_interface =
	    ivl_type_is_interface(ivl_signal_net_type(sig));
      int vector_dims = 1;

      if (ivl_signal_dimensions(sig) > 0)
	    note_array_signal_emitted_(sig);

      switch (ivl_signal_data_type(sig)) {
	  case IVL_VT_BOOL:
	    if (ivl_signal_signed(sig))
		  datatype_flag = "/2s";
	    else
		  datatype_flag = "/2u";
	    break;
	  case IVL_VT_REAL:
	      /* A shortreal declaration keeps binary32 precision in the same
	       * double carrier. Scalar variables have their own .var/real32
	       * record, while fixed arrays carry it on .array/real32 and
	       * class-property backing signals on .var/real32. Every write
	       * (assignment, force, VPI put) reaches storage that rounds it. */
	    datatype_flag = ivl_type_is_shortreal(ivl_signal_net_type(sig))
		  && (ivl_signal_dimensions(sig) > 0
		      || ivl_scope_type(ivl_signal_scope(sig)) == IVL_SCT_CLASS)
		  ? "/real32" : "/real";
	    vector_dims = 0;
	    break;
	  case IVL_VT_STRING:
	    datatype_flag = "/str";
	    vector_dims = 0;
	    break;
	  case IVL_VT_CLASS:
	  case IVL_VT_NO_TYPE:
	    datatype_flag = virtual_interface ? "/vif" : "/obj";
	    vector_dims = 0;
	    break;
	  case IVL_VT_DARRAY:
	  case IVL_VT_QUEUE:
	      /* A fixed unpacked prefix around a dynamic container is an
	       * array of independent object values, not a vector array whose
	       * packed width happens to be one. Scalar darray/queue declarations
	       * still take their dedicated branches below; this flag matters only
	       * when ivl_signal_dimensions(sig) is nonzero. */
	    datatype_flag = "/obj";
	    vector_dims = 0;
	    break;
	  default:
	    break;
      }

      /* `time` is represented by a 64-bit logic vector in the target API.
         Preserve its declared type for the VPI variable handle. */
      if (ivl_signal_dimensions(sig) == 0 && ivl_signal_is_time(sig))
	    datatype_flag = "/time";

	/* If the reg objects are collected into an array, then first
	   write out the .array record to declare the array indices. */
      if (ivl_signal_dimensions(sig) > 0 && vector_dims==0) {

              /* Some types cannot be placed in packed dimensions, so
		 do not include packed dimensions. */
	    unsigned word_count = ivl_signal_array_count(sig);
	    unsigned swapped = ivl_signal_array_addr_swapped(sig);
	    int last = ivl_signal_array_base(sig)+word_count-1;
	    int first = ivl_signal_array_base(sig);

	      /* A static unpacked array of an object-backed UNPACKED struct
		 (element data type IVL_VT_NO_TYPE with properties) carries its
		 element class type on the .array/obj record so the runtime can
		 default-construct each element lazily — otherwise a member
		 write `arr[i].field = ...` to a never-whole-assigned element
		 would store through a nil handle and be dropped. A class-handle
		 array (element base IVL_VT_CLASS) emits no type: its elements
		 correctly default to null. */
	    ivl_type_t arr_elem_type = ivl_signal_net_type(sig);
	    int struct_obj_elem =
		  (ivl_signal_data_type(sig) == IVL_VT_NO_TYPE)
		  && arr_elem_type
		  && ivl_type_base(arr_elem_type) == IVL_VT_NO_TYPE
		  && ivl_type_properties(arr_elem_type) > 0;
	    if (struct_obj_elem)
		  draw_class_in_scope(arr_elem_type);
	    int container_obj_elem =
		  (ivl_signal_data_type(sig) == IVL_VT_QUEUE
		   || ivl_signal_data_type(sig) == IVL_VT_DARRAY)
		  && arr_elem_type;
	    fprintf(vvp_out, "v%p .array%s %s\"%s\", %d %d",
		    sig, datatype_flag, storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)),
		    swapped ? first: last, swapped ? last : first);
	    if (struct_obj_elem)
		  fprintf(vvp_out, ", C%p", arr_elem_type);
	    else if (container_obj_elem) {
		  fputs(", \"", vvp_out);
		  if (ivl_type_base(arr_elem_type) == IVL_VT_DARRAY)
			fputc('D', vvp_out);
		  else if (ivl_type_queue_assoc_compat(arr_elem_type))
			fputc('A', vvp_out);
		  else
			fputc('Q', vvp_out);
		  /* A fixed unpacked array of containers has no separate index
		     record for its element map, so the element's outermost
		     associative layer carries its index width and signedness. */
		  emit_container_layout_suffix_(arr_elem_type, 1);
		  fputc('"', vvp_out);
	    }
	    fprintf(vvp_out, ";\n");
	    emit_unpacked_dims_(sig);
	    note_signal_vartype(sig, "");
	    if (virtual_interface) {
		  const char*defname = ivl_type_interface_defname(arr_elem_type);
		  const char*modport = ivl_signal_attr(sig, "ivl_modport");
		  if (!defname) defname = ivl_type_name(arr_elem_type);
		  fprintf(vvp_out, " .vartype v%p, \"I%zu:%s", sig,
		          strlen(defname), vvp_mangle_name(defname));
		  fprintf(vvp_out, "%s\";\n", modport ? vvp_mangle_name(modport) : "");
	    }

      } else if (ivl_signal_dimensions(sig) > 0) {
	    unsigned word_count = ivl_signal_array_count(sig);
	    unsigned swapped = ivl_signal_array_addr_swapped(sig);
	    int last = ivl_signal_array_base(sig)+word_count-1;
	    int first = ivl_signal_array_base(sig);
	    fprintf(vvp_out, "v%p .array%s %s\"%s\", %d %d, %d %d;\n",
		    sig, datatype_flag, storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)),
		    swapped ? first: last, swapped ? last : first, msb, lsb);
	    emit_unpacked_dims_(sig);
	    note_signal_vartype(sig, "");

      } else if (ivl_signal_data_type(sig) == IVL_VT_DARRAY) {
	    ivl_type_t var_type = ivl_signal_net_type(sig);
	    ivl_type_t element_type = ivl_type_element(var_type);

	      /* A dynamic array of an object-backed UNPACKED struct (element
		 base IVL_VT_NO_TYPE with properties) carries its element class
		 type on the .var/darray record so the runtime can lazily
		 default-construct a nil element on first member access —
		 otherwise `da[i].field = ...` on a `new[]`-allocated (nil)
		 element would store through a null handle and be dropped. A
		 class-handle darray emits no type: its elements correctly
		 default to null. */
	    int struct_obj_elem =
		  element_type
		  && ivl_type_base(element_type) == IVL_VT_NO_TYPE
		  && ivl_type_properties(element_type) > 0;
	    if (struct_obj_elem)
		  draw_class_in_scope(element_type);

	    fprintf(vvp_out, "v%p_0 .var/darray %s\"%s\", %u%s", sig,
		    storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)),
		    ivl_type_packed_width(element_type),
		      /* '+' marks a signed integral element so %p and
		         vpiDecStrVal render negatives correctly. */
		    (element_type && ivl_type_signed(element_type)) ? "+" : "");
	    fprintf(vvp_out, ", \"D%s",
		    container_direct_shortreal_(var_type) ? "f" : "");
	    emit_container_layout_suffix_(var_type, 0);
	    fputc('"', vvp_out);
	    if (struct_obj_elem)
		  fprintf(vvp_out, ", C%p", element_type);
	    fprintf(vvp_out, ";%s\n",
		    ivl_signal_local(sig)? " Local signal" : "");

      } else if (ivl_signal_data_type(sig) == IVL_VT_QUEUE) {
	    ivl_type_t var_type = ivl_signal_net_type(sig);
	    ivl_type_t element_type = ivl_type_element(var_type);
            const char*queue_kind = 0;
            int assoc_compat = ivl_type_queue_assoc_compat(var_type);

            if (type_is_fixed_uarray_property_(element_type)) {
                  queue_kind = assoc_compat ? "Mo" : "Qo";
            } else switch (ivl_type_base(element_type)) {
                case IVL_VT_REAL:
                  if (ivl_type_is_shortreal(element_type))
                        queue_kind = assoc_compat ? "Mf" : "Qf";
                  else
                        queue_kind = assoc_compat ? "Mr" : "Qr";
                  break;
                case IVL_VT_STRING:
                  queue_kind = assoc_compat ? "MS" : "QS";
                  break;
                case IVL_VT_CLASS:
                case IVL_VT_NO_TYPE:
                case IVL_VT_DARRAY:
                case IVL_VT_QUEUE:
                  // C3 (Phase 62n): queue-of-queue and queue-of-darray
                  // are object-like at runtime (each entry is a
                  // class-like vvp_queue/vvp_darray handle).  Without
                  // these cases, `T[$] foo[KEY]` (a typedef'd
                  // queue-of-class used as the value type of an assoc
                  // array, e.g. UVM's
                  // `uvm_resource_types::rsrc_sv_q_t all[int]`) was
                  // emitted with `Mv` and runtime peeks expecting
                  // `vvp_assoc_object` saw `vvp_assoc_vec4` instead.
                  queue_kind = assoc_compat ? "Mo" : "Qo";
                  break;
                default:
                  queue_kind = assoc_compat ? "Mv" : "Qv";
                  break;
            }

	      /* Like .var/darray: an object-backed UNPACKED struct element
		 (base IVL_VT_NO_TYPE with properties) records its element class
		 type so the runtime can lazily default-construct a nil/absent
		 element on first member access. This is what makes a member
		 write into a not-yet-present associative-array entry
		 (`a[key].field = ...`) address a live, inserted element instead
		 of a discarded default. Class-handle queues emit no type (their
		 elements correctly default to null). */
	    int struct_obj_elem =
		  element_type
		  && ivl_type_base(element_type) == IVL_VT_NO_TYPE
		  && ivl_type_properties(element_type) > 0;
	    if (struct_obj_elem)
		  draw_class_in_scope(element_type);

	    fprintf(vvp_out, "v%p_0 .var/queue %s\"%s\", %u%s, \"%s", sig,
		    storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)),
		    ivl_type_packed_width(element_type),
		      /* '+' marks a signed integral element (see .var/darray). */
		    (element_type && ivl_type_signed(element_type)) ? "+" : "",
		    queue_kind);
	    emit_assoc_index_type_(var_type);
	    emit_container_layout_suffix_(var_type, 0);
	    fprintf(vvp_out, "\"");
	    if (struct_obj_elem)
		  fprintf(vvp_out, ", C%p", element_type);
	    fprintf(vvp_out, ";%s\n",
		    ivl_signal_local(sig)? " Local signal" : "");

      } else if (ivl_signal_data_type(sig) == IVL_VT_STRING) {
	    fprintf(vvp_out, "v%p_0 .var/str %s\"%s\";%s\n", sig,
		    storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)),
		    ivl_signal_local(sig)? " Local signal" : "");

      } else if (ivl_signal_data_type(sig) == IVL_VT_CLASS
	         || ivl_signal_data_type(sig) == IVL_VT_NO_TYPE) {
	    ivl_type_t var_type = ivl_signal_net_type(sig);
	    const char*var_kind = ivl_type_is_interface(var_type)
		  ? (ivl_signal_attr(sig, "ivl_modport") ? "vif/mp" : "vif")
		  : "cobj";
	    if (var_type && ivl_type_base(var_type) == IVL_VT_CLASS) {
		  draw_class_in_scope(var_type);
		  fprintf(vvp_out, "v%p_0 .var/%s %s\"%s\", TC%p;%s\n", sig,
		      var_kind,
			  storage_flag,
			  vvp_mangle_name(ivl_signal_basename(sig)),
			  var_type,
			  ivl_signal_local(sig)? " Local signal" : "");
	    } else if (var_type && ivl_type_base(var_type) == IVL_VT_NO_TYPE
		       && ivl_type_properties(var_type) > 0) {
		  draw_class_in_scope(var_type);
		  fprintf(vvp_out, "v%p_0 .var/cobj %s\"%s\", C%p;%s\n", sig,
			  storage_flag,
			  vvp_mangle_name(ivl_signal_basename(sig)),
			  var_type,
			  ivl_signal_local(sig)? " Local signal" : "");
		  if (ivl_signal_is_user_nettype(sig))
			fprintf(vvp_out, "v%p_0 .vpi_net_type %d;\n", sig,
				vpiNettypeNet);
		  note_signal_vartype(sig, "_0");
	    } else {
		  fprintf(vvp_out, "v%p_0 .var/%s %s\"%s\";%s\n", sig,
		      var_kind,
			  storage_flag,
			  vvp_mangle_name(ivl_signal_basename(sig)),
			  ivl_signal_local(sig)? " Local signal" : "");
	    }
	    if (ivl_type_is_interface(var_type)) {
		  const char*defname = ivl_type_interface_defname(var_type);
		  const char*modport = ivl_signal_attr(sig, "ivl_modport");
		  if (!defname) defname = ivl_type_name(var_type);
		  fprintf(vvp_out, " .vartype v%p_0, \"I%zu:%s", sig,
		          strlen(defname), vvp_mangle_name(defname));
		  fprintf(vvp_out, "%s\";\n", modport ? vvp_mangle_name(modport) : "");
	    }

      } else if (ivl_signal_data_type(sig) == IVL_VT_REAL
	         && ivl_type_is_shortreal(ivl_signal_net_type(sig))) {
	    /* IEEE 1800-2017 §6.12/§6.12.2 (1800-2023 §6.12/§6.12.1):
	       a scalar shortreal variable holds binary32 precision.
	       The dedicated .var/real32 record makes the runtime select
	       the binary32 scalar reducer in vvp_fun_signal_real_sa/aa,
	       which rounds every received value before it compares,
	       stores or notifies. */
	    fprintf(vvp_out, "v%p_0 .var/real32 %s%s\"%s\", %d %d;%s\n",
		    sig, local_flag, storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)), msb, lsb,
		    ivl_signal_local(sig)? " Local signal" : "" );
      } else {

	      /* A '@' after the bounds marks a four-state variable whose
		 declaration has an initializer, so the run time keeps its
		 time-zero delivery on the initialization list. */
	    const char*decl_init_flag =
		  ivl_signal_dimensions(sig) == 0
		  && ivl_signal_data_type(sig) == IVL_VT_LOGIC
		  && (!datatype_flag[0] || strcmp(datatype_flag, "/s") == 0)
		  && ivl_signal_decl_init(sig)? " @" : "";

	    fprintf(vvp_out, "v%p_0 .var%s %s%s\"%s\", %d %d%s;%s\n",
		    sig, datatype_flag, local_flag, storage_flag,
		    vvp_mangle_name(ivl_signal_basename(sig)), msb, lsb,
		    decl_init_flag,
		    ivl_signal_local(sig)? " Local signal" : "" );
      }

      draw_reg_attributes(sig, ivl_signal_dimensions(sig) > 0 ? "" : "_0");

	      if (ivl_signal_data_type(sig) == IVL_VT_BOOL ||
	          ivl_signal_data_type(sig) == IVL_VT_LOGIC) {
	            emit_declared_packed_dims_(sig, ivl_signal_dimensions(sig) > 0 ? "" : "_0");
      }

      if (ivl_signal_dimensions(sig) == 0
	  && (ivl_signal_data_type(sig) == IVL_VT_BOOL
	      || ivl_signal_data_type(sig) == IVL_VT_LOGIC
	      || ivl_signal_data_type(sig) == IVL_VT_CLASS
	      || ivl_signal_data_type(sig) == IVL_VT_NO_TYPE))
	    emit_signal_source_location_(sig, "_0");

      if (ivl_signal_dimensions(sig) == 0
	  && (ivl_signal_data_type(sig) == IVL_VT_BOOL
	      || ivl_signal_data_type(sig) == IVL_VT_LOGIC
	      || ivl_signal_data_type(sig) == IVL_VT_DARRAY
	      || ivl_signal_data_type(sig) == IVL_VT_QUEUE))
	    note_signal_vartype(sig, "_0");
}


/*
 * This function draws a net. This is a bit more complicated as we
 * have to find an appropriate functor to connect to the input.
 */
static void draw_unpacked_struct_net_(ivl_signal_t sig)
{
      unsigned count = ivl_signal_unpacked_struct_member_count(sig);
      fprintf(vvp_out, "v%p .vpi_unpacked_struct_net \"%s\", %u;\n",
              sig, vvp_mangle_name(ivl_signal_basename(sig)), count);
      for (unsigned idx = 0; idx < count; idx += 1) {
            ivl_signal_t member =
                  ivl_signal_unpacked_struct_member(sig, idx);
            const char*name =
                  ivl_signal_unpacked_struct_member_name(sig, idx);
            if (!member || !name) continue;
            const char*suffix = "";
            if (ivl_signal_unpacked_struct_member_count(member) == 0
                && ivl_signal_dimensions(member) == 0)
                  suffix = "_0";
            fprintf(vvp_out,
                    "v%p .vpi_unpacked_struct_member %u \"%s\", v%p%s;\n",
                    sig, idx, vvp_mangle_name(name), member, suffix);
      }
}

static void draw_net_in_scope(ivl_signal_t sig)
{
      if (ivl_signal_unpacked_struct_member_count(sig) > 0) {
            draw_unpacked_struct_net_(sig);
            return;
      }

      /* Projections have no separate VVP signal storage. Events and
         synthesized expression inputs are linked to the typed driver. */
      if (ivl_signal_local(sig) && ivl_signal_dimensions(sig) == 0
          && is_struct_member_projection(ivl_signal_nex(sig, 0)))
            return;

      int msb;
      int lsb;
      switch (ivl_signal_packed_dimensions(sig)) {
	  case 0:
	    msb = 0;
	    lsb = 0;
	    break;
	  case 1:
	    msb = ivl_signal_packed_msb(sig, 0);
	    lsb = ivl_signal_packed_lsb(sig, 0);
	    break;
	  default:
	    msb = ivl_signal_width(sig) - 1;
	    lsb = 0;
	    break;
      }

      const char*datatype_flag = ivl_signal_signed(sig)? "/s" : "";
      const char *local_flag = local_flag_str(sig);
      ivl_drive_t charge = ivl_signal_charge_strength(sig);
      int interconnect = !ivl_signal_local(sig) && ivl_signal_is_interconnect(sig);
      unsigned packed_rank = ivl_signal_interconnect_packed_rank(sig);

      unsigned iword;

      if (ivl_signal_dimensions(sig) > 0)
	    note_array_signal_emitted_(sig);
      if (ivl_signal_dimensions(sig) > 0 && ivl_signal_declared_array_type(sig))
	    note_signal_vartype(sig, "");

      switch (ivl_signal_data_type(sig)) {
	  case IVL_VT_BOOL:
	    if (ivl_signal_signed(sig))
		  datatype_flag = "/2s";
	    else
		  datatype_flag = "/2u";
	    break;
	  case IVL_VT_REAL:
	    datatype_flag = "/real";
	    break;
	  default:
	    break;
      }

      for (iword = 0 ;  iword < ivl_signal_array_count(sig); iword += 1) {

	    unsigned word_count = ivl_signal_array_count(sig);
	    unsigned dimensions = ivl_signal_dimensions(sig);
	    struct vvp_nexus_data*nex_data;

	      /* Connect the pin of the signal to something. */
	    ivl_nexus_t nex = ivl_signal_nex(sig, iword);
	    const char*driver = draw_net_input(nex);

	    nex_data = (struct vvp_nexus_data*)ivl_nexus_get_private(nex);
	    assert(nex_data);

	    if (nex_data->net == 0) {
		  int strength_aware_flag = 0;
		  const char*vec8 = "";
		  if (nex_data->flags&VVP_NEXUS_DATA_STR)
			strength_aware_flag = 1;
		  if (nex_data->drivers_count > 1
		      && !(nex_data->flags & VVP_NEXUS_DATA_MIXED_VAR))
			vec8 = "8";
		  if (strength_aware_flag)
			vec8 = "8";

		  if (iword == 0 && dimensions > 0) {
			unsigned swapped = ivl_signal_array_addr_swapped(sig);
			int last = ivl_signal_array_base(sig) + word_count-1;
			int first = ivl_signal_array_base(sig);
			fprintf(vvp_out, "v%p .array \"%s\", %d %d;\n",
				sig, vvp_mangle_name(ivl_signal_basename(sig)),
				swapped ? first : last, swapped ? last : first);
			emit_unpacked_dims_(sig);
			if (interconnect)
			      fprintf(vvp_out, "v%p .vpi_interconnect;\n", sig);
		  }
		  if (dimensions > 0) {
			/* If this is a word of an array, then use an
			   array reference in place of the net name. */
			fprintf(vvp_out, "v%p_%u .net%s%s v%p %u, %d %d, %s;"
				" %u drivers%s\n",
				sig, iword, vec8, datatype_flag, sig,
				iword, msb, lsb, driver,
				nex_data->drivers_count,
				strength_aware_flag?", strength-aware":"" );

		  } else if (ivl_signal_local(sig) && ivl_scope_is_auto(ivl_signal_scope(sig))) {
			assert(word_count == 1);
			fprintf(vvp_out, "; Elide local/automatic net v%p_%u name=%s\n",
				sig, iword, ivl_signal_basename(sig));

		  } else if (ivl_signal_local(sig) && nex_data->drivers_count==0) {
			assert(word_count == 1);
			fprintf(vvp_out, "; Elide local net with no drivers, v%p_%u name=%s\n",
				sig, iword, ivl_signal_basename(sig));

		  } else {
			/* If this is an isolated word, it uses its
			   own name. */
			assert(word_count == 1);
			fprintf(vvp_out, "v%p_%u .net%s%s %s\"%s\", %d %d, %s; "
				" %u drivers%s\n",
				sig, iword, vec8, datatype_flag, local_flag,
				vvp_mangle_name(ivl_signal_basename(sig)),
				msb, lsb, driver,
				nex_data->drivers_count,
				strength_aware_flag?", strength-aware":"" );
		  }
		  nex_data->net = sig;
		  nex_data->net_word = iword;

	    } else if (dimensions > 0) {

		    /* In this case, we have an alias to an existing
		       signal array. this typically is an instance of
		       port collapsing that the elaborator combined to
		       discover that the entire array can be collapsed,
		       so the word counts must match. Shared VPI word
		       handles also require the same declared charge strength.
		       Interconnects need their own word handles for declaration
		       identity even when the electrical connection is shared. */
		  if (iword == 0 && ivl_signal_dimensions(nex_data->net) > 0 &&
                      word_count == ivl_signal_array_count(nex_data->net) &&
                      charge == ivl_signal_charge_strength(nex_data->net) &&
                      ivl_signal_declared_net_type(sig) ==
                      ivl_signal_declared_net_type(nex_data->net) &&
                      !interconnect && !ivl_signal_is_interconnect(nex_data->net)) {

			fprintf(vvp_out, "v%p .array \"%s\", v%p; Alias to %s \n",
			        sig, vvp_mangle_name(ivl_signal_basename(sig)),
			        nex_data->net,
			        ivl_signal_basename(nex_data->net));
							emit_unpacked_dims_(sig);
				emit_declared_packed_dims_(sig, "");
				break;

		    /* An alias for an individual word. */
		  } else {
			if (iword == 0) {
			      unsigned swapped = ivl_signal_array_addr_swapped(sig);
			      int first = ivl_signal_array_base(sig);
			      int last = first + word_count-1;
			      fprintf(vvp_out, "v%p .array \"%s\", %d %d;\n",
				      sig,
				      vvp_mangle_name(ivl_signal_basename(sig)),
				      swapped ? first : last,
				      swapped ? last : first );
			      emit_unpacked_dims_(sig);
			      if (interconnect)
			            fprintf(vvp_out, "v%p .vpi_interconnect;\n", sig);
			}

			fprintf(vvp_out, "v%p_%u .net%s v%p %u, %d %d, "
			        "v%p_%u; Alias to %s[%u]\n", sig, iword,
			        datatype_flag, sig, iword, msb, lsb,
			        nex_data->net, nex_data->net_word,
			        ivl_signal_basename(nex_data->net),
				nex_data->net_word);
		  }
	    } else {
		    /* Finally, we may have an alias that is a word
		       connected to another word. Again, this is a
		       case of port collapsing. */
		  int strength_aware_flag = 0;
		  const char*vec8 = "";
		  if (nex_data->flags&VVP_NEXUS_DATA_STR)
			strength_aware_flag = 1;
		  if (nex_data->drivers_count > 1
		      && !(nex_data->flags & VVP_NEXUS_DATA_MIXED_VAR))
			vec8 = "8";
		  if (strength_aware_flag)
			vec8 = "8";

		  fprintf(vvp_out, "v%p_%u .net%s%s %s\"%s\", %d %d, %s; "
				" alias, %u drivers%s\n",
				sig, iword, vec8, datatype_flag, local_flag,
				vvp_mangle_name(ivl_signal_basename(sig)),
				msb, lsb, driver,
				nex_data->drivers_count,
				strength_aware_flag?", strength-aware":"");
	    }

          /* Standalone local nets have no VPI handle. Array words and
             variables retain handles even when compiler-generated. */
          if ((!ivl_signal_local(sig) || dimensions > 0)
              && (ivl_signal_data_type(sig) == IVL_VT_BOOL
                  || ivl_signal_data_type(sig) == IVL_VT_LOGIC)) {
                char suffix[32];
                snprintf(suffix, sizeof suffix, "_%u", iword);
                emit_declared_packed_dims_(sig, suffix);
                if (dimensions > 0 && iword == 0)
                      emit_declared_packed_dims_(sig, "");
          }
          /* Resolved aggregate types can fold a declared axis into their
             base width. Keep the explicit axes for interconnect indexing. */
          if (dimensions > 0 && packed_rank == 0) {
                char suffix[32];
                snprintf(suffix, sizeof suffix, "_%u", iword);
                note_net_signal_vartype(sig, suffix);
          }
          if (interconnect) {
                if (iword == 0) note_interconnect_leaf_vartypes(sig);
                fprintf(vvp_out, "v%p_%u .vpi_interconnect", sig, iword);
                if (packed_rank != 0) fprintf(vvp_out, " %u", packed_rank);
                fprintf(vvp_out, ";\n");
          }
      }

      /* IEEE 1800-2017/2023 37.16 and Annex K.2: publish the declared net
         kind so the run-time VPI reports supply0/tri1/... instead of wire. */
      {
            int kind = ivl_signal_declared_net_type(sig);
            if (kind > vpiWire && ivl_signal_type(sig) != IVL_SIT_REG
                && (ivl_signal_dimensions(sig) > 0 || !ivl_signal_local(sig)))
                  fprintf(vvp_out, "v%p%s .vpi_net_type %d;\n", sig,
                          ivl_signal_dimensions(sig) > 0 ? "" : "_0", kind);
      }

      if (charge != IVL_DR_HiZ &&
          (ivl_signal_dimensions(sig) > 0 || !ivl_signal_local(sig))) {
            int strength;
            switch (charge) {
                case IVL_DR_SMALL:  strength = vpiSmallCharge; break;
                case IVL_DR_MEDIUM: strength = vpiMediumCharge; break;
                case IVL_DR_LARGE:  strength = vpiLargeCharge; break;
                default: assert(0); return;
            }
            fprintf(vvp_out, "v%p%s .vpi_charge_strength %d;\n", sig,
                    ivl_signal_dimensions(sig) > 0 ? "" : "_0", strength);
      }

      if (ivl_signal_dimensions(sig) == 0 && !ivl_signal_local(sig)
	  && (ivl_signal_data_type(sig) == IVL_VT_BOOL
	      || ivl_signal_data_type(sig) == IVL_VT_LOGIC)) {
	    emit_signal_source_location_(sig, "_0");
	    if (packed_rank == 0)
	          note_net_signal_vartype(sig, "_0");
      }
}

void emit_deferred_array_decls(void)
{
      struct deferred_array_decl_s*cur;
      ivl_scope_t current_scope = 0;

      for (cur = deferred_array_decls ; cur ; cur = cur->next) {
	    ivl_signal_t sig = cur->sig;
	    ivl_scope_t scope;

	    if (!(cur->needed && !cur->emitted))
		  continue;
	    if (!sig)
		  continue;

	    scope = ivl_signal_scope(sig);
	    if (scope && scope != current_scope) {
		  fprintf(vvp_out, "    .scope S_%p;\n", scope);
		  current_scope = scope;
	    }

	    switch (ivl_signal_type(sig)) {
		case IVL_SIT_REG:
		  draw_reg_in_scope(sig);
		  break;
		default:
		  draw_net_in_scope(sig);
		  break;
	    }
      }
}

/*
 * Check to see if we need a delay.
 */
static unsigned need_delay(ivl_net_logic_t lptr)
{
	/* If we have no rising delay then we do not have any delays. */
      if (ivl_logic_delay(lptr, 0) == 0) {
	    assert(ivl_logic_delay(lptr, 1) == 0);
	    assert(ivl_logic_delay(lptr, 2) == 0);
	    return 0;
      }

      return 1;
}

/*
 * Draw the appropriate delay statement. Returns zero if there is not a delay.
 */
static void draw_logic_delay(ivl_net_logic_t lptr)
{
      ivl_expr_t rise_exp = ivl_logic_delay(lptr, 0);
      ivl_expr_t fall_exp = ivl_logic_delay(lptr, 1);
      ivl_expr_t decay_exp = ivl_logic_delay(lptr, 2);

	/* Calculate the width of the delay. We also use a BUFZ for real
	 * values so we need to resize if the first input is real. */
      unsigned delay_wid = width_of_nexus(ivl_logic_pin(lptr, 0));
      if (data_type_of_nexus(ivl_logic_pin(lptr, 0)) == IVL_VT_REAL) {
	    delay_wid = 0;
      }

      ivl_drive_t str0 = ivl_logic_drive0(lptr);
      ivl_drive_t str1 = ivl_logic_drive1(lptr);
      int strength = str0 != IVL_DR_STRONG || str1 != IVL_DR_STRONG;
      const char*output_suffix = strength ? "/delay" : "";
      if (ivl_logic_type(lptr) == IVL_LO_BUFZ
	  && ivl_logic_attr(lptr, "_ivl_sample_contassign_delay"))
	    draw_sampled_delay(lptr, delay_wid, output_suffix);
      else
	    draw_delay_with_suffix(lptr, delay_wid, 0, rise_exp, fall_exp, decay_exp,
				   ivl_logic_delay_is_per_bit(lptr),
				   ivl_logic_delay_is_whole_vector(lptr),
				   output_suffix);
      if (strength)
            fprintf(vvp_out, "L_%p .functor DRIVE_INIT %u [%d %d], L_%p/delay;\n",
                    lptr, delay_wid, str0, str1, lptr);
}

static void draw_udp_def(ivl_udp_t udp)
{
  unsigned init;
  unsigned i;

  switch (ivl_udp_init(udp))
    {
    case '0':
      init = 0;
      break;
    case '1':
      init = 1;
      break;
    default:
      init = 2;
      break;
    }

  if (ivl_udp_sequ(udp))
	fprintf(vvp_out,
		"UDP_%s .udp/sequ \"%s\", %u, %u",
		vvp_mangle_id(ivl_udp_name(udp)),
		vvp_mangle_name(ivl_udp_name(udp)),
		ivl_udp_nin(udp),
		init );
  else
	fprintf(vvp_out,
		"UDP_%s .udp/comb \"%s\", %u",
		vvp_mangle_id(ivl_udp_name(udp)),
		vvp_mangle_name(ivl_udp_name(udp)),
		ivl_udp_nin(udp));

  for (i=0; i<ivl_udp_rows(udp); i++)
    fprintf(vvp_out, "\n ,\"%s\"", ivl_udp_row(udp, i) );

  fprintf(vvp_out, ";\n");
}

/* Check to see if the output of the UDP is connected with a modpath. */
static int udp_has_modpath_output(ivl_net_logic_t lptr)
{
	/* The first pin is the output connection (nexus). */
      ivl_nexus_t nex = ivl_logic_pin(lptr, 0);
      ivl_scope_t scope = ivl_logic_scope(lptr);
      unsigned idx;

	/* Check to see if there is a signal connected to the output. */
      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig == 0) continue;
	      /* The modpath will be connected to the UDP output. */
	    if ((ivl_signal_scope(sig) == scope) &&
	        (ivl_signal_port(sig) == IVL_SIP_OUTPUT) &&
	        (ivl_signal_npath(sig))) return 1;
      }

      return 0;
}

static void draw_udp_in_scope(ivl_net_logic_t lptr)
{
      unsigned pdx;
      ivl_drive_t str0 = ivl_logic_drive0(lptr);
      ivl_drive_t str1 = ivl_logic_drive1(lptr);
      int need_strength = str0 != IVL_DR_STRONG || str1 != IVL_DR_STRONG;

      ivl_udp_t udp = ivl_logic_udp(lptr);

      static ivl_udp_t *udps = 0x0;
      static int nudps = 0;
      int i;
      unsigned ninp;
      const char **input_strings;

	/* Do we need a delay? */
      unsigned need_delay_flag = need_delay(lptr);

      for (i=0; i<nudps; i++) {
	    if (udps[i] == udp) break;
      }

      if (i >= nudps) {
	    udps = realloc(udps, (nudps+1)*sizeof(ivl_udp_t));
	    udps[nudps++] = udp;
	    draw_udp_def(udp);
      }

	/*
	 * We need to process the arguments first so any evaluation code
	 * (.resolv, etc.) can be built before we build the .udp call.
	 * This matches what is done for the other primitives.
	 */
      assert(ivl_logic_pins(lptr) > 0);
      ninp = ivl_logic_pins(lptr) - 1;
      input_strings = calloc(ninp, sizeof(char*));
      for (pdx = 0 ;  pdx < ninp ;  pdx += 1) {
	    ivl_nexus_t nex = ivl_logic_pin(lptr, pdx+1);

	      /* Unlike other logic gates, primitives may have unconnected
	       * inputs. The proper behavior is to attach a HiZ to the
	       * port. */
	    if (nex == 0) {
		  assert(ivl_logic_width(lptr) == 1);
		  input_strings[pdx] = "C4<z>";
	    } else {
		  input_strings[pdx] = draw_net_input(nex);
	    }
      }

	/* Because vvp uses a wide functor for the output of a UDP we need
	 * to define the output delay net when needed, otherwise it will
	 * not be cleaned up correctly (gives a valgrind warning). */
      if (need_delay_flag) {
	    fprintf(vvp_out, "v%p_0 .net *\"_d%p\", 0 0, L_%p/d;\n", lptr,
	            lptr, lptr);
      }
	/* The same situation exists if a modpath is used to connect the UDP
	 * output to the true output signal. For this case the modpath is
	 * the only thing connected to the UDP output. */
      if (udp_has_modpath_output(lptr)) {
	    fprintf(vvp_out, "v%p_0 .net *\"_m%p\", 0 0, L_%p;\n", lptr,
	            lptr, lptr);
      }

	/* Generate the UDP call and apply its output drive strength. */
      if (need_strength)
	    fprintf(vvp_out, "v%p_s .net *\"_s%p\", 0 0, L_%p/s;\n", lptr, lptr, lptr);
      fprintf(vvp_out, "L_%p%s .udp%s UDP_%s", lptr,
                       need_strength ? "/s" : (need_delay_flag ? "/d" : ""),
                       need_delay_flag ? "/d" : "",
                       vvp_mangle_id(ivl_udp_name(udp)));

      for (pdx = 0 ;  pdx < ninp ;  pdx += 1) {
	    fprintf(vvp_out, ", %s", input_strings[pdx]);
      }
      free(input_strings);

      fprintf(vvp_out, ";\n");

      if (need_strength)
	    fprintf(vvp_out, "L_%p%s .functor BUFZ 1 [%d %d], L_%p/s;\n",
	            lptr, need_delay_flag ? "/d" : "", str0, str1, lptr);

	/* Generate a delay when needed. */
      if (need_delay_flag) draw_logic_delay(lptr);
}

static void draw_equiv_impl_in_scope(ivl_net_logic_t lptr)
{
      unsigned ninp;
      const char *lval;
      const char *rval;
      const char*ltype = "?";

      assert(width_of_nexus(ivl_logic_pin(lptr, 0)) == 1);

      assert(ivl_logic_pins(lptr) > 0);
      ninp = ivl_logic_pins(lptr) - 1;
      assert(ninp == 2);

      lval = draw_net_input(ivl_logic_pin(lptr, 1));
      rval = draw_net_input(ivl_logic_pin(lptr, 2));

      if (ivl_logic_type(lptr) == IVL_LO_EQUIV) {
	    ltype = "EQUIV";
      } else {
	    assert(ivl_logic_type(lptr) == IVL_LO_IMPL);
	    ltype = "IMPL";
      }

      fprintf(vvp_out, "L_%p .functor %s%s 1, %s, %s, C4<0>, C4<0>;\n", lptr, ltype, ivl_logic_event_synchronous(lptr) ? "/event" : "", lval, rval);
}

static void draw_logic_in_scope(ivl_net_logic_t lptr)
{
      unsigned pdx;
      const char*ltype = "?";
      const char*lcasc = 0;
      char identity_val = '0';

	/* Do we need a delay? */
      unsigned need_delay_flag = need_delay(lptr);

      unsigned vector_width = width_of_nexus(ivl_logic_pin(lptr, 0));

      ivl_drive_t str0 = ivl_logic_drive0(lptr);
      ivl_drive_t str1 = ivl_logic_drive1(lptr);

      int level;
      unsigned ninp;
      const char **input_strings;

      switch (ivl_logic_type(lptr)) {

          case IVL_LO_UDP:
	    draw_udp_in_scope(lptr);
	    return;

          case IVL_LO_BUFZ: {
		  /* Draw bufz objects, but only if the gate cannot
		     be elided. If I can elide it, then the
		     draw_nex_input will take care of it for me. */
		ivl_nexus_ptr_t nptr = ivl_logic_pin_ptr(lptr,0);

		ltype = "BUFZ";

		if (can_elide_bufz(lptr, nptr))
		      return;

		  /* The undelayed assignment driver stages its preload and
		     delivers it in Active (IEEE 1800-2017/2023 4.9.1,
		     9.4.2); it is a distinct functor type. */
		if (ivl_logic_active_preload(lptr))
		      ltype = "BUFZT0";

		  /* A variable port connection is a continuous assignment
		     that delivers the settled value (see bufz_input_is_var). */
		if (ivl_logic_port_buffer(lptr) && ivl_logic_delay(lptr, 0) == 0
		    && (ivl_logic_reactive_output(lptr) || bufz_input_is_var(lptr))) {
		      fprintf(vvp_out, "L_%p .%s %s;\n", lptr,
			      ivl_logic_reactive_output(lptr) ? "reactive" : "sample",
			      draw_net_input(ivl_logic_pin(lptr, 1)));
		      return;
		}

		break;
	  }

	  case IVL_LO_BUFT: {
		  /* Draw bufz objects, but only if the gate cannot
		     be elided. If I can elide it, then the
		     draw_nex_input will take care of it for me. */
		ivl_nexus_ptr_t nptr = ivl_logic_pin_ptr(lptr,0);

		ltype = "BUFT";

		if (can_elide_bufz(lptr, nptr))
		      return;

		if (ivl_logic_reactive_output(lptr)
		    && ivl_logic_delay(lptr, 0) == 0) {
		      fprintf(vvp_out, "L_%p .reactive %s;\n", lptr,
			      draw_net_input(ivl_logic_pin(lptr, 1)));
		      return;
		}

		break;
	  }

	  case IVL_LO_TRIREG:
	      /* The charge storage of a trireg net is drawn with the
		 nexus it sits on (draw_net_input.c). */
	    return;

	  case IVL_LO_PULLDOWN:
	  case IVL_LO_PULLUP:
	      /* Skip pullup and pulldown objects. Things that have
		 pull objects as inputs will instead generate the
		 appropriate C<?> symbol. */
	    return;

	  case IVL_LO_AND:
	    ltype = "AND";
	    identity_val = '1';
	    break;

	  case IVL_LO_BUF:
	    ltype = "BUF";
	    break;

	  case IVL_LO_BUFIF0:
	    ltype = "BUFIF0";
	    break;

	  case IVL_LO_BUFIF1:
	    ltype = "BUFIF1";
	    break;

	  case IVL_LO_EQUIV:
	  case IVL_LO_IMPL:
	    draw_equiv_impl_in_scope(lptr);
	    return;

	  case IVL_LO_NAND:
	    ltype = "NAND";
	    lcasc = "AND";
	    identity_val = '1';
	    break;

	  case IVL_LO_NOR:
	    ltype = "NOR";
	    lcasc = "OR";
	    break;

	  case IVL_LO_NOT:
	    ltype = "NOT";
	    break;

	  case IVL_LO_OR:
	    ltype = "OR";
	    break;

	  case IVL_LO_XNOR:
	    ltype = "XNOR";
	    lcasc = "XOR";
	    break;

	  case IVL_LO_XOR:
	    ltype = "XOR";
	    break;

	  case IVL_LO_CMOS:
	    ltype = "CMOS";
	    break;

	  case IVL_LO_PMOS:
	    ltype = "PMOS";
	    break;

	  case IVL_LO_NMOS:
	    ltype = "NMOS";
	    break;

	  case IVL_LO_RCMOS:
	    ltype = "RCMOS";
	    break;

	  case IVL_LO_RPMOS:
	    ltype = "RPMOS";
	    break;

	  case IVL_LO_RNMOS:
	    ltype = "RNMOS";
	    break;

	  case IVL_LO_NOTIF0:
	    ltype = "NOTIF0";
	    break;

	  case IVL_LO_NOTIF1:
	    ltype = "NOTIF1";
	    break;

	  default:
	    fprintf(stderr, "vvp.tgt: error: Unhandled logic type: %d\n",
		    ivl_logic_type(lptr));
	    ltype = "?";
	    break;
      }

      if (!lcasc)
	lcasc = ltype;
      char functor_type[32], event_cascade[32];
      unsigned event_synchronous = ivl_logic_event_synchronous(lptr);
      unsigned signed_xz_mask = ivl_logic_signed_xz_mask(lptr);
      if (signed_xz_mask) {
	    assert(ivl_logic_pins(lptr) <= 3);
	    snprintf(functor_type, sizeof functor_type, "%s/sxz%u%s",
		     ltype, signed_xz_mask, event_synchronous ? "/event" : "");
	    ltype = functor_type;
      } else if (event_synchronous) {
	    snprintf(functor_type, sizeof functor_type, "%s/event", ltype);
	    snprintf(event_cascade, sizeof event_cascade, "%s/event", lcasc);
	    ltype = functor_type;
	    lcasc = event_cascade;
      }


	/* Get all the input label that I will use for parameters to
	   the functor that I create later. */
      assert(ivl_logic_pins(lptr) > 0);
      ninp = ivl_logic_pins(lptr) - 1;
      unsigned padded_inputs = signed_xz_mask && ninp == 1 ? 1 : 4;
      input_strings = calloc(ninp, sizeof(char*));
      for (pdx = 0 ;  pdx < (unsigned)ninp ;  pdx += 1)
	    input_strings[pdx] = draw_net_input(ivl_logic_pin(lptr, pdx+1));

      level = 0;
      while (ninp) {
	    unsigned inst;
	    for (inst = 0; inst < (unsigned)ninp; inst += 4) {
		  if (ninp > 4)
			fprintf(vvp_out, "L_%p/%d/%u .functor %s %u",
				lptr, level, inst, lcasc, vector_width);
		  else {
			fprintf(vvp_out, "L_%p%s .functor %s %u",
				lptr, need_delay_flag? "/d" : "",
				ltype, vector_width);

			if (str0 != IVL_DR_STRONG || str1 != IVL_DR_STRONG)
			      fprintf(vvp_out, " [%d %d]", str0, str1);

		  }
		  for (pdx = inst; pdx < (unsigned)ninp && pdx < inst+4 ; pdx += 1) {
			if (level) {
			      fprintf(vvp_out, ", L_%p/%d/%u",
				      lptr, level - 1, pdx*4);
			} else {
			      fprintf(vvp_out, ", %s", input_strings[pdx]);
			}
		  }
		  for ( ;  pdx < inst+padded_inputs ;  pdx += 1) {
			unsigned wdx;
			fprintf(vvp_out, ", C4<");
			for (wdx = 0 ; wdx < vector_width ;  wdx += 1)
			      fprintf(vvp_out, "%c", identity_val);
			fprintf(vvp_out, ">");
		  }

		  fprintf(vvp_out, ";\n");
	    }
	    if (ninp > 4)
		  ninp = (ninp+3) / 4;
	    else
		  ninp = 0;
	    level += 1;
      }

	/* Free the array of char*. The strings themselves are
	   persistent, held by the ivl_nexus_t objects. */
      free(input_strings);

	/* Generate a delay when needed. */
      if (need_delay_flag) draw_logic_delay(lptr);
}

/* ANYEDGE inputs normally wake on every object delivery because class
 * property mutation aliases intentionally re-deliver their root handle.
 * Direct object-handle controls instead compare handle identity. Keep runs of
 * those two semantics in separate (at most four-input) VVP functors. */
static unsigned anyedge_group_end_(ivl_event_t obj, unsigned first,
                                   unsigned nany, unsigned limit)
{
      int handle_change = ivl_event_any_is_obj_handle_change(obj, first);
      unsigned top = first + 1;
      while (top < nany && top - first < limit
             && ivl_event_any_is_obj_handle_change(obj, top) == handle_change)
            top += 1;
      return top;
}

static unsigned anyedge_group_count_(ivl_event_t obj, unsigned nany,
                                     unsigned limit)
{
      unsigned count = 0;
      for (unsigned idx = 0; idx < nany; count += 1)
            idx = anyedge_group_end_(obj, idx, nany, limit);
      return count;
}

static void draw_event_in_scope(ivl_event_t obj, int class_definition)
{
      char tmp[4][32];

      int declaration_only;
      if (ivl_event_class_declaration(obj, &declaration_only) && class_definition) {
	    int is_array = ivl_event_is_array(obj);
	    fprintf(vvp_out, " .class/member \"%s\" %d %d 0 0 %u 0",
		    vvp_mangle_name(ivl_event_basename(obj)),
		    is_array ? vpiNamedEventArray : vpiNamedEvent,
		    ivl_event_lifetime(obj) == IVL_VLT_STATIC,
		    is_array ? ivl_event_array_count(obj) : 0);
	    if (is_array)
		  fprintf(vvp_out, " [%ld:%ld]", ivl_event_array_msb(obj),
			  ivl_event_array_lsb(obj));
	    fputs(";\n", vvp_out);
      }
      if (declaration_only)
	    return;

      if (ivl_event_is_array(obj)) {
	    fprintf(vvp_out, "E_%p .event %s\"%s\", %u, %ld, %ld, %u;\n",
		    obj, event_storage_flag_str(obj),
		    vvp_mangle_name(ivl_event_basename(obj)),
		    ivl_event_array_base(obj), ivl_event_array_msb(obj),
		    ivl_event_array_lsb(obj), ivl_event_array_count(obj));
	    return;
      }

      const unsigned ntmp = sizeof(tmp) / sizeof(tmp[0]);

	/* A virtual-interface edge event (@(edge vif.sig) / a direct
	   interface-port member) is serviced at run time by the
	   %wait/vif/<edge> opcode, which resolves the signal's edge functor
	   from the vif object dynamically — it never waits on this E_ record.
	   Emitting the usual edge-probe functors here would wire a
	   posedge/negedge/anyedge functor onto the vif HANDLE net (an object
	   net); when the handle is assigned its object at binding, that
	   functor's recv_object fires and asserts (posedge/negedge are not
	   implemented for object values). Emit a plain named-event record
	   instead so the label resolves but no spurious functor is created. */
      if (ivl_event_is_vif_posedge(obj) || ivl_event_is_vif_negedge(obj)
	  || ivl_event_is_vif_anyedge(obj)) {
	    fprintf(vvp_out, "E_%p .event \"%s\";\n", obj,
		    vvp_mangle_name(ivl_event_basename(obj)));
	    return;
      }

      unsigned nany = ivl_event_nany(obj);
      unsigned nneg = ivl_event_nneg(obj);
      unsigned npos = ivl_event_npos(obj);
      unsigned nedg = ivl_event_nedg(obj);

      unsigned cnt = 0;

      /* Figure out how many probe functors are needed. */
      if (nany > 0)
	    cnt += anyedge_group_count_(obj, nany, ntmp);

      if (nneg > 0)
	    cnt += (nneg+ntmp-1) / ntmp;

      if (npos > 0)
	    cnt += (npos+ntmp-1) / ntmp;

      if (nedg > 0)
	    cnt += (nedg+ntmp-1) / ntmp;

      if (cnt == 0) {
	      /* If none are needed, then this is a named event. The
		 code needed is easy. */
	    fprintf(vvp_out, "E_%p .event %s\"%s\";\n", obj,
		    event_storage_flag_str(obj),
		    vvp_mangle_name(ivl_event_basename(obj)));

      } else if (cnt > 1) {
	      /* There are a bunch of events that need to be event/or
		 combined. */
	    unsigned idx;
	    unsigned ecnt = 0;

	    for (idx = 0 ;  idx < nany ;  ecnt += 1) {
		  unsigned sub, top;

		  top = anyedge_group_end_(obj, idx, nany, ntmp);
		  for (sub = idx ;  sub < top ;  sub += 1) {
			ivl_nexus_t nex = ivl_event_any(obj, sub);
			strncpy(tmp[sub-idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }

		  fprintf(vvp_out, "E_%p/%u .event %s", obj, ecnt,
			  ivl_event_any_is_obj_handle_change(obj, idx)
				? "handleedge" : "anyedge");
		  for (sub = idx ;  sub < top ;  sub += 1)
			fprintf(vvp_out, ", %s", tmp[sub-idx]);

		  fprintf(vvp_out, ";\n");
		  idx = top;
	    }

	    for (idx = 0 ;  idx < nneg ;  idx += ntmp, ecnt += 1) {
		  unsigned sub, top;

		  top = idx + ntmp;
		  if (nneg < top)
			top = nneg;
		  for (sub = idx ;  sub < top ;  sub += 1) {
			ivl_nexus_t nex = ivl_event_neg(obj, sub);
			strncpy(tmp[sub-idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }

		  fprintf(vvp_out, "E_%p/%u .event negedge", obj, ecnt);
		  for (sub = idx ;  sub < top ;  sub += 1)
			fprintf(vvp_out, ", %s", tmp[sub-idx]);

		  fprintf(vvp_out, ";\n");
	    }

	    for (idx = 0 ;  idx < npos ;  idx += ntmp, ecnt += 1) {
		  unsigned sub, top;

		  top = idx + ntmp;
		  if (npos < top)
			top = npos;
		  for (sub = idx ;  sub < top ;  sub += 1) {
			ivl_nexus_t nex = ivl_event_pos(obj, sub);
			strncpy(tmp[sub-idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }

		  fprintf(vvp_out, "E_%p/%u .event posedge", obj, ecnt);
		  for (sub = idx ;  sub < top ;  sub += 1)
			fprintf(vvp_out, ", %s", tmp[sub-idx]);

		  fprintf(vvp_out, ";\n");
	    }

	    for (idx = 0 ;  idx < nedg ;  idx += ntmp, ecnt += 1) {
		  unsigned sub, top;

		  top = idx + ntmp;
		  if (nedg < top)
			top = nedg;
		  for (sub = idx ;  sub < top ;  sub += 1) {
			ivl_nexus_t nex = ivl_event_edg(obj, sub);
			strncpy(tmp[sub-idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }

		  fprintf(vvp_out, "E_%p/%u .event edge", obj, ecnt);
		  for (sub = idx ;  sub < top ;  sub += 1)
			fprintf(vvp_out, ", %s", tmp[sub-idx]);

		  fprintf(vvp_out, ";\n");
	    }

	    assert(ecnt == cnt);

	    fprintf(vvp_out, "E_%p .event/or", obj);
	    fprintf(vvp_out, " E_%p/0",  obj);

	    for (idx = 1 ;  idx < cnt ;  idx += 1)
		  fprintf(vvp_out, ", E_%p/%u", obj, idx);

	    fprintf(vvp_out, ";\n");

      } else {
	    unsigned num_input_strings = nany + nneg + npos + nedg;
	    unsigned idx;
	    const char*edge = 0;

	    assert(num_input_strings <= ntmp);

	    if (nany > 0) {
		  assert((nneg + npos + nedg) == 0);
		  assert(anyedge_group_end_(obj, 0, nany, ntmp) == nany);
		  edge = ivl_event_any_is_obj_handle_change(obj, 0)
		       ? "handleedge" : "anyedge";

		  for (idx = 0 ;  idx < nany ;  idx += 1) {
			ivl_nexus_t nex = ivl_event_any(obj, idx);
			strncpy(tmp[idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }

	    } else if (nneg > 0) {
		  assert((nany + npos + nedg) == 0);
		  edge = "negedge";

		  for (idx = 0 ;  idx < nneg ;  idx += 1) {
			ivl_nexus_t nex = ivl_event_neg(obj, idx);
			strncpy(tmp[idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }

	    } else if (npos > 0) {
		  assert((nany + nneg + nedg) == 0);
		  edge = "posedge";

		  for (idx = 0 ;  idx < npos ;  idx += 1) {
			ivl_nexus_t nex = ivl_event_pos(obj, idx);
			strncpy(tmp[idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }
	    } else {
		  assert((nany + nneg + npos) == 0);
		  edge = "edge";

		  for (idx = 0 ;  idx < nedg ;  idx += 1) {
			ivl_nexus_t nex = ivl_event_edg(obj, idx);
			strncpy(tmp[idx], draw_input_from_net(nex, ivl_event_scope(obj)), sizeof(tmp[0]));
		  }
	    }

	    fprintf(vvp_out, "E_%p .event %s", obj, edge);
	    for (idx = 0 ;  idx < num_input_strings ;  idx += 1) {
		  fprintf(vvp_out, ", %s", tmp[idx]);
	    }
	    fprintf(vvp_out, ";\n");
      }
}

/*
 * This function draws any functors needed to calculate the input to
 * this nexus, and leaves in the data array strings that can be used
 * as functor arguments. The strings are from the draw_net_input
 * function, which in turn returns nexus names, so the strings are
 * safe to pass around.
 */
static void draw_lpm_data_inputs(ivl_lpm_t net, unsigned base,
				 unsigned ndata, const char**src_table)
{
      unsigned idx;
      for (idx = 0 ;  idx < ndata ;  idx += 1) {
	    ivl_nexus_t nex = ivl_lpm_data(net, base+idx);
	    src_table[idx] = draw_net_input(nex);
      }
}

/*
 * If needed, draw a .delay node to delay the output from the LPM
 * device. Return the "/d" string if we drew this .delay node, or the
 * "" string if the node was not needed. The caller uses that string
 * to modify labels that are generated.
 */
static const char* draw_lpm_output_delay(ivl_lpm_t net, ivl_variable_type_t dt)
{
      ivl_expr_t d_rise = ivl_lpm_delay(net, 0);
      ivl_expr_t d_fall = ivl_lpm_delay(net, 1);
      ivl_expr_t d_decay = ivl_lpm_delay(net, 2);
      unsigned width = ivl_lpm_width(net);

	/* The comparison and reduction operators only have a single output
	 * bit to delay. */
      switch (ivl_lpm_type(net)) {
	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_RE_AND:
	  case IVL_LPM_RE_OR:
	  case IVL_LPM_RE_XOR:
	  case IVL_LPM_RE_NAND:
	  case IVL_LPM_RE_NOR:
	  case IVL_LPM_RE_XNOR:
            width = 1;
	  default:
            break;
      }

      if (dt == IVL_VT_REAL) width = 0;

      const char*dly = "";
      if (d_rise != 0) {
	    draw_delay(net, width, 0, d_rise, d_fall, d_decay, 0, 0);
	    dly = "/d";
      }

      return dly;
}

static void draw_lpm_abs(ivl_lpm_t net)
{
      const char*src_table[1];
      ivl_variable_type_t dt = data_type_of_nexus(ivl_lpm_data(net,0));
      const char*dly;

      draw_lpm_data_inputs(net, 0, 1, src_table);

      dly = draw_lpm_output_delay(net, dt);

      fprintf(vvp_out, "L_%p%s .abs %s;\n",
	      net, dly, src_table[0]);
}

static void draw_lpm_cast_int2(ivl_lpm_t net)
{
      const char*src_table[1];
      const char*dly;

      draw_lpm_data_inputs(net, 0, 1, src_table);

      dly = draw_lpm_output_delay(net, IVL_VT_BOOL);

      fprintf(vvp_out, "L_%p%s .cast/2 %u, %s;\n",
	      net, dly, ivl_lpm_width(net), src_table[0]);
}

static void draw_lpm_cast_int(ivl_lpm_t net)
{
      const char*src_table[1];
      const char*dly;

      draw_lpm_data_inputs(net, 0, 1, src_table);

      dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      fprintf(vvp_out, "L_%p%s .cast/int %u, %s;\n",
	      net, dly, ivl_lpm_width(net), src_table[0]);
}

static void draw_lpm_cast_real(ivl_lpm_t net)
{
      const char*src_table[1];
      const char*dly;
      const char*is_signed = "";

      draw_lpm_data_inputs(net, 0, 1, src_table);

      dly = draw_lpm_output_delay(net, IVL_VT_REAL);

      if (ivl_lpm_signed(net)) is_signed = ".s";

      const char*width = ivl_lpm_type(net) == IVL_LPM_CAST_REAL32
	    ? "32" : "";
      fprintf(vvp_out, "L_%p%s .cast/real%s%s %s;\n",
	      net, dly, width, is_signed, src_table[0]);
}

static void draw_lpm_add(ivl_lpm_t net)
{
      const char*src_table[2];
      unsigned width;
      const char*type = "";
      ivl_variable_type_t dta = data_type_of_nexus(ivl_lpm_data(net,0));
      ivl_variable_type_t dtb = data_type_of_nexus(ivl_lpm_data(net,1));
      ivl_variable_type_t dto = IVL_VT_LOGIC;
      const char*dly;

      if (dta == IVL_VT_REAL || dtb == IVL_VT_REAL)
	    dto = IVL_VT_REAL;

      width = ivl_lpm_width(net);

      switch (ivl_lpm_type(net)) {
	  case IVL_LPM_ADD:
	    if (dto == IVL_VT_REAL)
		  type = "sum.r";
	    else
		  type = "sum";
	    break;
	  case IVL_LPM_SUB:
	    if (dto == IVL_VT_REAL)
		  type = "sub.r";
	    else
		  type = "sub";
	    break;
	  case IVL_LPM_MULT:
	    if (dto == IVL_VT_REAL)
		  type = "mult.r";
	    else
		  type = "mult";
	    break;
	  case IVL_LPM_DIVIDE:
	    if (dto == IVL_VT_REAL)
		  type = "div.r";
	    else if (ivl_lpm_signed(net))
		  type = "div.s";
	    else
		  type = "div";
	    break;
	  case IVL_LPM_MOD:
	    if (dto == IVL_VT_REAL)
		  type = "mod.r";
	    else if (ivl_lpm_signed(net))
		  type = "mod.s";
	    else
		  type = "mod";
	    break;
	  case IVL_LPM_POW:
	    if (dto == IVL_VT_REAL)
		  type = "pow.r";
	    else if (ivl_lpm_signed(net))
		  type = "pow.s";
	    else
		  type = "pow";
	    break;
	  default:
	    assert(0);
      }

      draw_lpm_data_inputs(net, 0, 2, src_table);

      dly = draw_lpm_output_delay(net, dto);

      fprintf(vvp_out, "L_%p%s .arith/%s %u, %s, %s;\n",
	      net, dly, type, width, src_table[0], src_table[1]);
}

/*
* The read port to an array is generated as a single record that takes
* the address as an input.
*/
static void draw_lpm_array(ivl_lpm_t net)
{
      ivl_nexus_t nex;
      ivl_signal_t mem = ivl_lpm_array(net);
      const char*tmp;

      nex = ivl_lpm_select(net);
      tmp = draw_net_input(nex);

      if (ivl_lpm_clk(net)) {
	    const char*address = tmp;
	    const char*clock = draw_net_input(ivl_lpm_clk(net));
	    const char*enable = draw_net_input(ivl_lpm_enable(net));
	    const char*data = draw_net_input(ivl_lpm_data(net, 0));
	    fprintf(vvp_out,
		    "L_%p .array/port v%p, %s, %s, %s, %s, %u;\n",
		    net, mem, address, clock, enable, data,
		    ivl_lpm_negedge(net));
      } else {
	    fprintf(vvp_out, "L_%p .array/port v%p, %s;\n", net, mem, tmp);
      }
}

static void draw_lpm_cmp(ivl_lpm_t net)
{
      const char*src_table[2];
      unsigned width;
      const char*type = "";
      const char*signed_string = ivl_lpm_signed(net)? ".s" : "";
      ivl_variable_type_t dta = data_type_of_nexus(ivl_lpm_data(net,0));
      ivl_variable_type_t dtb = data_type_of_nexus(ivl_lpm_data(net,1));
      ivl_variable_type_t dtc = IVL_VT_LOGIC;
      const char*dly;

      if (dta == IVL_VT_REAL || dtb == IVL_VT_REAL)
	    dtc = IVL_VT_REAL;

      width = ivl_lpm_width(net);

      switch (ivl_lpm_type(net)) {
	  case IVL_LPM_CMP_EEQ:
	    assert(dtc != IVL_VT_REAL); /* Should never get here! */
	    type = "eeq";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_EQ:
	    if (dtc == IVL_VT_REAL)
		  type = "eq.r";
	    else
		  type = "eq";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_EQX:
	    assert(dtc != IVL_VT_REAL);
	    type = "eqx";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_EQZ:
	    assert(dtc != IVL_VT_REAL);
	    type = "eqz";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_GE:
	    if (dtc == IVL_VT_REAL) {
		  type = "ge.r";
		  signed_string = "";
	    } else
		  type = "ge";
	    break;
	  case IVL_LPM_CMP_GT:
	    if (dtc == IVL_VT_REAL) {
		  type = "gt.r";
		  signed_string = "";
	    } else
		  type = "gt";
	    break;
	  case IVL_LPM_CMP_NE:
	    if (dtc == IVL_VT_REAL)
		  type = "ne.r";
	    else
		  type = "ne";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_NEE:
	    assert(dtc != IVL_VT_REAL); /* Should never get here! */
	    type = "nee";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_WEQ:
	    assert(dtc != IVL_VT_REAL); /* Should never get here! */
	    type = "weq";
	    signed_string = "";
	    break;
	  case IVL_LPM_CMP_WNE:
	    assert(dtc != IVL_VT_REAL); /* Should never get here! */
	    type = "wne";
	    signed_string = "";
	    break;
	  default:
	    assert(0);
      }

      draw_lpm_data_inputs(net, 0, 2, src_table);

	/* The output of a compare is always logical. */
      dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      fprintf(vvp_out, "L_%p%s .cmp/%s%s %u, %s, %s;\n",
	      net, dly, type, signed_string, width,
	      src_table[0], src_table[1]);
}

/*
 * This function draws the arguments to a .const node using the
 * lpm inputs starting at "start" and for "cnt" inputs. This input
 * count must be <= 4. It is up to the caller to write the header part
 * of the statement, and to organize the data into multiple
 * statements.
 *
 * Return the width of the final concatenation.
 */
static unsigned lpm_concat_inputs(ivl_lpm_t net, unsigned start,
				  unsigned cnt, const char*src_table[])
{
      unsigned idx;
      unsigned wid = 0;

      assert(cnt <= 4);

	/* First, draw the [L M N O] part of the statement, the list
	   of widths for the .concat statement. */
      fprintf(vvp_out, "[");

      for (idx = 0 ;  idx < cnt ;  idx += 1) {
	    ivl_nexus_t nex = ivl_lpm_data(net, start+idx);
	    unsigned nexus_width = width_of_nexus(nex);
	    fprintf(vvp_out, " %u", nexus_width);
	    wid += nexus_width;
      }

      for ( ; idx < 4 ;  idx += 1)
	    fprintf(vvp_out, " 0");

      fprintf(vvp_out, "]");


      for (idx = 0 ;  idx < cnt ;  idx += 1) {
	    fprintf(vvp_out, ", %s", src_table[idx]);
      }

      fprintf(vvp_out, ";\n");
      return wid;
}

/*
 * Implement the general IVL_LPM_CONCAT using .concat nodes. Use as
 * many nested nodes as necessary to support the desired number of
 * input vectors.
 */
static void draw_lpm_concat(ivl_lpm_t net)
{
      const char*src_table[4];
      unsigned icnt = ivl_lpm_size(net);
      const char*dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);
      const char*z = ivl_lpm_type(net)==IVL_LPM_CONCATZ? "8" : "";

      if (icnt <= 4) {
	      /* This is the easiest case. There are 4 or fewer input
		 vectors, so the entire IVL_LPM_CONCAT can be
		 implemented with a single .concat node. */
	    draw_lpm_data_inputs(net, 0, icnt, src_table);
	    fprintf(vvp_out, "L_%p%s .concat%s ", net, dly, z);
	    lpm_concat_inputs(net, 0, icnt, src_table);

      } else {
	      /* If there are more than 4 inputs, things get more
		 complicated. We need to generate a balanced tree of
		 .concat nodes to blend the inputs down to a single
		 root node, that becomes the output from the
		 concatenation. */
	    unsigned idx, depth;
	    struct concat_tree {
		  unsigned base;
		  unsigned wid;
	    } *tree;

	    tree = malloc((icnt + 3)/4 * sizeof(struct concat_tree));

	      /* First, fill in all the leaves with the initial inputs
		 to the tree. After this loop, there are (icnt+3)/4
		 .concat nodes drawn, that together take all the
		 inputs. */
	    for (idx = 0 ;  idx < icnt ;  idx += 4) {
		  unsigned wid = 0;
		  unsigned trans = 4;
		  if ((idx + trans) > icnt)
			trans = icnt - idx;

		  draw_lpm_data_inputs(net, idx, trans, src_table);
		  fprintf(vvp_out, "LS_%p_0_%u .concat%s ", net, idx, z);
		  wid = lpm_concat_inputs(net, idx, trans, src_table);

		  tree[idx/4].base = idx;
		  tree[idx/4].wid  = wid;
	    }

	      /* icnt is the input count for the level. It is the
		 number of .concats of the previous level that have to
		 be concatenated at the current level. (This is not
		 the same as the bit width.) */
	    icnt = (icnt + 3)/4;

	      /* Tree now has icnt nodes that are depth=0 concat nodes
		 which take in the leaf inputs. The while loop below
		 starts and ends with a tree of icnt nodes. Each time
		 through, there are 1/4 the nodes we started
		 with. Thus, we eventually get down to <=4 nodes, and
		 that is when we fall out of the loop. */

	    depth = 1;
	    while (icnt > 4) {
		  for (idx = 0 ;  idx < icnt ;  idx += 4) {
			unsigned tdx;
			unsigned wid = 0;
			unsigned trans = 4;
			if ((idx+trans) > icnt)
			      trans = icnt - idx;

			fprintf(vvp_out, "LS_%p_%u_%u .concat%s [",
				net, depth, idx, z);

			for (tdx = 0 ;  tdx < trans ;  tdx += 1) {
			      fprintf(vvp_out, " %u", tree[idx+tdx].wid);
			      wid += tree[idx+tdx].wid;
			}

			for ( ;  tdx < 4 ;  tdx += 1)
			      fprintf(vvp_out, " 0");

			fprintf(vvp_out, "]");

			for (tdx = 0; tdx < trans ;  tdx += 1) {
			      fprintf(vvp_out, ", LS_%p_%u_%u", net,
				      depth-1, tree[idx+tdx].base);
			}

			fprintf(vvp_out, ";\n");
			tree[idx/4].base = idx;
			tree[idx/4].wid = wid;
		  }

		  depth += 1;
		  icnt = (icnt + 3)/4;
	    }

	      /* Finally, draw the root node that takes in the final
		 row of tree nodes and generates a single output. */
	    fprintf(vvp_out, "L_%p%s .concat%s [", net, dly, z);
	    for (idx = 0 ;  idx < icnt ;  idx += 1)
		  fprintf(vvp_out, " %u", tree[idx].wid);
	    for ( ;  idx < 4 ;  idx += 1)
		  fprintf(vvp_out, " 0");
	    fprintf(vvp_out, "]");

	    for (idx = 0 ;  idx < icnt ;  idx += 1)
		  fprintf(vvp_out, ", LS_%p_%u_%u",
			  net, depth-1, tree[idx].base);

	    fprintf(vvp_out, ";\n");
	    free(tree);
      }
}

/*
 * Emit a DFF primitive. This uses the following syntax:
 *
 * .dff<variant> <width> <data>, <clock>, <enable>
 *     [, <async-clear>[, <async-set>[, <async-set-value>]]];
 */
static void draw_lpm_ff(ivl_lpm_t net)
{
      ivl_nexus_t nex;
      const char*clk_in;
      const char*d_in;
      const char*e_in;
      const char*clr_in;
      const char*set_in;

	/* Sync set/clear control is not currently supported. This is not
	 * a problem, as synthesis can incorporate this in the D input
	 * expression. All modern synthesis tools do this as a matter of
	 * course, as most cell libraries don't contain flip-flops with
	 * sync set/clear.
	 */
      assert(ivl_lpm_sync_clr(net) == 0);
      assert(ivl_lpm_sync_set(net) == 0);

      unsigned width = ivl_lpm_width(net);
      const char*edge = ivl_lpm_negedge(net) ? "n" : "p";

      nex = ivl_lpm_clk(net);
      assert(nex);
      assert(width_of_nexus(nex) == 1);
      clk_in = draw_net_input(nex);

      nex = ivl_lpm_data(net,0);
      assert(nex);
      assert(width_of_nexus(nex) == width);
      d_in = draw_net_input(nex);

      nex = ivl_lpm_enable(net);
      if (nex) {
	    assert(width_of_nexus(nex) == 1);
	    e_in = draw_net_input(nex);
      } else {
	    e_in = "C4<1>";
      }

      nex = ivl_lpm_async_clr(net);
      if (nex) {
	    assert(width_of_nexus(nex) == 1);
	    clr_in = draw_net_input(nex);
      } else {
	    clr_in = 0;
      }

      nex = ivl_lpm_async_set(net);
      if (nex) {
	    assert(width_of_nexus(nex) == 1);
	    set_in = draw_net_input(nex);
      } else {
	    set_in = 0;
      }

      if (clr_in && set_in) {
	    const char*async_order = ivl_lpm_async_set_priority(net)
				    ? "aset/aclr" : "aclr/aset";
	    fprintf(vvp_out, "L_%p .dff/%s/%s %u ", net, edge,
		    async_order, width);
      } else if (clr_in) {
	    fprintf(vvp_out, "L_%p .dff/%s/aclr %u ", net, edge, width);
      } else if (set_in) {
	    fprintf(vvp_out, "L_%p .dff/%s/aset %u ", net, edge, width);
      } else {
	    fprintf(vvp_out, "L_%p .dff/%s %u ", net, edge, width);
      }

      fprintf(vvp_out, "%s, %s, %s", d_in, clk_in, e_in);

      if (clr_in) {
	    fprintf(vvp_out, ", %s", clr_in);
      }

      if (set_in) {
	    ivl_expr_t val = ivl_lpm_aset_value(net);
	    fprintf(vvp_out, ", %s", set_in);
	    if (val) {
		  unsigned nbits = ivl_expr_width(val);
		  const char*bits = ivl_expr_bits(val);
		  unsigned bb;
		  assert(nbits == width);
		  fprintf(vvp_out, ", C4<");
		  for (bb = 0 ;  bb < nbits;  bb += 1)
			fprintf(vvp_out, "%c", bits[nbits-bb-1]);
		  fprintf(vvp_out, ">");
	    }
      }

      fprintf(vvp_out, ";\n");
}

/*
 * Emit a LATCH primitive. This uses the following syntax:
 *
 * .latch <width> <data>, <enable>;
 */
static void draw_lpm_latch(ivl_lpm_t net)
{
      ivl_nexus_t nex;
      const char*d_in;
      const char*e_in;

      unsigned width = ivl_lpm_width(net);

      nex = ivl_lpm_data(net,0);
      assert(nex);
      assert(width_of_nexus(nex) == width);
      d_in = draw_net_input(nex);

      nex = ivl_lpm_enable(net);
      assert(nex);
      assert(width_of_nexus(nex) == 1);
      e_in = draw_net_input(nex);

      fprintf(vvp_out, "L_%p .latch %u %s, %s;\n", net, width, d_in, e_in);
}

static void draw_lpm_shiftl(ivl_lpm_t net)
{
      unsigned width = ivl_lpm_width(net);
      const char* signed_flag = ivl_lpm_signed(net)? "s" : "";
      const char*dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      const char *lval = draw_net_input(ivl_lpm_data(net, 0));
      const char *rval = draw_net_input(ivl_lpm_data(net, 1));

      if (ivl_lpm_type(net) == IVL_LPM_SHIFTR)
	    fprintf(vvp_out, "L_%p%s .shift/r%s %u", net, dly, signed_flag,
	            width);
      else
	    fprintf(vvp_out, "L_%p%s .shift/l %u", net, dly, width);

      if (ivl_lpm_shift_signed_xz(net))
	    fprintf(vvp_out, ", %u", ivl_lpm_shift_coalesce(net) ? 3u : 1u);
      fprintf(vvp_out, ", %s, %s;\n", lval, rval);
}

static void draw_type_string_of_nex(ivl_nexus_t nex)
{
      switch (data_type_of_nexus(nex)) {
	  case IVL_VT_REAL:
	    fprintf(vvp_out, "r");
	    break;
	  case IVL_VT_LOGIC:
          case IVL_VT_BOOL:
	    fprintf(vvp_out, "v%u", width_of_nexus(nex));
	    break;
	  default:
	    assert(0);
	    break;
      }
}

/* Check to see if the output of the system function is connected with
 * a modpath. */
static int sfunc_has_modpath_output(ivl_lpm_t lptr)
{
	/* The q port is the output connection (nexus). */
      ivl_nexus_t nex = ivl_lpm_q(lptr);
      ivl_scope_t scope = ivl_lpm_scope(lptr);
      unsigned idx;

	/* Check to see if there is a signal connected to the output. */
      for (idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nex, idx);
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
	    if (sig == 0) continue;
	      /* The modpath will be connected to the system function
	       * output. */
	    if ((ivl_signal_scope(sig) == scope) &&
	        (ivl_signal_port(sig) == IVL_SIP_OUTPUT) &&
	        (ivl_signal_npath(sig))) return 1;
      }

      return 0;
}

/* Emit a definition for a net that has a delay or modpath. */
static void draw_sfunc_output_def(ivl_lpm_t net, char type)
{
      ivl_nexus_t nex = ivl_lpm_q(net);
      const char *suf = (type == 'd') ? "/d" : "";

      switch (data_type_of_nexus(nex)) {
	case IVL_VT_REAL:
	    fprintf(vvp_out, "v%p_0 .net/real *\"_%c%p\", 0 0, L_%p%s;\n",
	            net, type, net, net, suf);
	    break;
	case IVL_VT_LOGIC:
	case IVL_VT_BOOL:
	    fprintf(vvp_out, "v%p_0 .net *\"_%c%p\", %u 0, L_%p%s;\n",
	            net, type, net, width_of_nexus(nex)-1, net, suf);
	    break;
	default:
	    assert(0);
	    break;
      }
}

static void draw_lpm_sfunc(ivl_lpm_t net)
{
      unsigned idx;

      ivl_variable_type_t dt = data_type_of_nexus(ivl_lpm_q(net));
      const char*dly = draw_lpm_output_delay(net, dt);

	/* Get all the input labels that I will use for net signals that
	   connect to the inputs of the function. */
      unsigned ninp = ivl_lpm_size(net);
      const char**input_strings = calloc(ninp, sizeof(char*));
      for (idx = 0 ;  idx < ninp ;  idx += 1)
	    input_strings[idx] = draw_net_input(ivl_lpm_data(net, idx));

	/* Because vvp uses a wide functor for the output of a system
	 * function we need to define the output delay net when needed,
	 * otherwise it will not be cleaned up correctly (gives a
	 * valgrind warning). */
      if (*dly != 0) {
	    draw_sfunc_output_def(net, 'd');
      }
	/* The same situation exists if a modpath is used to connect the
	 * system function output to the true output signal. For this case
	 * the modpath is the only thing connected to the UDP output. */
      if (sfunc_has_modpath_output(net)) {
	    draw_sfunc_output_def(net, 'm');
      }

      if (ivl_lpm_trigger(net))
            fprintf(vvp_out, "L_%p%s .sfunc/e %u %u \"%s\", E_%p", net, dly,
                    ivl_file_table_index(ivl_lpm_file(net)),
                    ivl_lpm_lineno(net), ivl_lpm_string(net),
                    ivl_lpm_trigger(net));
      else
            fprintf(vvp_out, "L_%p%s .sfunc %u %u \"%s\"", net, dly,
                    ivl_file_table_index(ivl_lpm_file(net)),
                    ivl_lpm_lineno(net), ivl_lpm_string(net));

	/* Print the function type descriptor string. */
      fprintf(vvp_out, ", \"");

      draw_type_string_of_nex(ivl_lpm_q(net));

      for (idx = 0 ;  idx < ivl_lpm_size(net) ;  idx += 1)
	    draw_type_string_of_nex(ivl_lpm_data(net,idx));

      fprintf(vvp_out, "\"");

      for (idx = 0 ;  idx < ivl_lpm_size(net) ;  idx += 1) {
	    fprintf(vvp_out, ", %s", input_strings[idx]);
      }

      fprintf(vvp_out, ";\n");
}

static void draw_lpm_ufunc(ivl_lpm_t net)
{
      unsigned idx;
      unsigned ninp;
      const char**input_strings;
      ivl_scope_t def = ivl_lpm_define(net);

      ivl_variable_type_t dt = data_type_of_nexus(ivl_lpm_q(net));
      const char*dly = draw_lpm_output_delay(net, dt);

      const char*type_string = "";
      const char*mangled = vvp_mangle_id(ivl_scope_name(def));
      note_td_reference(mangled);
      switch (dt) {
	  case IVL_VT_REAL:
		type_string = "/real";
		break;
	  case IVL_VT_BOOL:
	  case IVL_VT_LOGIC:
		type_string = "/vec4";
		break;
	  default:
		break;
      }

	/* Get all the input labels that I will use for net signals that
	   connect to the inputs of the function. */
      ninp = ivl_lpm_size(net);
      input_strings = calloc(ninp, sizeof(char*));
      for (idx = 0 ;  idx < ninp ;  idx += 1)
	    input_strings[idx] = draw_net_input(ivl_lpm_data(net, idx));

	/* A fixed unpacked-array formal is stored as an array variable, not as
	   independently named vector variables. Create a constant read port for
	   every word so that the .ufunc input copier can address each destination
	   through the same kind of functor label used for scalar formals. The
	   function scope (and therefore the array declaration) is emitted later;
	   the VVP array loader intentionally supports these forward references. */
      {
	    unsigned formal;
	    unsigned formal_count = ivl_scope_ports(def);
	    for (formal = 1 ; formal < formal_count ; formal += 1) {
		  ivl_signal_t psig = ivl_scope_port(def, formal);
		  if (ivl_signal_dimensions(psig) == 0)
			continue;

		  unsigned word_count = ivl_signal_array_count(psig);
		  unsigned word;
		  for (word = 0 ; word < word_count ; word += 1) {
			fprintf(vvp_out,
			        "v%p_%u .array/port v%p, %u;\n",
			        psig, word, psig, word);
		  }
	    }
      }

      if (ivl_lpm_trigger(net)) {
	    assert(ninp > 0);
	    fprintf(vvp_out, "L_%p%s .ufunc/e TD_%s, %u, E_%p", net, dly,
	            mangled,
	            ivl_lpm_width(net), ivl_lpm_trigger(net));
      } else
	    fprintf(vvp_out, "L_%p%s .ufunc%s TD_%s, %u", net, dly, type_string,
	            mangled,
	            ivl_lpm_width(net));

	/* Print all the net signals that connect to the input of the
	   function. */
      for (idx = 0 ;  idx < ninp ;  idx += 1) {
	    fprintf(vvp_out, ", %s", input_strings[idx]);
      }
      free(input_strings);

	/* Now print all the variables in the function scope that
	   receive the input values given in the previous list. Fixed
	   unpacked-array formals are represented by one LPM input and one
	   function-scope variable per array word. */
      {
	    unsigned flat_port = 0;
	    unsigned formal;
	    unsigned formal_count = ivl_scope_ports(def);

	    assert(formal_count > 0);
	    for (formal = 1 ; formal < formal_count ; formal += 1) {
		  ivl_signal_t psig = ivl_scope_port(def, formal);
		  unsigned word_count = ivl_signal_dimensions(psig)
		        ? ivl_signal_array_count(psig) : 1;
		  unsigned word;

		  for (word = 0 ; word < word_count ; word += 1) {
			if (flat_port == 0)
			      fprintf(vvp_out, " (");
			else
			      fprintf(vvp_out, ", ");
			fprintf(vvp_out, "v%p_%u", psig, word);
			flat_port += 1;
		  }
	    }
	    assert(flat_port == ninp);
      }

      if (ninp == 0)
	    fprintf(vvp_out, ",");
      else
	    fprintf(vvp_out, ")");
#if 0
	/* Now print the reference to the signal from which the
	   result is collected. */
      { ivl_signal_t psig = ivl_scope_port(def, 0);
        assert(ivl_lpm_width(net) == ivl_signal_width(psig));
	assert(ivl_signal_dimensions(psig) == 0);

	fprintf(vvp_out, " v%p_0", psig);
      }
#endif
        /* Finally, print the scope identifier. */
      fprintf(vvp_out, " S_%p;\n", def);
}

/*
 * Handle a PART SELECT device. This has a single input and output,
 * plus an optional extra input that is a non-constant base.
 */
static int part_is_force_rhs_slice_(ivl_lpm_t net)
{
      ivl_nexus_t output = ivl_lpm_q(net);
      for (unsigned idx = 0; idx < ivl_nexus_ptrs(output); idx += 1) {
	    ivl_signal_t sig = ivl_nexus_ptr_sig(ivl_nexus_ptr(output, idx));
	    if (sig && ivl_signal_local(sig)
		&& ivl_signal_attr(sig, "_ivl_force_rhs_slice"))
		  return 1;
      }
      return 0;
}

static void draw_lpm_part(ivl_lpm_t net)
{
      unsigned width, base;
      ivl_nexus_t sel;

      const char*input = draw_net_input(ivl_lpm_data(net, 0));
      const char*dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      width = ivl_lpm_width(net);
      base = ivl_lpm_base(net);
      sel = ivl_lpm_data(net,1);

      if (sel == 0) {
	    const char*mode = "";
	    if (part_is_force_rhs_slice_(net))
		  mode = "/force";
	    else if (ivl_lpm_part_event_direct(net))
		  mode = "/event/direct";
	    else if (ivl_lpm_event_synchronous(net))
		  mode = "/event";
	    fprintf(vvp_out, "L_%p%s .part%s %s", net, dly, mode, input);
	    fprintf(vvp_out, ", %u, %u;\n", base, width);
      } else {
	    const char*sel_symbol = draw_net_input(sel);
	    fprintf(vvp_out, "L_%p%s .part/v%s %s", net, dly,
	                     (ivl_lpm_signed(net) ? ".s" : ""),
	                     input);
	    fprintf(vvp_out, ", %s", sel_symbol);
	    fprintf(vvp_out, ", %u;\n", width);
      }
}

/*
 * Handle a PART SELECT PV device. Generate a .part/pv node that
 * includes the part input, and the geometry of the part.
 */
static void draw_lpm_part_pv(ivl_lpm_t net)
{
      unsigned width = ivl_lpm_width(net);
      unsigned base  = ivl_lpm_base(net);
      unsigned signal_width = width_of_nexus(ivl_lpm_q(net));

      const char*input = draw_net_input(ivl_lpm_data(net, 0));

      fprintf(vvp_out, "L_%p .part/pv %s", net, input);
      fprintf(vvp_out, ", %u, %u, %u;\n", base, width, signal_width);
}

/*
 * Draw unary reduction devices.
 */
static void draw_lpm_re(ivl_lpm_t net, const char*type)
{
      const char*input = draw_net_input(ivl_lpm_data(net, 0));
      const char*dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      const char*flag = ivl_lpm_reduce_signed_xz(net) ? ", 1" : "";
      fprintf(vvp_out, "L_%p%s .reduce/%s %s%s;\n", net, dly, type, input, flag);
}

static void draw_lpm_repeat(ivl_lpm_t net)
{
      const char*input = draw_net_input(ivl_lpm_data(net, 0));
      const char*dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      fprintf(vvp_out, "L_%p%s .repeat %u, %u, %s;\n", net, dly,
	      ivl_lpm_width(net), ivl_lpm_size(net), input);
}

static void draw_lpm_sign_ext(ivl_lpm_t net)
{
      const char*input = draw_net_input(ivl_lpm_data(net, 0));
      const char*dly = draw_lpm_output_delay(net, IVL_VT_LOGIC);

      fprintf(vvp_out, "L_%p%s .extend/s %u, %s;\n",
	      net, dly, ivl_lpm_width(net), input);
}

static void draw_lpm_vif_proxy(ivl_lpm_t net)
{
      char kind;
      switch (ivl_lpm_vif_struct_leaf_type(net)) {
          case IVL_VT_BOOL:
          case IVL_VT_LOGIC:  kind = 'v'; break;
          case IVL_VT_REAL:   kind = 'r'; break;
          case IVL_VT_STRING: kind = 's'; break;
          case IVL_VT_CLASS:  kind = 'o'; break;
          default:           kind = 0; break;
      }
      if (kind) {
            ivl_nexus_t root_nex = ivl_lpm_data(net, 0);
            unsigned word = ivl_lpm_vif_root_word(net);
            if (word == UINT_MAX) {
                  const char*root = draw_input_from_net(root_nex, ivl_lpm_scope(net));
                  fprintf(vvp_out, "L_%p .struct/leaf %s", net, root);
            } else {
                  ivl_signal_t array = 0;
                  for (unsigned idx = 0; idx < ivl_nexus_ptrs(root_nex); ++idx) {
                        ivl_nexus_ptr_t ptr = ivl_nexus_ptr(root_nex, idx);
                        ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
                        if (sig && ivl_signal_type(sig) == IVL_SIT_REG
                            && ivl_signal_data_type(sig) == IVL_VT_NO_TYPE
                            && ivl_signal_dimensions(sig)
                            && ivl_nexus_ptr_pin(ptr) == word) {
                              array = sig;
                              break;
                        }
                  }
                  assert(array);
                  note_array_signal_use(array);
                  fprintf(vvp_out, "L_%p .struct/leaf v%p, %u", net, array, word);
            }
            fprintf(vvp_out, ", %c, %u", kind, ivl_lpm_width(net));
            for (unsigned idx = 0; idx < ivl_lpm_vif_path_count(net); idx += 1)
                  fprintf(vvp_out, ", %u", ivl_lpm_vif_path(net, idx));
            fprintf(vvp_out, ", %u;\n", ivl_lpm_vif_member(net));
            return;
      }

      const char*root = draw_net_input(ivl_lpm_data(net, 0));
      unsigned idx;
      fprintf(vvp_out, "L_%p .vifproxy L_%p/valid, %u, %s, %u, %u, %u",
              net, net, ivl_lpm_width(net), root, ivl_lpm_vif_root_word(net),
              ivl_lpm_vif_member(net), ivl_lpm_vif_word(net));
      for (idx = 0; idx < ivl_lpm_vif_path_count(net); idx += 1)
            fprintf(vvp_out, ", %u", ivl_lpm_vif_path(net, idx));
      fprintf(vvp_out, ";\n");
}

static void draw_lpm_in_scope(ivl_lpm_t net)
{
      switch (ivl_lpm_type(net)) {
          case IVL_LPM_VIF_PROXY:
            draw_lpm_vif_proxy(net);
            return;

	  case IVL_LPM_ABS:
	    draw_lpm_abs(net);
	    return;

	  case IVL_LPM_CAST_INT:
	    draw_lpm_cast_int(net);
	    return;

	  case IVL_LPM_CAST_INT2:
	    draw_lpm_cast_int2(net);
	    return;

	  case IVL_LPM_CAST_REAL:
	  case IVL_LPM_CAST_REAL32:
	    draw_lpm_cast_real(net);
	    return;

	  case IVL_LPM_ADD:
	  case IVL_LPM_SUB:
	  case IVL_LPM_MULT:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_POW:
	    draw_lpm_add(net);
	    return;

	  case IVL_LPM_ARRAY:
	    draw_lpm_array(net);
	    return;

	  case IVL_LPM_PART_VP:
	    draw_lpm_part(net);
	    return;

	  case IVL_LPM_PART_PV:
	    draw_lpm_part_pv(net);
	    return;

	  case IVL_LPM_CONCAT:
	  case IVL_LPM_CONCATZ:
	    draw_lpm_concat(net);
	    return;

	  case IVL_LPM_FF:
	    draw_lpm_ff(net);
	    return;

	  case IVL_LPM_LATCH:
	    draw_lpm_latch(net);
	    return;

	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_CMP_WEQ:
	  case IVL_LPM_CMP_WNE:
	    draw_lpm_cmp(net);
	    return;

	  case IVL_LPM_MUX:
	    draw_lpm_mux(net);
	    return;

	  case IVL_LPM_RE_AND:
	    draw_lpm_re(net, "and");
	    return;
	  case IVL_LPM_RE_OR:
	    draw_lpm_re(net, "or");
	    return;
	  case IVL_LPM_RE_XOR:
	    draw_lpm_re(net, "xor");
	    return;
	  case IVL_LPM_RE_NAND:
	    draw_lpm_re(net, "nand");
	    return;
	  case IVL_LPM_RE_NOR:
	    draw_lpm_re(net, "nor");
	    return;
	  case IVL_LPM_RE_XNOR:
	    draw_lpm_re(net, "xnor");
	    return;

	  case IVL_LPM_REPEAT:
	    draw_lpm_repeat(net);
	    return;

	  case IVL_LPM_SHIFTL:
	  case IVL_LPM_SHIFTR:
	    draw_lpm_shiftl(net);
	    return;

	  case IVL_LPM_SIGN_EXT:
	    draw_lpm_sign_ext(net);
	    return;

	  case IVL_LPM_SFUNC:
	    draw_lpm_sfunc(net);
	    return;

	  case IVL_LPM_SUBSTITUTE:
	    draw_lpm_substitute(net);
	    return;

	  case IVL_LPM_UFUNC:
	    draw_lpm_ufunc(net);
	    return;

	  default:
	    fprintf(stderr, "XXXX LPM not supported: %s.%s\n",
		    ivl_scope_name(ivl_lpm_scope(net)), ivl_lpm_basename(net));
      }
}


static const char *vvp_port_info_type_str(ivl_signal_port_t ptype)
{
      switch( ptype )
      {
      case IVL_SIP_INPUT :  return "/INPUT";
      case IVL_SIP_OUTPUT : return "/OUTPUT";
      case IVL_SIP_INOUT :  return "/INOUT";
      case IVL_SIP_NONE :   return "/NODIR";
      default :
        abort(); // NO SUPPORT FOR ANYTHING ELSE YET...
      }
}

static ivl_signal_t evcd_signal_on_nexus(ivl_scope_t scope,
                                         ivl_nexus_t nexus,
                                         int allow_local)
{
      ivl_signal_t fallback = 0;
      unsigned idx;

      for (idx = 0; idx < ivl_nexus_ptrs(nexus); idx += 1) {
            ivl_signal_t sig = ivl_nexus_ptr_sig(ivl_nexus_ptr(nexus, idx));
            if (!sig || ivl_signal_scope(sig) != scope) continue;
            if (!fallback) fallback = sig;
            if (!ivl_signal_local(sig) &&
                ivl_signal_port(sig) != IVL_SIP_NONE)
                  return sig;
      }
      return allow_local ? fallback : 0;
}

static ivl_signal_t evcd_port_component_signal(ivl_scope_t scope,
                                                ivl_nexus_t nexus,
                                                const char *port_name,
                                                ivl_signal_port_t port_type,
                                                unsigned port_width,
                                                unsigned *component_width,
                                                int *left, int *right)
{
      unsigned idx;
      ivl_signal_t port_sig = evcd_signal_on_nexus(scope, nexus, 1);
      ivl_nexus_t value_nexus = port_sig
                             ? ivl_signal_nex(port_sig, 0) : nexus;
      ivl_signal_t sig;

      /* A nexus can include several module port signals when logic shares
       * an input.  Prefer the declaration for this port over whichever
       * same-scope port happens to be first on the nexus. */
      if (port_name && *port_name) {
            for (idx = 0; idx < ivl_scope_sigs(scope); idx += 1) {
                  sig = ivl_scope_sig(scope, idx);
                  if (ivl_signal_port(sig) != port_type ||
                      ivl_signal_width(sig) != port_width ||
                      strcmp(ivl_signal_basename(sig), port_name) != 0)
                        continue;
                  *component_width = ivl_signal_width(sig);
                  *left = ivl_signal_packed_dimensions(sig)
                        ? ivl_signal_packed_msb(sig, 0) : 0;
                  *right = ivl_signal_packed_dimensions(sig)
                         ? ivl_signal_packed_lsb(sig, 0) : 0;
                  return sig;
            }
      }

      /* A selected non-ANSI port component is represented by a local
       * temporary on this nexus connected to the declared full signal by a
       * fixed slice, part-select node or concatenation. Recover that signal
       * and the selected range so EVCD emits one component instead of
       * duplicating the whole bus. Do this before accepting a signal on the
       * component nexus: elaboration can mark its generated _ivl temporary
       * as a port signal as well. */
      for (idx = 0; idx < ivl_nexus_ptrs(value_nexus); idx += 1) {
            ivl_nexus_ptr_t ptr = ivl_nexus_ptr(value_nexus, idx);
            ivl_lpm_t lpm = ivl_nexus_ptr_lpm(ptr);
            ivl_switch_t sw = ivl_nexus_ptr_switch(ptr);
            ivl_nexus_t full_nexus;
            unsigned base, part;
            int signal_left, signal_right;

            if (sw && port_type == IVL_SIP_INOUT &&
                ivl_switch_scope(sw) == scope &&
                ivl_switch_type(sw) == IVL_SW_TRAN_VP &&
                ivl_switch_b(sw) == value_nexus) {
                  full_nexus = ivl_switch_a(sw);
                  part = ivl_switch_part(sw);
                  base = ivl_switch_offset(sw);
            } else if (!lpm) continue;
            else if (ivl_lpm_type(lpm) == IVL_LPM_PART_VP) {
                  full_nexus = ivl_lpm_data(lpm, 0);
                  part = ivl_lpm_width(lpm);
                  base = ivl_lpm_base(lpm);
            } else if (ivl_lpm_type(lpm) == IVL_LPM_PART_PV) {
                  full_nexus = ivl_lpm_q(lpm);
                  part = ivl_lpm_width(lpm);
                  base = ivl_lpm_base(lpm);
            } else if (ivl_lpm_type(lpm) == IVL_LPM_CONCAT ||
                     ivl_lpm_type(lpm) == IVL_LPM_CONCATZ) {
                  unsigned data, count = ivl_lpm_size(lpm);
                  base = 0;
                  for (data = 0; data < count; data += 1) {
                        ivl_nexus_t input = ivl_lpm_data(lpm, data);
                        if (input == value_nexus) break;
                        base += width_of_nexus(input);
                  }
                  if (data == count) continue;
                  full_nexus = ivl_lpm_q(lpm);
                  part = width_of_nexus(value_nexus);
            } else continue;
            sig = evcd_signal_on_nexus(scope, full_nexus, 0);
            if (!sig) continue;

            *component_width = part;
            signal_left = ivl_signal_packed_dimensions(sig)
                        ? ivl_signal_packed_msb(sig, 0) : 0;
            signal_right = ivl_signal_packed_dimensions(sig)
                         ? ivl_signal_packed_lsb(sig, 0) : 0;
            if (signal_left >= signal_right) {
                  *right = signal_right + (int)base;
                  *left = *right + (int)*component_width - 1;
            } else {
                  *right = signal_right - (int)base;
                  *left = *right - (int)*component_width + 1;
            }
            return sig;
      }

      sig = port_sig;
      if (sig) {
            *component_width = ivl_signal_width(sig);
            *left = ivl_signal_packed_dimensions(sig)
                  ? ivl_signal_packed_msb(sig, 0) : 0;
            *right = ivl_signal_packed_dimensions(sig)
                   ? ivl_signal_packed_lsb(sig, 0) : 0;
      }
      return sig;
}

static ivl_switch_t evcd_port_component_switch(ivl_scope_t scope,
                                                unsigned port_index,
                                                unsigned component_index)
{
      unsigned idx;
      for (idx = 0; idx < ivl_scope_switches(scope); idx += 1) {
            ivl_switch_t sw = ivl_scope_switch(scope, idx);
            if (ivl_switch_port_index(sw) == (int)port_index &&
                ivl_switch_port_component(sw) == (int)component_index)
                  return sw;
      }
      return 0;
}

static int evcd_port_has_island_sources(ivl_signal_t sig)
{
      ivl_nexus_t nexus = ivl_signal_nex(sig, 0);
      for (unsigned idx = 0; idx < ivl_nexus_ptrs(nexus); idx += 1) {
	    ivl_switch_t sw = ivl_nexus_ptr_switch(ivl_nexus_ptr(nexus, idx));
	    if (sw && (ivl_switch_a(sw) == nexus || ivl_switch_b(sw) == nexus))
		  return evcd_island_sources(ivl_switch_island(sw));
      }
      return 0;
}

/* An inout port isolated for SDF INTERCONNECT (IEEE 1800 32.4.4) is one
   whole-width tran: name its inner island port so VPI can find the
   boundary. A concatenated or part-select port has no single boundary. */
static ivl_switch_t sdf_inout_port_switch(ivl_scope_t scope, unsigned port_index,
                                          unsigned width)
{
      ivl_switch_t sw = evcd_port_component_switch(scope, port_index, 0);
      if (!sw || ivl_switch_type(sw) != IVL_SW_TRAN
          || evcd_port_component_switch(scope, port_index, 1))
            return 0;
      if (ivl_switch_width(sw) != 0 && ivl_switch_width(sw) != width)
            return 0;
      return sw;
}

#define EVCD_METADATA_MAX_RECORDS 4096U
#define EVCD_METADATA_MAX_BITS (4ULL * 1024ULL * 1024ULL)
static unsigned evcd_metadata_records;
static unsigned long long evcd_metadata_bits;
static unsigned long long evcd_proxy_bits;
static int evcd_metadata_budget_failed;

void reset_evcd_metadata_budget(void)
{
      evcd_metadata_records = 0;
      evcd_metadata_bits = 0;
      evcd_proxy_bits = 0;
      evcd_metadata_budget_failed = 0;
      if (evcd_island_sources(0)) {
	    ivl_scope_t*roots;
	    unsigned count;
	    ivl_design_roots(vvp_get_saved_design(), &roots, &count);
	    for (unsigned idx = 0; idx < count; idx += 1)
		  classify_evcd_islands(roots[idx]);
      }
}

int scope_needs_call_frame(ivl_scope_t net)
{
      unsigned idx;
      ivl_scope_type_t type = ivl_scope_type(net);

      if (ivl_scope_is_auto(net))
	    return 1;
      if (type != IVL_SCT_TASK && type != IVL_SCT_FUNCTION
	  && type != IVL_SCT_BEGIN && type != IVL_SCT_FORK)
	    return 0;

      for (idx = 0 ; idx < ivl_scope_sigs(net) ; idx += 1)
	    if (ivl_signal_lifetime(ivl_scope_sig(net, idx))
		== IVL_VLT_AUTOMATIC)
		  return 1;
      return 0;
}

static int vpi_primitive_type(ivl_logic_t type)
{
      switch (type) {
	  case IVL_LO_AND: return vpiAndPrim;
	  case IVL_LO_NAND: return vpiNandPrim;
	  case IVL_LO_NOR: return vpiNorPrim;
	  case IVL_LO_OR: return vpiOrPrim;
	  case IVL_LO_XOR: return vpiXorPrim;
	  case IVL_LO_XNOR: return vpiXnorPrim;
	  case IVL_LO_BUF: return vpiBufPrim;
	  case IVL_LO_NOT: return vpiNotPrim;
	  case IVL_LO_BUFIF0: return vpiBufif0Prim;
	  case IVL_LO_BUFIF1: return vpiBufif1Prim;
	  case IVL_LO_NOTIF0: return vpiNotif0Prim;
	  case IVL_LO_NOTIF1: return vpiNotif1Prim;
	  case IVL_LO_NMOS: return vpiNmosPrim;
	  case IVL_LO_PMOS: return vpiPmosPrim;
	  case IVL_LO_CMOS: return vpiCmosPrim;
	  case IVL_LO_RNMOS: return vpiRnmosPrim;
	  case IVL_LO_RPMOS: return vpiRpmosPrim;
	  case IVL_LO_RCMOS: return vpiRcmosPrim;
	  case IVL_LO_PULLUP: return vpiPullupPrim;
	  case IVL_LO_PULLDOWN: return vpiPulldownPrim;
	  case IVL_LO_UDP: return vpiCombPrim;
	  default: return 0;
      }
}

static int vpi_switch_primitive_type(ivl_switch_type_t type)
{
      switch (type) {
	  case IVL_SW_TRAN: return vpiTranPrim;
	  case IVL_SW_TRANIF0: return vpiTranif0Prim;
	  case IVL_SW_TRANIF1: return vpiTranif1Prim;
	  case IVL_SW_RTRAN: return vpiRtranPrim;
	  case IVL_SW_RTRANIF0: return vpiRtranif0Prim;
	  case IVL_SW_RTRANIF1: return vpiRtranif1Prim;
	  case IVL_SW_TRAN_VP: return 0;
	  default: return 0;
      }
}

static int vpi_primitive_strength(ivl_drive_t strength)
{
      switch (strength) {
	  case IVL_DR_HiZ: return vpiHiZ;
	  case IVL_DR_SMALL: return vpiSmallCharge;
	  case IVL_DR_MEDIUM: return vpiMediumCharge;
	  case IVL_DR_WEAK: return vpiWeakDrive;
	  case IVL_DR_LARGE: return vpiLargeCharge;
	  case IVL_DR_PULL: return vpiPullDrive;
	  case IVL_DR_STRONG: return vpiStrongDrive;
	  case IVL_DR_SUPPLY: return vpiSupplyDrive;
	  default: return 0;
      }
}

/* Built-in primitive nodes are named "instance<array-index.gate-index>"
 * internally, even for the common non-array, single-gate case.  The suffix
 * is an elaboration detail and is not part of the source-level VPI name. */
static const char *vpi_primitive_name(const char *name)
{
      static char *source_name;
      static size_t source_name_size;
      const char *suffix = strrchr(name, '<');
      size_t len = strlen(name);
      if (suffix && !strcmp(suffix, "<0.0>")) {
	    size_t source_len = len - strlen(suffix);
	    if (source_name_size < source_len + 1) {
		  char *next = realloc(source_name, source_len + 1);
		  if (!next) return vvp_mangle_name(name);
		  source_name = next;
		  source_name_size = source_len + 1;
	    }
	    memcpy(source_name, name, source_len);
	    source_name[source_len] = 0;
	    return vvp_mangle_name(source_name);
      }
      return vvp_mangle_name(name);
}

static void emit_vpi_primitive_term_ref(const char *primitive_label,
					int direction, unsigned index,
					unsigned width,
					const char *expression, ivl_nexus_t nexus)
{
      if (!expression) expression = "";
      fprintf(vvp_out, "%s .vpi_primterm %d, %u, %u, \"%s\"",
	      primitive_label, direction, index, width, expression);

	/* The value functor can be an anonymous slice. Keep the named
	   net and its canonical pin range for the connectivity index. */
      unsigned base = 0;
      while (nexus && width) {
	    unsigned word;
	    ivl_signal_t sig = signal_of_nexus(nexus, &word);
	    if (sig && ivl_signal_type(sig) != IVL_SIT_REG
		&& ivl_signal_data_type(sig) != IVL_VT_REAL) {
		  if (base >= ivl_signal_width(sig) || width > ivl_signal_width(sig) - base)
			break;
		  char symbol[64];
		  snprintf(symbol, sizeof symbol, "v%p_%u", sig, word);
		  if (base || strcmp(symbol, expression))
			fprintf(vvp_out, ", %s, %u", symbol, base);
		  break;
	    }
	    ivl_nexus_t next = 0;
	    for (unsigned idx = 0; idx < ivl_nexus_ptrs(nexus); ++idx) {
		  ivl_lpm_t lpm = ivl_nexus_ptr_lpm(ivl_nexus_ptr(nexus, idx));
		  if (!lpm) continue;
		  if (direction == vpiInput && ivl_lpm_type(lpm) == IVL_LPM_PART_VP
		      && ivl_lpm_q(lpm) == nexus && !ivl_lpm_data(lpm, 1))
			next = ivl_lpm_data(lpm, 0);
		  if (direction == vpiOutput && ivl_lpm_type(lpm) == IVL_LPM_PART_PV
		      && ivl_lpm_data(lpm, 0) == nexus)
			next = ivl_lpm_q(lpm);
		  if (next && width_of_nexus(next) > width_of_nexus(nexus)) {
			base += ivl_lpm_base(lpm);
			break;
		  }
		  next = 0;
	    }
	    nexus = next;
      }
      fputs(";\n", vvp_out);
}

static const char *draw_vpi_primitive_terminal(ivl_nexus_t nexus,
					       ivl_scope_t scope)
{
	      const char *expression = draw_input_from_net(nexus, scope);
	      struct vvp_nexus_data *data =
		    (struct vvp_nexus_data*)ivl_nexus_get_private(nexus);
	      if (!data || data->drivers_count != 0)
		    return expression;

	      /* draw_net_in_scope elides an undriven local net, so it has no
	       * v<signal>_<word> functor for a VPI terminal to reference. Use the
	       * island/nexus node in that case, just as draw_input_from_net does
	       * for local automatic nets. */
	      for (unsigned idx = 0; idx < ivl_nexus_ptrs(nexus); idx += 1) {
		    ivl_nexus_ptr_t ptr = ivl_nexus_ptr(nexus, idx);
		    ivl_signal_t sig = ivl_nexus_ptr_sig(ptr);
		    char signal_label[80];
		    if (!sig || !ivl_signal_local(sig)
			|| ivl_signal_dimensions(sig) != 0
			|| ivl_signal_data_type(sig) == IVL_VT_CLASS)
			  continue;
		    snprintf(signal_label, sizeof signal_label, "v%p_%u",
			     sig, ivl_nexus_ptr_pin(ptr));
		    if (strcmp(expression, signal_label) == 0)
			  return draw_net_input(nexus);
	      }
	      return expression;
}

static void emit_vpi_primitive_term(const char *primitive_label, int direction,
				   unsigned index, ivl_nexus_t nexus,
				   unsigned open_width, ivl_scope_t scope)
{
	  unsigned width = nexus ? width_of_nexus(nexus) : open_width;
	  const char *expression = nexus
		? draw_vpi_primitive_terminal(nexus, scope) : "";
	  if (!nexus && direction == vpiInput) expression = "C4<z>";
	  emit_vpi_primitive_term_ref(primitive_label, direction, index, width,
				      expression, nexus);
}

int vpi_logic_has_primitive(ivl_net_logic_t logic)
{
      return vpi_primitive_type(ivl_logic_type(logic))
	    && !ivl_logic_is_cassign(logic) && !ivl_logic_port_buffer(logic)
	    && ivl_logic_pins(logic) != 0
	    && (ivl_logic_type(logic) != IVL_LO_UDP || ivl_logic_udp(logic));
}

static void emit_vpi_primitive_metadata(ivl_scope_t scope)
{
      ivl_scope_t emitted_scope = 0;
      unsigned idx;
      for (idx = 0; idx < ivl_scope_logs(scope); idx += 1) {
	    ivl_net_logic_t logic = ivl_scope_log(scope, idx);
	    if (!vpi_logic_has_primitive(logic)) continue;
	    ivl_scope_t owner = ivl_logic_scope(logic);
	    if (!owner) owner = scope;
	    if (emitted_scope != owner) {
		  fprintf(vvp_out, "  .scope S_%p;\n", owner);
		  emitted_scope = owner;
	    }
	    int prim_type = vpi_primitive_type(ivl_logic_type(logic));
	    unsigned pins = ivl_logic_pins(logic);
	    unsigned input_count = pins - 1;
	    const char *udp_name = "";
	    if (ivl_logic_type(logic) == IVL_LO_UDP) {
		  ivl_udp_t udp = ivl_logic_udp(logic);
		  prim_type = ivl_udp_sequ(udp) ? vpiSeqPrim : vpiCombPrim;
		  udp_name = vvp_mangle_name(ivl_udp_name(udp));
	    }

	    char primitive_label[80];
	    snprintf(primitive_label, sizeof primitive_label, "VPI_PRIM_%p",
		     logic);
	    fprintf(vvp_out,
		    "%s .vpi_primitive \"%s\", %d, %u, %d, %d, \"%s\";\n",
		    primitive_label,
		    vpi_primitive_name(ivl_logic_basename(logic)), prim_type,
		    input_count,
		    vpi_primitive_strength(ivl_logic_drive0(logic)),
		    vpi_primitive_strength(ivl_logic_drive1(logic)), udp_name);

	    for (unsigned pin = 0; pin < pins; pin += 1) {
		  int direction = pin == 0 ? vpiOutput : vpiInput;
		  emit_vpi_primitive_term(primitive_label, direction, pin,
					  ivl_logic_pin(logic, pin),
					  ivl_logic_width(logic),
					  owner);
	    }
      }

      for (idx = 0; idx < ivl_scope_switches(scope); idx += 1) {
	    ivl_switch_t sw = ivl_scope_switch(scope, idx);
	    if (!ivl_switch_is_primitive(sw)) continue;
	    int prim_type = vpi_switch_primitive_type(ivl_switch_type(sw));
	    if (!prim_type) continue;

	    ivl_nexus_t a = ivl_switch_a(sw);
	    ivl_nexus_t b = ivl_switch_b(sw);
	    ivl_nexus_t enable = ivl_switch_enable(sw);
	    if (!a || !b) continue;
	    ivl_scope_t owner = ivl_switch_scope(sw);
	    if (!owner) owner = scope;
	    if (emitted_scope != owner) {
		  fprintf(vvp_out, "  .scope S_%p;\n", owner);
		  emitted_scope = owner;
	    }
	    unsigned input_count = enable ? 1 : 0;
	    char primitive_label[80];
	    snprintf(primitive_label, sizeof primitive_label, "VPI_PRIM_%p", sw);
	    fprintf(vvp_out,
		    "%s .vpi_primitive \"%s\", %d, %u, 0, 0, \"\";\n",
		    primitive_label, vpi_primitive_name(ivl_switch_basename(sw)),
		    prim_type, input_count);
	    emit_vpi_primitive_term(primitive_label, vpiInout, 0, a,
				    width_of_nexus(a), owner);
	    emit_vpi_primitive_term(primitive_label, vpiInout, 1, b,
				    width_of_nexus(b), owner);
	    if (enable)
		  emit_vpi_primitive_term(primitive_label, vpiInput, 2, enable,
					  width_of_nexus(enable), owner);
      }
}

int emit_vpi_primitive_metadata_scope(ivl_scope_t scope, void *unused)
{
      (void)unused;
      emit_vpi_primitive_metadata(scope);
      return ivl_scope_children(scope, emit_vpi_primitive_metadata_scope, 0);
}

static int scope_statement_coverage_enabled_(ivl_scope_t scope)
{
      ivl_scope_t owner = scope;
      while (owner && ivl_scope_type(owner) != IVL_SCT_MODULE)
	    owner = ivl_scope_parent(owner);
      return owner && ivl_scope_stmt_coverage(owner)
	    && strcmp(ivl_design_flag(vvp_get_saved_design(),
				      "statement_coverage"), "1") == 0;
}

int draw_scope(ivl_scope_t net, ivl_scope_t parent)
{
      unsigned idx;
      int child_scopes_drawn = 0;
      const char *dumpports_flag =
            ivl_design_flag(vvp_get_saved_design(), "DUMPPORTS");
      int emit_evcd_metadata = dumpports_flag && *dumpports_flag;
      const char *type;

      const char*prefix = ivl_scope_is_auto(net) ? "auto" : "";
      char suffix[32];
      char access_suffix[8] = "";

      suffix[0] = 0;

        /* A static subroutine or named block can own a call frame solely for
	   declarations that carry an explicit automatic lifetime. Keep the
	   scope static for VPI and inherited declarations, but tell vvp that
	   its ^-marked items have a context to register in. */
      int mixed_lifetime_scope = !ivl_scope_is_auto(net)
	    && scope_needs_call_frame(net);

      switch (ivl_scope_type(net)) {
      case IVL_SCT_MODULE:
	    /* Program blocks elaborate as module scopes with the
	       program flag; the runtime schedules their processes in
	       the Reactive region set (IEEE 1800-2017 4.4.2.5, 24.3).
	       M12: interface instances get their own scope type so
	       VPI reports vpiInterface. */
	    type = ivl_scope_program(net) ? "program"
		 : ivl_scope_is_interface(net) ? "interface"
		 : "module";
	    break;
      case IVL_SCT_FUNCTION:
	    type = mixed_lifetime_scope ? "function.ctx" : "function";
	    break;
      case IVL_SCT_TASK:
	    type = mixed_lifetime_scope ? "task.ctx" : "task";
	    break;
	/* An automatic begin/fork scope that is collapsed into the
	   enclosing activation frame is marked ".shared": the runtime
	   places its automatic locals in the frame-owning ancestor
	   scope and expects no %alloc/%free for it. */
      case IVL_SCT_BEGIN:
	    type = mixed_lifetime_scope ? "begin.ctx" : "begin";
	    for (idx = 0; idx < ivl_scope_attr_cnt(net); idx += 1) {
		  ivl_attribute_t attr = ivl_scope_attr_val(net, idx);
		  if (attr->type != IVL_ATT_NUM || attr->val.num != 1)
			continue;
		  if (strcmp(attr->key, "_ivl_vpi_for_scope") == 0)
			type = mixed_lifetime_scope ? "for.ctx" : "for";
		  else if (strcmp(attr->key, "_ivl_vpi_foreach_scope") == 0)
			type = mixed_lifetime_scope ? "foreach.ctx" : "foreach";
	    }
	    if (ivl_scope_is_auto(net) && !ivl_scope_auto_frame(net))
		  snprintf(suffix, sizeof suffix, ".shared");
	    break;
      case IVL_SCT_FORK:
	    type = mixed_lifetime_scope ? "fork.ctx" : "fork";
	    for (idx = 0; idx < ivl_scope_attr_cnt(net); idx += 1) {
	          ivl_attribute_t attr = ivl_scope_attr_val(net, idx);
	          if (strcmp(attr->key, "_ivl_vpi_join_type") == 0
	              && attr->type == IVL_ATT_NUM) {
	                if (attr->val.num >= 1 && attr->val.num <= 3) {
	                      static char fork_type[32];
	                      snprintf(fork_type, sizeof fork_type, "fork%s.join%ld",
	                               mixed_lifetime_scope ? ".ctx" : "",
	                               attr->val.num - 1);
	                      type = fork_type;
	                }
	          }
	    }
	    if (ivl_scope_is_auto(net) && !ivl_scope_auto_frame(net))
		  snprintf(suffix, sizeof suffix, ".shared");
	    break;
      case IVL_SCT_GENERATE:
        type = ivl_scope_generate_array_member(net) ? "generate.array" : "generate";
        break;
      case IVL_SCT_PACKAGE:  type = "package";  break;
      case IVL_SCT_CLASS:    type = "class.linked"; break;
      default:               type = "?";        assert(0);
      }

      if (ivl_scope_type(net)==IVL_SCT_FUNCTION) {
	    switch (ivl_scope_func_type(net)) {
		case IVL_VT_LOGIC:
		  snprintf(suffix, sizeof suffix, ".vec4.%c%u",
			   ivl_scope_func_signed(net)? 's' : 'u',
			   ivl_scope_func_width(net));
		  break;
		case IVL_VT_BOOL:
		  snprintf(suffix, sizeof suffix, ".vec2.%c%u",
			   ivl_scope_func_signed(net)? 's' : 'u',
			   ivl_scope_func_width(net));
		  break;
		case IVL_VT_REAL:
		  snprintf(suffix, sizeof suffix, ".real");
		  break;
		case IVL_VT_STRING:
		  snprintf(suffix, sizeof suffix, ".str");
		  break;
		case IVL_VT_CLASS:
		case IVL_VT_DARRAY:
		case IVL_VT_QUEUE:
		case IVL_VT_NO_TYPE:
		  snprintf(suffix, sizeof suffix, ".obj");
		  break;
		case IVL_VT_VOID:
		  snprintf(suffix, sizeof suffix, ".void");
		  break;
		default:
		  fprintf(stderr, "draw_scope: unexpected function type %d for %s.%s\n",
			  (int)ivl_scope_func_type(net),
			  ivl_scope_tname(net), ivl_scope_basename(net));
		  assert(0);
		  break;
	    }
      }

	/* IEEE 1800-2017/2023 37.8 and 37.41 detail 6 expose the access
	   kind on interface subroutine declarations and DPI declarations. */
      if (ivl_scope_is_dpi_import(net))
	    strcpy(access_suffix, ".acc4");
      else if (ivl_scope_is_dpi_export(net))
	    strcpy(access_suffix, ".acc3");
      else if ((ivl_scope_type(net) == IVL_SCT_TASK
		|| ivl_scope_type(net) == IVL_SCT_FUNCTION)
	       && ivl_scope_parent(net)
	       && ivl_scope_is_interface(ivl_scope_parent(net)))
	    strcpy(access_suffix, ".acc2");

      const char*randsequence_suffix = "";
      if (ivl_scope_is_auto(net)
	  && (ivl_scope_type(net) == IVL_SCT_TASK
	      || ivl_scope_type(net) == IVL_SCT_FUNCTION)) {
	    for (idx = 0; idx < ivl_scope_attr_cnt(net); idx += 1) {
		  ivl_attribute_t attr = ivl_scope_attr_val(net, idx);
		  if (strcmp(attr->key, "_ivl_randsequence_production") == 0) {
			randsequence_suffix = ".randseq";
			break;
		  }
	    }
      }
      fprintf(vvp_out, "S_%p .scope %s%s%s%s%s",
	      net, prefix, type, suffix, access_suffix, randsequence_suffix);

	/* Keep the DPI VPI declaration properties with the runtime scope. The
	   identifier is hex-encoded so it cannot collide with scope type syntax. */
	  int dpi_cstr = ivl_scope_dpi_cstr(net);
	  if (dpi_cstr) {
	        const char*c_name = ivl_scope_is_dpi_import(net)
	              ? ivl_scope_dpi_c_name(net)
	              : ivl_scope_dpi_export_c_name(net);
	        fprintf(vvp_out, ".dpi%d%d%d_",
	                ivl_scope_dpi_pure(net), ivl_scope_dpi_context(net),
	                dpi_cstr);
	        if (c_name) {
	              const unsigned char*cur = (const unsigned char*)c_name;
	              while (*cur) {
	                    fprintf(vvp_out, "%02x", (unsigned)*cur);
	                    cur += 1;
	              }
	        }
	  }

	  fprintf(vvp_out, ", \"%s\" \"%s\" %u %u",
	      vvp_mangle_name(ivl_scope_basename(net)),
              vvp_mangle_name(ivl_scope_tname(net)),
	      ivl_file_table_index(ivl_scope_file(net)),
              ivl_scope_lineno(net));

      if (parent) {
	    fprintf(vvp_out, ", %u %u %u, S_%p;\n",
	            ivl_file_table_index(ivl_scope_def_file(net)),
	            ivl_scope_def_lineno(net), ivl_scope_is_cell(net), parent);
      } else {

	    fprintf(vvp_out, ";\n");
      }

      if (ivl_scope_type(net) == IVL_SCT_MODULE &&
	  !ivl_scope_program(net) && !ivl_scope_is_interface(net)) {
	    const char*key = ivl_scope_module_definition_key(net);
	    if (key)
		  fprintf(vvp_out, " .scope/defkey \"%s\";\n", vvp_mangle_name(key));
	    const char*library = ivl_scope_library(net);
	    const char*config = ivl_scope_config(net);
	    if (config || (library && strcmp(library, "work") != 0)) {
		  fprintf(vvp_out, " .scope/binding \"%s\" ",
			  vvp_mangle_name(library ? library : "work"));
		  fprintf(vvp_out, "\"%s\";\n", vvp_mangle_name(config ? config : ""));
	    }
      }

      fprintf(vvp_out, " .timescale %d %d;\n", ivl_scope_time_units(net),
                                               ivl_scope_time_precision(net));

      if (ivl_scope_type(net) == IVL_SCT_MODULE
	  && !ivl_scope_program(net) && !ivl_scope_is_interface(net)
	  && strcmp(ivl_design_flag(vvp_get_saved_design(),
				   "statement_coverage"), "1") == 0)
	    fprintf(vvp_out, " .stmt_cov_owner %d;\n", ivl_scope_stmt_coverage(net));

      int class_definition = 0;
      if (ivl_scope_type(net) == IVL_SCT_CLASS) {
	    int concrete;
	    ivl_scope_t decl = ivl_scope_class_declaration(net, &concrete);
	    if (decl == net) {
		  class_definition = 1;
		  fprintf(vvp_out, "D_%p .class/defn %d;\n", decl,
			  ivl_scope_class_virtual(net));
		  unsigned constraints = ivl_scope_class_constraints(net);
		  for (unsigned i = 0; i < constraints; i += 1) {
			int is_static, is_pure, is_external;
			const char*name = ivl_scope_class_constraint(
			      net, i, &is_static, &is_pure, &is_external);
			fprintf(vvp_out, " .class/constraint \"%s\" %d %d %d;\n",
				vvp_mangle_name(name), is_static, is_pure, is_external);
		  }
		  for (unsigned i = 0; i < ivl_scope_class_methods(net); i += 1) {
			fprintf(vvp_out, " .class/method \"%s\" %d %d;\n",
				vvp_mangle_name(
				      ivl_scope_class_method_name(net, i)),
				ivl_scope_class_method_is_task(net, i),
				ivl_scope_class_method_is_static(net, i));
		  }
		  const char*name = ivl_scope_class_base_name(net);
		  if (name) {
			ivl_scope_t base = ivl_scope_class_base_declaration(net);
			if (base)
			      fprintf(vvp_out, " .class/extends D_%p ", base);
			else
			      fprintf(vvp_out, " .class/extends - ");
			fprintf(vvp_out, "\"%s\";\n", vvp_mangle_name(name));
		  }
		  draw_class_properties(net);
	    }
	    if (decl) {
		  fprintf(vvp_out, " .class/typespec D_%p %d;\n", decl, concrete);
		  if (concrete) {
			ivl_type_t base = ivl_scope_class_base(net);
			ivl_scope_t base_scope = ivl_type_class_typespec_scope(base);
			if (base_scope)
			      fprintf(vvp_out, " .class/base S_%p;\n", base_scope);
			else if (ivl_type_class_builtin(base))
			      fprintf(vvp_out, " .class/base B_%p \"%s\";\n",
				      base, vvp_mangle_name(ivl_type_name(base)));
		  }
	    }
      }

	/* Concurrent property declarations are scope-owned VPI objects
	   (IEEE 1800-2017 37.49, 1800-2023 37.51). */
      { struct vartype_buf_s prop_type_buf = { 0, 0, 0 };
      for (idx = 0; idx < ivl_scope_property_decl_count(net); idx += 1) {
	    const char*pname = ivl_scope_property_decl_name(net, idx);
	    if (pname && *pname) {
		  fprintf(vvp_out, "QP_%p_%u .vpi_property_decl \"%s\";\n",
			  net, idx, vvp_mangle_name(pname));
		  for (unsigned formal = 0
				; formal < ivl_scope_property_decl_formal_count(net, idx)
				; formal += 1) {
			const char*fname = ivl_scope_property_decl_formal_name(
			      net, idx, formal);
			int direction = ivl_scope_property_decl_formal_direction(
			      net, idx, formal);
			int kind = ivl_scope_property_decl_formal_kind(
			      net, idx, formal);
			ivl_type_t ftype = ivl_scope_property_decl_formal_type(
			      net, idx, formal);
			if (!fname) continue;
			fprintf(vvp_out,
				  " .vpi_property_formal_decl \"%s\" %d;\n",
				  vvp_mangle_name(fname), direction);
			if (kind == 1 && ftype) {
			      prop_type_buf.len = 0;
			      vartype_put_(&prop_type_buf, "");
			      if (param_packed_spec_(&prop_type_buf, ftype))
				    fprintf(vvp_out,
					      " .vpi_property_formal_type 1 \"%s\";\n",
					      prop_type_buf.text);
			} else if (kind >= 2 && kind <= 4) {
			      fprintf(vvp_out,
				    " .vpi_property_formal_type %d \"\";\n",
				    kind);
			}
		  }
	    }
      }
      free(prop_type_buf.text); }

	/* Clocking block declarations are scope-owned VPI objects
	   (IEEE 1800-2017 14.3/37.46, 1800-2023 37.48). An unnamed block is
	   published as an empty-named, iterable object; its internal
	   storage key is never exposed. */
      for (idx = 0; idx < ivl_scope_clocking_decl_count(net); idx += 1) {
	    struct vartype_buf_s prop_type_buf = { 0, 0, 0 };
	    const char*cbname = ivl_scope_clocking_decl_name(net, idx);
	    fprintf(vvp_out, "C_%p_%u .vpi_clocking_decl %d \"%s\";\n",
		    net, idx, ivl_scope_clocking_decl_named(net, idx),
		    cbname ? vvp_mangle_name(cbname) : "");
	    fprintf(vvp_out, " .vpi_clocking_props %d %d;\n",
		    ivl_scope_clocking_decl_input_edge(net, idx),
		    ivl_scope_clocking_decl_output_edge(net, idx));
	    for (unsigned prop = 0
			 ; prop < ivl_scope_clocking_decl_property_count(net, idx)
			 ; prop += 1) {
		  unsigned decl_idx =
			ivl_scope_clocking_property_decl_index(net, idx, prop);
		  const char*pname =
			ivl_scope_clocking_decl_property_name(net, idx, prop);
		  if (!pname) continue;
		  fprintf(vvp_out,
			  "QP_%p_%u .vpi_clocking_property_decl \"%s\";\n",
			  net, decl_idx, vvp_mangle_name(pname));
		  for (unsigned formal = 0
				; formal < ivl_scope_property_decl_formal_count(
					  net, decl_idx)
				; formal += 1) {
			const char*fname = ivl_scope_property_decl_formal_name(
			      net, decl_idx, formal);
			int direction = ivl_scope_property_decl_formal_direction(
			      net, decl_idx, formal);
			int kind = ivl_scope_property_decl_formal_kind(
			      net, decl_idx, formal);
			ivl_type_t ftype = ivl_scope_property_decl_formal_type(
			      net, decl_idx, formal);
			if (!fname) continue;
			fprintf(vvp_out,
				  " .vpi_property_formal_decl \"%s\" %d;\n",
				  vvp_mangle_name(fname), direction);
			if (kind == 1 && ftype) {
			      prop_type_buf.len = 0;
			      vartype_put_(&prop_type_buf, "");
			      if (param_packed_spec_(&prop_type_buf, ftype))
				    fprintf(vvp_out,
					      " .vpi_property_formal_type 1 \"%s\";\n",
					      prop_type_buf.text);
			} else if (kind >= 2 && kind <= 4) {
			      fprintf(vvp_out,
				    " .vpi_property_formal_type %d \"\";\n",
				    kind);
			}
		  }
	    }
	    free(prop_type_buf.text);
	    for (unsigned seq = 0
			 ; seq < ivl_scope_clocking_decl_sequence_count(net, idx)
			 ; seq += 1) {
		  const char*sname =
			ivl_scope_clocking_decl_sequence_name(net, idx, seq);
		  if (sname && *sname)
			fprintf(vvp_out, " .vpi_seq_decl \"%s\" C_%p_%u;\n",
				vvp_mangle_name(sname), net, idx);
	    }
      }

	/* Nettype declarations are scope-owned VPI objects (IEEE 1800-2023
	   37.23). Keep aliases and resolution-function names for runtime queries. */
      for (idx = 0; idx < ivl_scope_nettypes(net); idx += 1) {
	    ivl_nettype_t nettype = ivl_scope_nettype(net, idx);
	    const char*alias = ivl_nettype_alias(nettype);
	    const char*with = ivl_nettype_with(nettype);
	    fprintf(vvp_out, " .nettype_decl \"%s\" \"%s\" \"%s\";\n",
		    vvp_mangle_name(ivl_nettype_name(nettype)),
		    alias ? vvp_mangle_name(alias) : "",
		    with ? vvp_mangle_name(with) : "");
      }

	/* Emit lexical typedef names and the type descriptor that VPI returns
	   from vpiTypedef iteration. */
      for (idx = 0; idx < ivl_scope_typedefs(net); idx += 1) {
	    ivl_type_t typedef_type = ivl_scope_typedef_type(net, idx);
	    int vpi_type = ivl_type_typedef_vpi_type(typedef_type);
	    const char*defname = "";
	    const char*modport = "";
	    char class_label[64];
	    if (ivl_type_is_interface(typedef_type)) {
		  defname = ivl_type_interface_defname(typedef_type);
		  if (!defname) defname = ivl_type_name(typedef_type);
		  modport = ivl_type_interface_modport(typedef_type);
	    } else if (vpi_type == vpiClassTypespec) {
		  ivl_scope_t cscope = ivl_type_class_decl_scope(typedef_type);
		  if (cscope) {
			snprintf(class_label, sizeof class_label, "S_%p", cscope);
			if (strchr(class_label, '%') == 0)
			      defname = class_label;
		  }
	    }
	    fprintf(vvp_out, " .typedef \"%s\" %d \"%s\" \"%s\";\n",
		    vvp_mangle_name(ivl_scope_typedef_name(net, idx)), vpi_type,
		    defname ? vvp_mangle_name(defname) : "",
		    modport ? vvp_mangle_name(modport) : "");
      }

	/* Keep only package names that elaboration resolved through an import. */
      for (idx = 0; idx < ivl_scope_imports(net); idx += 1) {
	    fprintf(vvp_out, " .vpi_import \"%s\" \"%s\";\n",
		    vvp_mangle_name(ivl_scope_import_package(net, idx)),
		    vvp_mangle_name(ivl_scope_import_name(net, idx)));
      }

	/* Sequence declarations owned by this scope, for VPI. */
      { struct vartype_buf_s seq_type_buf = { 0, 0, 0 };
      for (idx = 0; idx < ivl_scope_sequence_decls(net); idx += 1) {
	    const char*name = ivl_scope_sequence_decl_name(net, idx);
	    if (name && *name) {
		  fprintf(vvp_out, "Q_%p_%u .vpi_seq_decl \"%s\";\n",
			  net, idx, vvp_mangle_name(name));
		  for (unsigned formal = 0
				; formal < ivl_scope_sequence_decl_formal_count(net, idx)
				; formal += 1) {
			const char*fname =
			      ivl_scope_sequence_decl_formal_name(net, idx, formal);
			int kind = ivl_scope_sequence_decl_formal_kind(net, idx, formal);
			ivl_type_t ftype = ivl_scope_sequence_decl_formal_type(net, idx, formal);
			if (!fname || !*fname) continue;
			int fdir = ivl_scope_sequence_decl_formal_local_input(
			      net, idx, formal) ? vpiInput : vpiNoDirection;
			fprintf(vvp_out,
				  " .vpi_seq_formal_decl \"%s\" %d;\n",
				  vvp_mangle_name(fname), fdir);
			if (kind == 1 && ftype) {
			      seq_type_buf.len = 0;
			      vartype_put_(&seq_type_buf, "");
			      if (param_packed_spec_(&seq_type_buf, ftype))
				    fprintf(vvp_out,
					      " .vpi_seq_formal_type 1 \"%s\";\n",
					      seq_type_buf.text);
			} else if (kind == 2 || kind == 3) {
			      fprintf(vvp_out,
				    " .vpi_seq_formal_type %d \"\";\n", kind);
			}
		  }
	    }
      }
      free(seq_type_buf.text); }

	/* M12: modport declarations of an interface, for VPI —
	   M12-6 appends each port as "name" direction pairs. */
      if (ivl_scope_is_interface(net)) {
	    for (idx = 0; idx < ivl_scope_modports(net); idx += 1) {
		  unsigned pidx;
		  fprintf(vvp_out, " .modport \"%s\"",
			  vvp_mangle_name(ivl_scope_modport_name(net, idx)));
		  for (pidx = 0; pidx < ivl_scope_modport_ports(net, idx); pidx += 1)
			fprintf(vvp_out, " \"%s\" %d",
				vvp_mangle_name(ivl_scope_modport_port_name(net, idx, pidx)),
				ivl_scope_modport_port_dir(net, idx, pidx));
		  fprintf(vvp_out, ";\n");
	    }
      }

      if( ivl_scope_type(net) == IVL_SCT_MODULE ) {
	    unsigned flat_port = 0;
	    const char*sdf_inout_flag =
		  ivl_design_flag(vvp_get_saved_design(), "SDF_INOUT");
	    int sdf_inout = sdf_inout_flag && *sdf_inout_flag;
	    ivl_switch_t inout_sw;

	      // Port data for VPI: needed for vpiPorts property of vpiModule
	    for( idx = 0; idx < ivl_scope_mod_module_ports(net); ++idx ) {
		  const char *name =  ivl_scope_mod_module_port_name(net,idx);
		  ivl_signal_port_t ptype = ivl_scope_mod_module_port_type(net,idx);
		  int vpi_type = ivl_scope_mod_module_port_vpi_type(net,idx);
		  unsigned width = ivl_scope_mod_module_port_width(net,idx);
		  ivl_net_logic_t buffer = ivl_scope_mod_module_port_buffer(net,idx);
		  if( name == 0 )
			name = "";
		  fprintf( vvp_out, "    .port_info %u %s %u %d \"%s\"",
		           idx, vvp_port_info_type_str(ptype), width, vpi_type,
		           vvp_mangle_name(name) );
		  if (buffer) fprintf( vvp_out, " L_%p;\n", buffer);
		  else if (sdf_inout && ptype == IVL_SIP_INOUT
			   && (inout_sw = sdf_inout_port_switch(net, idx, width)))
			fprintf( vvp_out, " p%p;\n", ivl_switch_b(inout_sw));
		  else fprintf( vvp_out, ";\n");

		  /* Preserve the flattened declaration components for EVCD.  A
		   * concatenated module port is one vpiPort signature but each
		   * named component is a separate $var port entry. */
		  if (emit_evcd_metadata && !evcd_metadata_budget_failed) {
			unsigned consumed = 0;
			unsigned component = 0;
			while (consumed < width && flat_port < ivl_scope_ports(net)) {
			      ivl_nexus_t nexus = ivl_scope_mod_port(net, flat_port++);
			      ivl_signal_t sig;
			      unsigned component_width;
			      int left, right;
			      const char *component_name;

			      sig = evcd_port_component_signal(net, nexus, name,
			                                       ptype, width,
			                                       &component_width,
			                                       &left, &right);

			      if (!sig) {
				    fprintf(stderr,
				      "vvp.tgt error: module port %u has no EVCD value signal.\n",
				      idx);
				    vvp_errors += 1;
				    break;
			      }
			      if (!component_width || component_width > width-consumed) {
				    fprintf(stderr,
				      "vvp.tgt error: module port %u has inconsistent EVCD component width.\n",
				      idx);
				    vvp_errors += 1;
				    break;
			      }
			      if (evcd_metadata_records >=
			                                      EVCD_METADATA_MAX_RECORDS ||
			          component_width > EVCD_METADATA_MAX_BITS-
			                            evcd_metadata_bits) {
				    fprintf(stderr,
				      "vvp.tgt error: EVCD metadata exceeds the safe aggregate record/width budget.\n");
				    vvp_errors += 1;
				    evcd_metadata_budget_failed = 1;
				    break;
			      }
			      evcd_metadata_records += 1;
			      evcd_metadata_bits += component_width;
			      component_name = ivl_signal_basename(sig);

			      if (ptype == IVL_SIP_INOUT &&
			          evcd_port_has_island_sources(sig)) {
				    fprintf(vvp_out,
				      "    .port_info/evcd %u %u %u \"%s\" \"%d\" \"%d\";\n",
				      idx, component, component_width,
				      vvp_mangle_name(component_name), left, right);
				    fprintf(vvp_out,
				      "    .evcd/port %u, %u, v%p_0;\n",
				      idx, component, sig);
			      } else if (ptype == IVL_SIP_INOUT) {
				    ivl_switch_t sw = evcd_port_component_switch(net,
				                                                   idx,
				                                                   component);
				    if (sw) {
					  ivl_nexus_t fixture_nexus = ivl_switch_a(sw);
					  ivl_nexus_t dut_nexus = ivl_switch_b(sw);
					  ivl_island_t island = ivl_switch_island(sw);
					  const char *fixture =
					        draw_island_local_input(island,
					                                fixture_nexus);
					  const char *dut =
					        draw_island_local_input(island, dut_nexus);
					  unsigned fixture_width =
					        ivl_switch_type(sw) == IVL_SW_TRAN_VP
					        ? ivl_switch_width(sw) : component_width;
					  unsigned fixture_base =
					        ivl_switch_type(sw) == IVL_SW_TRAN_VP
					        ? ivl_switch_offset(sw) : 0;
					  unsigned long long proxy_bits;
					  char fixture_probe[64];
					  char dut_probe[64];
					  if (!fixture_width ||
					      fixture_width > EVCD_METADATA_MAX_BITS ||
					      component_width > EVCD_METADATA_MAX_BITS-
					                        fixture_width) {
						fprintf(stderr,
						  "vvp.tgt error: EVCD proxy width exceeds the safe aggregate width budget.\n");
						vvp_errors += 1;
						evcd_metadata_budget_failed = 1;
						break;
					  }
					  proxy_bits = (unsigned long long)fixture_width +
					               component_width;
					  if (proxy_bits > EVCD_METADATA_MAX_BITS-
					                   evcd_proxy_bits) {
						fprintf(stderr,
						  "vvp.tgt error: EVCD proxies exceed the safe aggregate width budget.\n");
						vvp_errors += 1;
						evcd_metadata_budget_failed = 1;
						break;
					  }
					  evcd_proxy_bits += proxy_bits;
					  snprintf(fixture_probe, sizeof fixture_probe,
					           "EVF_%p", sw);
					  snprintf(dut_probe, sizeof dut_probe,
					           "EVD_%p", sw);
					  /* Put a private strength-aware filter on each local
					   * driver stream.  The filters make strength-only
					   * changes observable to VPI callbacks without
					   * exposing extra user-visible nets. */
					  fprintf(vvp_out,
					    "EVF_%p .net8 * \"$ivl_evcd_fixture\", %u 0, %s;\n",
					    sw, fixture_width-1, fixture);
					  fprintf(vvp_out,
					    "EVD_%p .net8 * \"$ivl_evcd_dut\", %u 0, %s;\n",
					    sw, component_width-1, dut);
					  fprintf(vvp_out,
					    "    .port_info/evcd %u %u %u \"%s\" \"%d\" \"%d\" %u %u %u %s %u %u %s;\n",
					    idx, component, component_width,
					    vvp_mangle_name(component_name), left, right,
					    fixture_width, fixture_base,
					    draw_island_local_drivers(island,
					                              fixture_nexus),
					    fixture_probe,
					    component_width,
					    draw_island_local_drivers(island,
					                              dut_nexus),
					    dut_probe);
				    } else {
					  fprintf(vvp_out,
					    "    .port_info/evcd %u %u %u \"%s\" \"%d\" \"%d\";\n",
					    idx, component, component_width,
					    vvp_mangle_name(component_name), left, right);
				    }
			      } else {
				    fprintf(vvp_out,
				      "    .port_info/evcd %u %u %u \"%s\" \"%d\" \"%d\";\n",
				      idx, component, component_width,
				      vvp_mangle_name(component_name), left, right);
			      }
			      consumed += component_width;
			      component += 1;
			}
		  }
	    }
      }

      struct vartype_buf_s param_type_buf = { 0, 0, 0 };
      for (idx = 0 ;  idx < ivl_scope_params(net) ;  idx += 1) {
	    ivl_parameter_t par = ivl_scope_param(net, idx);

	    if (ivl_parameter_is_type(par)) {
	      ivl_type_t type = ivl_parameter_type(par);
	      param_type_buf.len = 0;
	      vartype_put_(&param_type_buf, "");
	        // A class, string or unpacked type parameter has no packed
	        // vartype string; class types carry their typespec scope label.
	      bool emitted = type && vartype_spec_(&param_type_buf, type, false);
	      if (!emitted && type) {
		ivl_scope_t cscope = ivl_type_class_decl_scope(type);
		if (cscope) {
		      char label[64];
		      snprintf(label, sizeof label, "S_%p", cscope);
		      char text[128];
		      snprintf(text, sizeof text, "D%zu:%s", strlen(label), label);
		      param_type_buf.len = 0;
		      free(param_type_buf.text);
		      param_type_buf.text = strdup(text);
		      emitted = true;
		}
	      }
	      if (emitted)
		fprintf(vvp_out, "P_%p .param/type \"%s\" %d %u %u, \"%s\";\n",
			par, vvp_mangle_name(ivl_parameter_basename(par)),
			ivl_parameter_local(par),
			ivl_file_table_index(ivl_parameter_file(par)),
			ivl_parameter_lineno(par), param_type_buf.text);
	      continue;
	    }

	    ivl_expr_t pex = ivl_parameter_expr(par);
	    bool param_emitted = true;
	    switch (ivl_expr_type(pex)) {
		case IVL_EX_STRING:
		  fprintf(vvp_out, "P_%p .param/str \"%s\" %d %u %u, \"%s\";\n",
			  par, vvp_mangle_name(ivl_parameter_basename(par)),
			  ivl_parameter_local(par),
			  ivl_file_table_index(ivl_parameter_file(par)),
			  ivl_parameter_lineno(par),
			  ivl_expr_string(pex));
		  break;
		case IVL_EX_NUMBER:
		  fprintf(vvp_out, "P_%p .param/l \"%s\" %d %u %u, %sC4<",
			  par, vvp_mangle_name(ivl_parameter_basename(par)),
                          ivl_parameter_local(par),
			  ivl_file_table_index(ivl_parameter_file(par)),
			  ivl_parameter_lineno(par),
			  ivl_expr_signed(pex)? "+":"");
		  { const char*bits = ivl_expr_bits(pex);
		    unsigned nbits = ivl_expr_width(pex);
		    unsigned bb;
		    for (bb = 0 ;  bb < nbits;  bb += 1)
			  fprintf(vvp_out, "%c", bits[nbits-bb-1]);
		  }
		  fprintf(vvp_out, ">;\n");
		  break;
		case IVL_EX_REALNUM:
		  { char *res = draw_Cr_to_string(ivl_expr_dvalue(pex));
		    fprintf(vvp_out, "P_%p .param/real \"%s\" %d %u %u, %s; "
		            "value=%#g\n", par,
			    vvp_mangle_name(ivl_parameter_basename(par)),
	                    ivl_parameter_local(par),
			    ivl_file_table_index(ivl_parameter_file(par)),
			    ivl_parameter_lineno(par), res,
			    ivl_expr_dvalue(pex));
		    free(res);
		  }
		  break;
		default:
		  param_emitted = false;
		  fprintf(vvp_out, "; parameter type %d unsupported\n",
			  ivl_expr_type(pex));
		  break;
	    }

	    ivl_expr_t assign_rhs = ivl_parameter_assign_expr(par);
	    if (assign_rhs) {
		  switch (ivl_expr_type(assign_rhs)) {
		      case IVL_EX_STRING:
			fprintf(vvp_out, "P_%p .param/assign/str \"%s\";\n",
				par, ivl_expr_string(assign_rhs));
			break;
		      case IVL_EX_NUMBER: {
			const char*bits = ivl_expr_bits(assign_rhs);
			unsigned nbits = ivl_expr_width(assign_rhs);
			fprintf(vvp_out, "P_%p .param/assign/l %sC4<",
				par, ivl_expr_signed(assign_rhs) ? "+" : "");
			for (unsigned bb = 0; bb < nbits; bb += 1)
			      fprintf(vvp_out, "%c", bits[nbits-bb-1]);
			fprintf(vvp_out, ">;\n");
			break;
		      }
		      case IVL_EX_REALNUM: {
			char *res = draw_Cr_to_string(ivl_expr_dvalue(assign_rhs));
			fprintf(vvp_out, "P_%p .param/assign/real %s;\n",
				par, res);
			free(res);
			break;
		      }
		      default:
			fprintf(vvp_out, "; parameter assignment RHS type %d unsupported\n",
				ivl_expr_type(assign_rhs));
			break;
		  }
	    }

	    ivl_type_t decl_type = ivl_parameter_declared_type(par);
	    param_type_buf.len = 0;
	    vartype_put_(&param_type_buf, "");
	    if (param_emitted && decl_type && packed_param_needs_spec_(decl_type)) {
		  const char*own_name = ivl_type_typedef_name(decl_type);
		  for (unsigned adx = 0
			     ; adx < ivl_parameter_typedef_aliases(par)
			     ; adx += 1) {
			const char*alias = ivl_parameter_typedef_alias(par, adx);
			if (own_name && alias && strcmp(own_name, alias) == 0)
			      break;
			vartype_put_name_(&param_type_buf, alias);
		  }
		  if (param_packed_spec_(&param_type_buf, decl_type))
			fprintf(vvp_out, " .vpi_param_vartype P_%p, \"%s\";\n",
				par, param_type_buf.text);
	    } else if (param_emitted && decl_type) {
		  const char*own_name = ivl_type_typedef_name(decl_type);
		  for (unsigned adx = 0
			     ; adx < ivl_parameter_typedef_aliases(par)
			     ; adx += 1) {
			const char*alias = ivl_parameter_typedef_alias(par, adx);
			if (own_name && alias && strcmp(own_name, alias) == 0)
			      continue;
			vartype_put_name_(&param_type_buf, alias);
		  }
		  if (vartype_spec_(&param_type_buf, decl_type, true))
			fprintf(vvp_out, " .vpi_param_vartype P_%p, \"%s\";\n",
				par, param_type_buf.text);
	    }
      }
      free(param_type_buf.text);

      for (idx = 0 ; idx < ivl_scope_classes(net) ; idx += 1) {
	    ivl_type_t class_type = ivl_scope_class(net,idx);
	    draw_class_in_scope(class_type);
      }

	/* Scan the scope for enumeration types, and write out
	   enumeration typespecs. */

      for (idx = 0 ; idx < ivl_scope_enumerates(net) ; idx += 1) {
	    ivl_enumtype_t enumtype = ivl_scope_enumerate(net, idx);
	    draw_enumeration_in_scope(enumtype);
      }

	/* Scan the scope for logic devices. For each device, draw out
	   a functor that connects pin 0 to the output, and the
	   remaining pins to inputs. */

      for (idx = 0 ;  idx < ivl_scope_logs(net) ;  idx += 1) {
	    ivl_net_logic_t lptr = ivl_scope_log(net, idx);
	    draw_logic_in_scope(lptr);
      }


	/* Scan the signals (reg and net) and draw the appropriate
	   statements to make the signal function. */

      int toggle_coverage_unavailable = 0;
      for (idx = 0 ;  idx < ivl_scope_sigs(net) ;  idx += 1) {
	    ivl_signal_t sig = ivl_scope_sig(net, idx);
	    ivl_variable_type_t data_type = ivl_signal_data_type(sig);

	      /* Preserve the presence of declarations outside the packed
		 integral coverage slice. Some unsupported bytecode storage
		 types do not retain the compiler-local flag in their handles. */
	    bool supported_aggregate =
		  ivl_signal_unpacked_struct_member_count(sig) > 0;
	    if (!supported_aggregate && ivl_signal_dimensions(sig) == 0
		&& data_type == IVL_VT_NO_TYPE) {
		  ivl_type_t sig_type = ivl_signal_net_type(sig);
		  supported_aggregate = sig_type
			&& ivl_type_base(sig_type) == IVL_VT_NO_TYPE
			&& ivl_type_properties(sig_type) > 0
			&& !ivl_type_is_interface(sig_type);
	    }
	    if (!ivl_signal_local(sig) && ivl_signal_port(sig) != IVL_SIP_REF
		&& !supported_aggregate
		&& (data_type != IVL_VT_LOGIC && data_type != IVL_VT_BOOL
		    && !signal_is_return_value(sig)))
		  toggle_coverage_unavailable = 1;

	    switch (ivl_signal_type(sig)) {
		case IVL_SIT_REG:
		  draw_reg_in_scope(sig);
		  break;
		default:
		  draw_net_in_scope(sig);
		  break;
	    }
      }
      if (toggle_coverage_unavailable)
	    fputs("    .toggle_coverage_unavailable;\n", vvp_out);

      for (idx = 0; idx < ivl_scope_fsm_states(net); ++idx) {
	    ivl_signal_t sig;
	    int has_initializer;
	    const char*states = ivl_scope_fsm_state(net, idx, &sig, &has_initializer);
	    fprintf(vvp_out, "    .fsm/state v%p_0, %d, \"%s\";\n",
		    sig, has_initializer, states);
      }

	/* A specparam annotatable by SDF LABEL (IEEE 1800 32.4.3) keeps its
	   run-time value in a hidden local variable named _ivl_sp_<name>,
	   present only when the design calls $sdf_annotate. */
      for (idx = 0 ; idx < ivl_scope_params(net) ; idx += 1) {
	    ivl_parameter_t par = ivl_scope_param(net, idx);
	    unsigned sdx;
	    for (sdx = 0 ; sdx < ivl_scope_sigs(net) ; sdx += 1) {
		  ivl_signal_t sig = ivl_scope_sig(net, sdx);
		  const char*name = ivl_signal_basename(sig);
		  if (ivl_signal_local(sig) && strncmp(name, "_ivl_sp_", 8) == 0
		      && strcmp(name + 8, ivl_parameter_basename(par)) == 0) {
			fprintf(vvp_out, "P_%p .param/storage v%p_0;\n", par, sig);
			break;
		  }
	    }
      }

	/* Task/function formal declarations are VPI objects in their own
	   right (IEEE 1800-2017/2023 37.13). Emit them after their same-named
	   signal handles so hierarchical name lookup continues to find the
	   formal expression rather than the declaration object. */
      if (ivl_scope_type(net) == IVL_SCT_TASK
	  || ivl_scope_type(net) == IVL_SCT_FUNCTION) {
	    unsigned first = ivl_scope_type(net) == IVL_SCT_FUNCTION ? 1 : 0;
	    for (idx = first; idx < ivl_scope_ports(net); idx += 1) {
		  ivl_signal_t port = ivl_scope_port(net, idx);
		  int direction;
		  switch (ivl_signal_port(port)) {
		      case IVL_SIP_INPUT: direction = 1; break;
		      case IVL_SIP_OUTPUT: direction = 2; break;
		      case IVL_SIP_INOUT: direction = 3; break;
		      case IVL_SIP_REF: direction = 6; break;
		      default: continue;
		  }
		  fprintf(vvp_out, " .iodecl %d \"%s\" v%p_0;\n",
			  direction,
			  vvp_mangle_name(ivl_signal_basename(port)), port);
	    }
      }

      for (idx = 0 ;  idx < ivl_scope_events(net) ;  idx += 1) {
	    ivl_event_t event = ivl_scope_event(net, idx);
	    draw_event_in_scope(event, class_definition);
            if (ivl_event_vif_validity(event))
                  fprintf(vvp_out, " .eventvalid E_%p, %s;\n", event,
                          draw_net_input(ivl_event_vif_validity(event)));
      }

      for (idx = 0 ;  idx < ivl_scope_lpms(net) ;  idx += 1) {
	    ivl_lpm_t lpm = ivl_scope_lpm(net, idx);
	    draw_lpm_in_scope(lpm);
      }

      for (idx = 0 ; idx < ivl_scope_switches(net) ; idx += 1) {
	    ivl_switch_t sw = ivl_scope_switch(net, idx);
	    draw_switch_in_scope(sw);
      }

      draw_vpi_objects_in_scope(net);

	/* A system-task call or VPI expression records the current scope
	   when vvp reads it. Declare nested scopes before the body that
	   recalls them. */
      if (ivl_scope_type(net) == IVL_SCT_TASK
	  || (ivl_scope_type(net) == IVL_SCT_FUNCTION
	      && (vpi_stmt_conditions_flag
		  || scope_statement_coverage_enabled_(net)
		  || (parent && (ivl_scope_type(parent) == IVL_SCT_CLASS
				 || ivl_scope_type(parent) == IVL_SCT_PACKAGE))))) {
	    ivl_scope_children(net, (ivl_scope_f*) draw_scope, net);
	    fprintf(vvp_out, "    .scope S_%p;\n", net);
	    child_scopes_drawn = 1;
      }

      if (ivl_scope_type(net) == IVL_SCT_TASK)
	    vvp_errors += draw_task_definition(net);

      if (ivl_scope_type(net) == IVL_SCT_FUNCTION)
	    vvp_errors += draw_func_definition(net);

	/* DPI export (35.5): record any subroutine marked exported so the
	   runtime :export_dpi directives and the C stub file can be emitted
	   once every scope (hence every TD_ label and port net) exists. */
      if ((ivl_scope_type(net) == IVL_SCT_FUNCTION
	   || ivl_scope_type(net) == IVL_SCT_TASK)
	  && ivl_scope_is_dpi_export(net))
	    note_dpi_export(net);

	/* Emit definition attributes after the scope's nets: the runtime
	   string table owns the name buffers that the net records publish. */
      if (ivl_scope_type(net) == IVL_SCT_MODULE)
	    draw_scope_decl_attributes(net);

      if (!child_scopes_drawn)
	    ivl_scope_children(net, (ivl_scope_f*) draw_scope, net);
      return 0;
}

/*
 * DPI export (IEEE 1800-2017 35.5) support.
 *
 * Collect every SV subroutine that carried an `export "DPI-C"'
 * declaration (marked on the scope via ivl_scope_is_dpi_export), then at
 * end of code generation emit:
 *
 *   1. a `:export_dpi' runtime directive per export, giving the exported
 *      C name, the function's TD_ thread-definition label, its return and
 *      argument type signatures, and the vvp net labels of its return and
 *      argument port signals; and
 *
 *   2. a companion C stub file `<out>.dpiexport.c' containing, for each
 *      export, the C entry point the user's DPI object links against. The
 *      stub packs its C arguments into a generic argument buffer and calls
 *      the vvp-exported dispatcher __ivl_dpi_export_call_*.
 *
 * The runtime supports scalar formals and fixed unpacked arrays of Annex H
 * atom or packed bit/logic elements. Exported open arrays are prohibited by
 * Annex H.8.2; unsupported shapes are diagnosed and their C symbol is not
 * generated.
 */

struct dpi_export_entry_s {
      ivl_scope_t scope;
      int abi_conflict;
      struct dpi_export_entry_s*next;
};

static struct dpi_export_entry_s*dpi_exports = 0;
static struct dpi_export_entry_s*dpi_exports_tail = 0;

void note_dpi_export(ivl_scope_t scope)
{
      struct dpi_export_entry_s*ent = calloc(1, sizeof *ent);
      ent->scope = scope;
      ent->next = 0;
      if (dpi_exports_tail)
	    dpi_exports_tail->next = ent;
      else
	    dpi_exports = ent;
      dpi_exports_tail = ent;
}

/* Classify a port (or the return signal) for DPI export. Returns 1 if the
   shape is supported. On success writes the runtime signature letter
   (*sig_letter) and the C type spelling (*c_type). Signature letters:
     'i' unsigned integer atom, 'I' signed integer atom,
     'B' scalar bit return/fixed bit array, 't' scalar bit argument,
     'g' scalar logic, 'p' chandle, 'f' shortreal,
     'r' real (double), 's' string, 'V' packed bit vector,
     'W' packed logic vector, 'v' void (return only). */
static int dpi_export_classify(ivl_scope_t scope, ivl_signal_t port,
			       const char*c_name, char*sig_letter,
			       const char**c_type, int quiet)
{
      ivl_variable_type_t ptype = ivl_signal_data_type(port);
      unsigned pwid = ivl_signal_width(port);
      int is_signed = ivl_signal_signed(port);
      ivl_type_t net_type = ivl_signal_net_type(port);
      int is_return = ivl_scope_type(scope) == IVL_SCT_FUNCTION
		   && ivl_scope_ports(scope) > 0
		   && port == ivl_scope_port(scope, 0);

      if (ivl_signal_dimensions(port) > 0) {
	    if (is_return)
		  goto unsupported;
	    if (ptype == IVL_VT_REAL) {
		  int is_shortreal = ivl_type_is_shortreal(net_type);
		  *sig_letter = is_shortreal ? 'Q' : 'R';
		  *c_type = is_shortreal ? "float" : "double";
		  return 1;
	    }
	    if (ptype == IVL_VT_LOGIC || ptype == IVL_VT_BOOL) {
		  if (ivl_type_is_packed_vector(net_type)) {
			*sig_letter = ptype == IVL_VT_BOOL ? 'X' : 'Y';
			*c_type = ptype == IVL_VT_BOOL
			      ? "svBitVecVal" : "svLogicVecVal";
			return 1;
		  }
		  if (pwid == 1) {
			*sig_letter = ptype == IVL_VT_BOOL ? 'B' : 'G';
			*c_type = ptype == IVL_VT_BOOL ? "svBit" : "svLogic";
			return 1;
		  }
		  if (pwid == 8 || pwid == 16 || pwid == 32 || pwid == 64) {
			*sig_letter = 'O';
			switch (pwid) {
			    case 8:  *c_type = is_signed ? "char" : "unsigned char"; break;
			    case 16: *c_type = is_signed ? "short int" : "unsigned short int"; break;
			    case 32: *c_type = is_signed ? "int" : "unsigned int"; break;
			    default: *c_type = is_signed ? "long long int" : "unsigned long long int"; break;
			}
			return 1;
		  }
	    }
	    if (!quiet) {
		  fprintf(stderr, "%s:%u: sorry: export \"DPI-C\" '%s': fixed "
			  "unpacked array argument '%s' has an element type not "
			  "supported for DPI export; the export is dropped.\n",
			  ivl_scope_def_file(scope), ivl_scope_def_lineno(scope),
			  c_name, ivl_signal_basename(port));
	    }
	    return 0;
      }

      if (ptype == IVL_VT_REAL) {
	    int is_shortreal = ivl_type_is_shortreal(net_type);
	    *sig_letter = is_shortreal ? 'f' : 'r';
	    *c_type = is_shortreal ? "float" : "double";
	    return 1;
      }
      if (ptype == IVL_VT_STRING) {
	    *sig_letter = 's';
	    *c_type = "const char*";
	    return 1;
      }
      if ((ptype == IVL_VT_LOGIC || ptype == IVL_VT_BOOL)
          && ivl_type_is_chandle(net_type)) {
	    *sig_letter = 'p';
	    *c_type = "void*";
	    return 1;
      }
      if ((ptype == IVL_VT_LOGIC || ptype == IVL_VT_BOOL)
	  && ivl_type_is_packed_vector(net_type)) {
	    if (is_return)
		  goto unsupported;
	    *sig_letter = ptype == IVL_VT_BOOL ? 'V' : 'W';
	    *c_type = ptype == IVL_VT_BOOL
		  ? "svBitVecVal" : "svLogicVecVal";
	    return 1;
      }
      if ((ptype == IVL_VT_LOGIC || ptype == IVL_VT_BOOL) && pwid == 1) {
	    *sig_letter = ptype == IVL_VT_BOOL
		  ? (is_return ? 'B' : 't') : 'g';
	    *c_type = ptype == IVL_VT_BOOL ? "svBit" : "svLogic";
	    return 1;
      }
      if ((ptype == IVL_VT_LOGIC || ptype == IVL_VT_BOOL)
	  && (pwid == 8 || pwid == 16 || pwid == 32 || pwid == 64)) {
	    *sig_letter = is_signed ? 'I' : 'i';
	    switch (pwid) {
		case 8:  *c_type = is_signed ? "char"          : "unsigned char";      break;
		case 16: *c_type = is_signed ? "short int"     : "unsigned short int"; break;
		case 32: *c_type = is_signed ? "int"           : "unsigned int";       break;
		default: *c_type = is_signed ? "long long int" : "unsigned long long int"; break;
	    }
	    return 1;
      }
unsupported:
      if (!quiet)
	    fprintf(stderr, "%s:%u: sorry: export \"DPI-C\" '%s': %s '%s' has a "
		    "type not supported for export (integer atoms, scalar bit/logic, "
		    "chandle, strings, shortreal, and real are supported; packed "
		    "bit/logic vectors are supported only as formals, not results). "
		    "The export is dropped; calls from C will not link.\n",
		    ivl_scope_def_file(scope), ivl_scope_def_lineno(scope), c_name,
		    (port == ivl_scope_port(scope, 0)
		     && ivl_scope_type(scope) == IVL_SCT_FUNCTION)
		    ? "return" : "argument",
		    ivl_signal_basename(port));
      return 0;
}

/* Build the return/arg signatures and validate. Returns 1 if the whole
   export is supported. Fills ret_sig (single letter; 'v' remains the
   bytecode signature for both a task and a void function so existing
   :export_dpi images stay compatible),
   arg_sig (TYPE,DIRECTION pairs per argument; direction is i/o/b for
   input/output/inout), and c-type spellings for the stub. */
static int dpi_export_build_sig(ivl_scope_t scope, const char*c_name,
				int is_task, char*ret_sig,
				const char**ret_ctype, char*arg_sig,
				const char**arg_ctypes, unsigned max_args,
				unsigned*nargs_out, int quiet)
{
      unsigned nports = ivl_scope_ports(scope);
      unsigned first = is_task ? 0 : 1;
      unsigned nargs = (nports >= first) ? (nports - first) : 0;
      unsigned idx;

      if (nargs > max_args) {
	    if (!quiet)
		  fprintf(stderr, "%s:%u: sorry: export \"DPI-C\" '%s' has %u "
			  "arguments; more than %u are not supported.\n",
			  ivl_scope_def_file(scope), ivl_scope_def_lineno(scope),
			  c_name, nargs, max_args);
	    return 0;
      }

      if (is_task) {
	    *ret_sig = 'v';
	      /* IEEE 1800-2017/2023 H.8.2: an exported task is represented
		 as an int-returning C function. The value is the 35.9(a)
		 disable status, not a SystemVerilog task result. */
	    *ret_ctype = "int";
      } else {
	    ivl_signal_t rport = ivl_scope_port(scope, 0);
	    if (ivl_scope_func_type(scope) == IVL_VT_VOID) {
		  *ret_sig = 'v';
		  *ret_ctype = "void";
	    } else if (!dpi_export_classify(scope, rport, c_name,
					    ret_sig, ret_ctype, quiet)) {
		  return 0;
	    }
      }

      for (idx = 0 ; idx < nargs ; idx += 1) {
	    ivl_signal_t port = ivl_scope_port(scope, first + idx);
	    if (!dpi_export_classify(scope, port, c_name,
				     &arg_sig[2*idx], &arg_ctypes[idx], quiet))
		  return 0;
	    switch (ivl_signal_port(port)) {
		case IVL_SIP_INPUT:  arg_sig[2*idx+1] = 'i'; break;
		case IVL_SIP_OUTPUT: arg_sig[2*idx+1] = 'o'; break;
		case IVL_SIP_INOUT:  arg_sig[2*idx+1] = 'b'; break;
		default:
		  if (!quiet)
			fprintf(stderr, "%s:%u: sorry: export \"DPI-C\" '%s': "
				"argument '%s' has no DPI direction. The export "
				"is dropped.\n", ivl_scope_def_file(scope),
				ivl_scope_def_lineno(scope), c_name,
				ivl_signal_basename(port));
		  return 0;
	    }
      }
      arg_sig[2*nargs] = 0;
      *nargs_out = nargs;
      return 1;
}

struct dpi_export_abi_s {
      int is_task;
      char ret_sig;
      const char*ret_ctype;
      char arg_sig[129];
      const char*arg_ctypes[64];
      unsigned nargs;
};

static int dpi_export_get_abi(ivl_scope_t scope, const char*c_name,
                              struct dpi_export_abi_s*abi, int quiet)
{
      abi->is_task = ivl_scope_type(scope) == IVL_SCT_TASK;
      abi->ret_sig = 'v';
      abi->ret_ctype = "void";
      abi->nargs = 0;
      return dpi_export_build_sig(scope, c_name, abi->is_task,
                                  &abi->ret_sig, &abi->ret_ctype,
                                  abi->arg_sig, abi->arg_ctypes, 64,
                                  &abi->nargs, quiet);
}

static int dpi_export_abis_equal(ivl_scope_t a_scope,
                                 const struct dpi_export_abi_s*a,
                                 ivl_scope_t b_scope,
                                 const struct dpi_export_abi_s*b)
{
      unsigned idx;
      if (a->is_task != b->is_task || a->ret_sig != b->ret_sig
          || strcmp(a->ret_ctype, b->ret_ctype) != 0
          || a->nargs != b->nargs
          || strcmp(a->arg_sig, b->arg_sig) != 0)
            return 0;

      for (idx = 0 ; idx < a->nargs ; idx += 1) {
            ivl_signal_t a_port;
            ivl_signal_t b_port;
            unsigned a_first = a->is_task ? 0 : 1;
            unsigned b_first = b->is_task ? 0 : 1;
            unsigned dim;

            if (strcmp(a->arg_ctypes[idx], b->arg_ctypes[idx]) != 0)
                  return 0;

              /* V/W use the same C pointer spelling for every packed
                 vector. Their declared packed dimensions and bounds are
                 nevertheless part of the DPI type signature and control
                 how the selected SV instance interprets that storage. */
            char letter = a->arg_sig[2*idx];
            int array = letter == 'O' || letter == 'Q' || letter == 'R'
		 || letter == 'B' || letter == 'G'
		 || letter == 'X' || letter == 'Y';
            if (!array && letter != 'V' && letter != 'W')
                  continue;
            a_port = ivl_scope_port(a_scope, a_first + idx);
            b_port = ivl_scope_port(b_scope, b_first + idx);
            if (ivl_signal_signed(a_port) != ivl_signal_signed(b_port)
                || ivl_signal_width(a_port) != ivl_signal_width(b_port)
                || ivl_signal_dimensions(a_port)
                   != ivl_signal_dimensions(b_port)
                || ivl_signal_packed_dimensions(a_port)
                   != ivl_signal_packed_dimensions(b_port))
                  return 0;
            for (dim = 0 ; dim < ivl_signal_dimensions(a_port) ; dim += 1)
                  if (ivl_signal_array_dim_msb(a_port, dim)
                        != ivl_signal_array_dim_msb(b_port, dim)
                      || ivl_signal_array_dim_lsb(a_port, dim)
                        != ivl_signal_array_dim_lsb(b_port, dim))
                        return 0;
            for (dim = 0 ; dim < ivl_signal_packed_dimensions(a_port) ;
                 dim += 1)
                  if (ivl_signal_packed_msb(a_port, dim)
                        != ivl_signal_packed_msb(b_port, dim)
                      || ivl_signal_packed_lsb(a_port, dim)
                        != ivl_signal_packed_lsb(b_port, dim))
                        return 0;
      }
      return 1;
}

/* Multiple instances may legally register the same exported C name, but
   every registration must describe the same C entry point. In particular,
   an exported task and a void function both use the historical 'v' runtime
   return signature while requiring incompatible Annex H C return types
   (int versus void). Never let list order silently select that ABI. */
static void validate_dpi_export_abis(void)
{
      struct dpi_export_entry_s*base;
      for (base = dpi_exports ; base ; base = base->next) {
            const char*c_name = ivl_scope_dpi_export_c_name(base->scope);
            struct dpi_export_abi_s base_abi;
            struct dpi_export_entry_s*scan;
            int has_previous = 0;

            if (!dpi_export_get_abi(base->scope, c_name, &base_abi, 1))
                  continue;

              /* Only the first supported declaration for a C name reports
                 a conflict. Unsupported declarations are diagnosed by the
                 normal emission pass and must not hide a later valid one. */
            for (scan = dpi_exports ; scan != base ; scan = scan->next) {
                  struct dpi_export_abi_s scan_abi;
                  if (strcmp(ivl_scope_dpi_export_c_name(scan->scope),
                             c_name) == 0
                      && dpi_export_get_abi(scan->scope, c_name,
                                            &scan_abi, 1)) {
                        has_previous = 1;
                        break;
                  }
            }
            if (has_previous)
                  continue;

            for (scan = base->next ; scan ; scan = scan->next) {
                  struct dpi_export_abi_s scan_abi;
                  if (strcmp(ivl_scope_dpi_export_c_name(scan->scope),
                             c_name) != 0
                      || !dpi_export_get_abi(scan->scope, c_name,
                                             &scan_abi, 1))
                        continue;
                  if (dpi_export_abis_equal(base->scope, &base_abi,
                                            scan->scope, &scan_abi))
                        continue;

                  fprintf(stderr, "%s:%u: error: export \"DPI-C\" C name "
                          "'%s' has incompatible declarations; the "
                          "declaration at %s:%u uses a different "
                          "task/function kind or C ABI. Exports sharing a "
                          "C name must have identical Annex H signatures.\n",
                          ivl_scope_def_file(scan->scope),
                          ivl_scope_def_lineno(scan->scope), c_name,
                          ivl_scope_def_file(base->scope),
                          ivl_scope_def_lineno(base->scope));
                  vvp_errors += 1;

                  for (scan = dpi_exports ; scan ; scan = scan->next) {
                        struct dpi_export_abi_s ignored;
                        if (strcmp(ivl_scope_dpi_export_c_name(scan->scope),
                                   c_name) == 0
                            && dpi_export_get_abi(scan->scope, c_name,
                                                  &ignored, 1))
                              scan->abi_conflict = 1;
                  }
                  break;
            }
      }
}

void emit_dpi_export_directives(void)
{
      struct dpi_export_entry_s*ent;
      validate_dpi_export_abis();
      for (ent = dpi_exports ; ent ; ent = ent->next) {
	    ivl_scope_t scope = ent->scope;
	    int is_task = ivl_scope_type(scope) == IVL_SCT_TASK;
	    const char*c_name = ivl_scope_dpi_export_c_name(scope);
	    char ret_sig = 'v';
	    const char*ret_ctype = "void";
	    char arg_sig[129];
	    const char*arg_ctypes[64];
	    unsigned nargs = 0;
	    unsigned idx;

	      /* The diagnostic above says the export is dropped, so C callers
		 cannot link; that loss must fail code generation. */
	    if (!dpi_export_build_sig(scope, c_name, is_task, &ret_sig,
				      &ret_ctype, arg_sig, arg_ctypes,
				      64, &nargs, 0)) {
		  vvp_errors += 1;
		  continue;
	    }
	    if (ent->abi_conflict)
		  continue;

	    const char*td = vvp_mangle_id(ivl_scope_name(scope));

	      /* :export_dpi "cname" "TD_label" "retsig" "argsig"
			     "retnet" "argnet0 argnet1 ..." ;
	       A function's return value is delivered through the caller's
	       stack (the %ret protocol), not a persistent net, so the return
	       operand is always empty; it is retained for directive-format
	       stability. */
	    fprintf(vvp_out, ":export_dpi \"%s\" \"TD_%s\" \"%c\" \"%s\" \"\" ",
		    c_name, td, ret_sig, arg_sig);

	      /* Space-separated argument net labels. */
	    fprintf(vvp_out, "\"");
	    unsigned first = is_task ? 0 : 1;
	    for (idx = 0 ; idx < nargs ; idx += 1) {
		  ivl_signal_t port = ivl_scope_port(scope, first + idx);
		  fprintf(vvp_out, "%sv%p%s", idx ? " " : "", (void*)port,
			  ivl_signal_dimensions(port) ? "" : "_0");
	    }
	    fprintf(vvp_out, "\";\n");
      }
}

void emit_dpi_export_stub_file(const char*vvp_path)
{
      if (dpi_exports == 0)
	    return;

	/* Derive <out>.dpiexport.c next to the vvp output. */
      size_t plen = strlen(vvp_path);
      char*cpath = malloc(plen + 16);
      strcpy(cpath, vvp_path);
	/* Drop a trailing .vvp if present, else just append. */
      if (plen > 4 && strcmp(cpath + plen - 4, ".vvp") == 0)
	    cpath[plen - 4] = 0;
      strcat(cpath, ".dpiexport.c");

      FILE*out = fopen(cpath, "w");
      if (out == 0) {
	    fprintf(stderr, "error: cannot open DPI export stub file %s: ",
		    cpath);
	    perror(0);
	    free(cpath);
	    vvp_errors += 1;
	    return;
      }

      fprintf(out,
	      "/* Automatically generated by iverilog for DPI export\n"
	      " * (IEEE 1800-2017 35.5). Compile this file into your DPI\n"
	      " * shared object so calls from C resolve to the exported SV\n"
	      " * subroutines, e.g.:\n"
	      " *   gcc -shared -fPIC -o my_dpi.so my_dpi.c %s\n"
	      " * The dispatcher __ivl_dpi_export_call_* is provided by vvp\n"
	      " * and resolved via RTLD_GLOBAL at run time. */\n\n",
	      cpath);
      fprintf(out,
	      "#include <stdint.h>\n\n"
	      "typedef unsigned char svBit;\n"
	      "typedef unsigned char svLogic;\n"
	      "typedef uint32_t svBitVecVal;\n"
	      "typedef struct { uint32_t aval, bval; } svLogicVecVal;\n\n"
	      "typedef union ivl_dpi_arg_u {\n"
	      "      int64_t     i;\n"
	      "      double      r;\n"
	      "      const char* s;\n"
	      "      void*       p;\n"
	      "      uint32_t*   v;\n"
	      "      void*       a;\n"
	      "} ivl_dpi_arg_t;\n\n"
	      "extern int64_t     __ivl_dpi_export_call_i(const char*cname, int nargs, ivl_dpi_arg_t*args);\n"
	      "extern double      __ivl_dpi_export_call_r(const char*cname, int nargs, ivl_dpi_arg_t*args);\n"
	      "extern const char* __ivl_dpi_export_call_s(const char*cname, int nargs, ivl_dpi_arg_t*args);\n"
	      "extern void        __ivl_dpi_export_call_v(const char*cname, int nargs, ivl_dpi_arg_t*args);\n\n");

      struct dpi_export_entry_s*ent;
      for (ent = dpi_exports ; ent ; ent = ent->next) {
	    ivl_scope_t scope = ent->scope;
	    int is_task = ivl_scope_type(scope) == IVL_SCT_TASK;
	    const char*c_name = ivl_scope_dpi_export_c_name(scope);
	    char ret_sig = 'v';
	    const char*ret_ctype = "void";
	    char arg_sig[129];
	    const char*arg_ctypes[64];
	    unsigned nargs = 0;
	    unsigned idx;

	    if (!dpi_export_build_sig(scope, c_name, is_task, &ret_sig,
				      &ret_ctype, arg_sig, arg_ctypes,
				      64, &nargs, 1))
		  continue;
	    if (ent->abi_conflict)
		  continue;

	      /* One C stub per exported C name: a multiply-instantiated
		 module registers one export entry per instance, but the C
		 entry point is instance-agnostic (the runtime selects the
		 instance by svScope). Skip a supported name already emitted.
		 An unsupported earlier declaration must not hide this one. */
	    int already = 0;
	    struct dpi_export_entry_s*prev;
	    for (prev = dpi_exports ; prev != ent ; prev = prev->next) {
		  struct dpi_export_abi_s prev_abi;
		  if (!prev->abi_conflict
		      && strcmp(ivl_scope_dpi_export_c_name(prev->scope),
			        c_name) == 0
		      && dpi_export_get_abi(prev->scope, c_name,
					&prev_abi, 1)) {
			already = 1;
			break;
		  }
	    }
	    if (already)
		  continue;

	      /* Prototype line. */
	    fprintf(out, "%s %s(", ret_ctype, c_name);
	    if (nargs == 0) {
		  fprintf(out, "void");
	    } else {
		  for (idx = 0 ; idx < nargs ; idx += 1) {
		  char typ = arg_sig[2*idx];
		  char dir = arg_sig[2*idx+1];
		  int packed = typ == 'V' || typ == 'W';
		  int array = typ == 'O' || typ == 'Q' || typ == 'R'
			   || typ == 'B' || typ == 'G' || typ == 'X' || typ == 'Y';
		  fprintf(out, "%s%s%s%s a%u", idx ? ", " : "",
			  ((packed || array) && dir == 'i') ? "const " : "",
			  arg_ctypes[idx],
			  (packed || array || dir != 'i') ? "*" : "", idx);
		  }
	    }
	    fprintf(out, ")\n{\n");

	      /* Pack the arguments. */
	    if (nargs > 0)
		  fprintf(out, "      ivl_dpi_arg_t _a[%u];\n", nargs);
	    for (idx = 0 ; idx < nargs ; idx += 1) {
		  char typ = arg_sig[2*idx];
		  char dir = arg_sig[2*idx+1];
		  if (typ == 'V' || typ == 'W')
			fprintf(out, "      _a[%u].v = (uint32_t*)a%u;\n",
				idx, idx);
		  else if (typ == 'O' || typ == 'Q' || typ == 'R'
			   || typ == 'B' || typ == 'G' || typ == 'X' || typ == 'Y')
			fprintf(out, "      _a[%u].a = (void*)a%u;\n", idx, idx);
		  else if (typ == 'f' || typ == 'r') {
			if (dir == 'i')
			      fprintf(out, "      _a[%u].r = (double)a%u;\n",
				      idx, idx);
			else if (dir == 'b')
			      fprintf(out, "      _a[%u].r = a%u ? (double)*a%u : 0.0;\n",
				      idx, idx, idx);
			else
			      fprintf(out, "      _a[%u].r = 0.0;\n", idx);
		  } else if (typ == 'p') {
			if (dir == 'i')
			      fprintf(out, "      _a[%u].p = a%u;\n", idx, idx);
			else if (dir == 'b')
			      fprintf(out, "      _a[%u].p = a%u ? *a%u : 0;\n",
				      idx, idx, idx);
			else
			      fprintf(out, "      _a[%u].p = 0;\n", idx);
		  }
		  else if (typ == 's') {
			if (dir == 'i')
			      fprintf(out, "      _a[%u].s = a%u ? a%u : 0;\n",
				      idx, idx, idx);
			else if (dir == 'b')
			      fprintf(out, "      _a[%u].s = a%u ? *a%u : 0;\n",
				      idx, idx, idx);
			else
			      fprintf(out, "      _a[%u].s = 0;\n", idx);
		  }
		  else if (dir == 'i')
			fprintf(out, "      _a[%u].i = (int64_t)a%u;\n",
				idx, idx);
		  else if (dir == 'b')
			fprintf(out, "      _a[%u].i = a%u ? (int64_t)*a%u : 0;\n",
				idx, idx, idx);
		  else
			fprintf(out, "      _a[%u].i = 0;\n", idx);
	    }

	    const char*argptr = nargs ? "_a" : "0";
	    if (is_task) {
		  /* Reuse the integer dispatcher: for a ret_sig='v' task it
		     returns the 35.9(a) status (0 normal, 1 disabled). */
		  fprintf(out, "      int _rv = (int)__ivl_dpi_export_call_i(\"%s\", %u, %s);\n",
			  c_name, nargs, argptr);
	    } else switch (ret_sig) {
		case 'v':
		  fprintf(out, "      __ivl_dpi_export_call_v(\"%s\", %u, %s);\n",
			  c_name, nargs, argptr);
		  break;
		case 'f':
		case 'r':
		  fprintf(out, "      %s _rv = (%s)__ivl_dpi_export_call_r(\"%s\", %u, %s);\n",
			  ret_ctype,
			  ret_ctype, c_name, nargs, argptr);
		  break;
		case 's':
		  fprintf(out, "      const char* _rv = __ivl_dpi_export_call_s(\"%s\", %u, %s);\n",
			  c_name, nargs, argptr);
		  break;
		case 'p':
		  fprintf(out, "      void* _rv = (void*)(uintptr_t)__ivl_dpi_export_call_i(\"%s\", %u, %s);\n",
			  c_name, nargs, argptr);
		  break;
		default: /* integer atom or scalar bit/logic */
		  fprintf(out, "      %s _rv = (%s)__ivl_dpi_export_call_i(\"%s\", %u, %s);\n",
			  ret_ctype,
			  ret_ctype, c_name, nargs, argptr);
		  break;
	    }
	    for (idx = 0 ; idx < nargs ; idx += 1) {
	      char typ = arg_sig[2*idx];
	      char dir = arg_sig[2*idx+1];
	      int array = typ == 'O' || typ == 'Q' || typ == 'R'
		   || typ == 'B' || typ == 'G' || typ == 'X' || typ == 'Y';
	      if (dir == 'i' || array || typ == 'V' || typ == 'W') continue;
		  if (typ == 'f' || typ == 'r')
			fprintf(out, "      if (a%u) *a%u = (%s)_a[%u].r;\n",
				idx, idx, arg_ctypes[idx], idx);
		  else if (typ == 'p')
			fprintf(out, "      if (a%u) *a%u = _a[%u].p;\n",
				idx, idx, idx);
		  else if (typ == 's')
			fprintf(out, "      if (a%u) *a%u = _a[%u].s;\n",
				idx, idx, idx);
		  else
			fprintf(out, "      if (a%u) *a%u = (%s)_a[%u].i;\n",
				idx, idx, arg_ctypes[idx], idx);
	    }
	    if (is_task || ret_sig != 'v')
		  fprintf(out, "      return _rv;\n");
	    fprintf(out, "}\n\n");
      }

      fclose(out);
      fprintf(stderr, "iverilog: note: wrote DPI export C stubs to %s "
	      "(compile it into your DPI object).\n", cpath);
      free(cpath);
}
