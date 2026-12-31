/*
 * Copyright (c) 2003-2020 Stephen Williams (steve@icarus.com)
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
# include  <string.h>
# include  <stdlib.h>
# include  <assert.h>
# include  <inttypes.h>
# include  <limits.h>
# include  "ivl_alloc.h"

extern int ivl_expr_sign_cast(ivl_expr_t net);
extern unsigned ivl_expr_array_pattern_order(ivl_expr_t net,
						 unsigned idx);

struct args_info {
      char*text;
      char*obj_type;
      ivl_type_t packed_type;
      int packed_constant;
	/* True ('s' or 'u' if this argument is a calculated vec4. */
      char vec_flag;
	/* True if this argument is a calculated string. */
      char str_flag;
	/* True if this argument is a calculated real. */
      char real_flag;
	/* True if this argument is a calculated object. */
      char obj_flag;
	/* Stack position if this argument is a calculated value. */
      unsigned stack;
	/* Expression width: Only used of vec_flag is true. */
      unsigned vec_wid;
      /* A fixed-array word used as the receiver of an in-place string
       * method. The word address is captured on the vec4 stack before the
       * explicit method arguments are evaluated. */
      ivl_signal_t array_word_sig;
      /* Queue/dynamic-array element receiver passed as (container,index). */
      int container_word;
      unsigned index_stack;
      char index_sign;
      unsigned index_width;
      /* A scalar output in a captured positional container. */
      int positional_type;
      unsigned positional_flags;
      int positional_key_string;
      int positional_key_object;
      uint64_t queue_capacity;
      struct args_info *child; /* Arguments can be nested. */
	/* An element of a fixed-array class property (#2475): text holds the
	   &CPV<... prefix and the element index is on the vec4 stack. */
      int cpv_index;
      char cpv_index_sign;
      unsigned cpv_index_width;
};

struct deferred_vpi_call_info {
      long source_id;
      unsigned result;
      ivl_scope_t scope;
      unsigned action_lab;
      unsigned after_lab;
      int is_final;
};

static int is_live_sample_task_(const char*name)
{
      static const char*bases[] = {
	    "$strobe", "$fstrobe", "$monitor", "$fmonitor"
      };
      unsigned idx;
      if (!name) return 0;
      for (idx = 0; idx < sizeof bases / sizeof bases[0]; idx += 1) {
	    size_t len = strlen(bases[idx]);
	    const char*suffix;
	    if (strncmp(name, bases[idx], len) != 0) continue;
	    suffix = name + len;
	    if (!*suffix || ((suffix[0] == 'b' || suffix[0] == 'h'
			       || suffix[0] == 'o') && !suffix[1]))
		  return 1;
      }
      return 0;
}

/*
 * IEEE 1800-2023 37.42 detail 7: the simulator does not evaluate system
 * task and function arguments when it calls them; a value exists only when
 * the application asks for it. Icarus's own modules (vpi/) always read
 * every argument, so their calls keep the eager stack arguments and the
 * .vvp output is unchanged for them. The name list is generated from the
 * vpi/ sources; a builtin missing from it still works, because a lazy
 * handle answers vpi_get_value like a stack handle, only more slowly.
 */
static const char*vpi_builtin_names_[] = {
# include  "vpi_builtin_names.h"
};

static int cmp_name_(const void*a, const void*b)
{
      return strcmp(*(const char*const*)a, *(const char*const*)b);
}

static int vpi_args_are_lazy_(const char*name)
{
      static int sorted = 0;
      size_t count = sizeof vpi_builtin_names_ / sizeof vpi_builtin_names_[0];
      if (!name || strncmp(name, "$ivl_", 5) == 0) return 0;
      if (!sorted) {
	    qsort(vpi_builtin_names_, count, sizeof(char*), cmp_name_);
	    sorted = 1;
      }
      return !bsearch(&name, vpi_builtin_names_, count, sizeof(char*), cmp_name_);
}

/* Annex K object and operator codes used by the lazy argument records. */
enum {
      LAZY_vpiFuncCall = 19, LAZY_vpiOperation = 39, LAZY_vpiPartSelect = 42,
      LAZY_vpiSysFuncCall = 56, LAZY_vpiCastOp = 67, LAZY_vpiBitSelect = 106,
      LAZY_vpiIndexedPartSelect = 130, LAZY_vpiMember = 742
};

/* A class or interface method call carries its receiver as the first
   argument of the lowered user function. The method scope's first port is
   the implicit `this' handle. */
static int lazy_call_method_(ivl_expr_t expr)
{
      ivl_scope_t def = ivl_expr_type(expr) == IVL_EX_UFUNC
	    ? ivl_expr_def(expr) : 0;
      ivl_signal_t port;
      const char*name;
      if (!def || ivl_scope_type(def) != IVL_SCT_FUNCTION
	  || ivl_scope_ports(def) == 0)
	    return 0;
      for (unsigned idx = 0; idx < ivl_scope_ports(def); idx += 1) {
	    port = ivl_scope_port(def, idx);
	    name = port ? ivl_signal_basename(port) : 0;
	    if (name && strcmp(name, "@") == 0) return 1;
      }
      return 0;
}

/* The method suffix of an internal system-function lowering, such as
   $ivl_string_method$len -> len. */
static const char*lazy_method_suffix_(const char*name)
{
      const char*mark;
      if (!name) return 0;
      mark = strstr(name, "method$");
      return mark ? mark + 7 : 0;
}

struct lazy_op_ {
      char code;
      int vpi_op;
      const char*text;
      int prec;
};

static const struct lazy_op_ lazy_binary_ops_[] = {
      {'p', 43, "**", 80}, {'*', 25, "*", 70}, {'/', 12, "/", 70},
      {'%', 13, "%", 70}, {'+', 24, "+", 60}, {'-', 11, "-", 60},
      {'l', 22, "<<", 50}, {'r', 23, ">>", 50}, {'R', 42, ">>>", 50},
      {'<', 20, "<", 40}, {'L', 21, "<=", 40}, {'>', 18, ">", 40},
      {'G', 19, ">=", 40}, {'e', 14, "==", 35}, {'n', 15, "!=", 35},
      {'E', 16, "===", 35}, {'N', 17, "!==", 35}, {'w', 69, "==?", 35},
      {'W', 70, "!=?", 35}, {'&', 28, "&", 30}, {'^', 30, "^", 28},
      {'X', 31, "~^", 28}, {'|', 29, "|", 26}, {'a', 26, "&&", 20},
      {'o', 27, "||", 18}, {'q', 94, "->", 5}, {'Q', 68, "<->", 5},
      {0, 0, 0, 0}
};

static const struct lazy_op_ lazy_unary_ops_[] = {
      {'-', 1, "-", 90}, {'+', 2, "+", 90}, {'!', 3, "!", 90},
      {'~', 4, "~", 90}, {'&', 5, "&", 90}, {'A', 6, "~&", 90},
      {'|', 7, "|", 90}, {'N', 8, "~|", 90}, {'^', 9, "^", 90},
      {'X', 10, "~^", 90}, {'I', 63, "++", 90}, {'D', 65, "--", 90},
      {'i', 62, "++", 90}, {'d', 64, "--", 90},
      {0, 0, 0, 0}
};

static const struct lazy_op_*lazy_find_op_(const struct lazy_op_*tab, char code)
{
      for (; tab->code; tab += 1)
	    if (tab->code == code) return tab;
      return 0;
}

/* A one-operand select without a base offset only pads or re-signs.
   Implicit conversion unary nodes are likewise transparent to source
   decompilation; neither changes the operand's declared identity. */
static ivl_expr_t lazy_strip_pad_(ivl_expr_t expr)
{
      for (;;) {
	    if (ivl_expr_type(expr) == IVL_EX_SELECT && !ivl_expr_oper2(expr)
		&& ivl_expr_oper1(expr) && !ivl_expr_explicit_cast(expr)) {
		  expr = ivl_expr_oper1(expr);
		  continue;
	    }
	    if (ivl_expr_type(expr) == IVL_EX_UNARY && ivl_expr_oper1(expr)) {
		  char op = ivl_expr_opcode(expr);
		  if (op == '2' || op == 'v' || op == 'r' || op == 'f') {
			expr = ivl_expr_oper1(expr);
			continue;
		  }
	    }
	    break;
      }
      return expr;
}

static char lazy_value_kind_(ivl_expr_t expr)
{
      switch (ivl_expr_value(expr)) {
	  case IVL_VT_LOGIC:
	  case IVL_VT_BOOL:
	    return ivl_expr_signed(expr) ? 's' : 'u';
	  case IVL_VT_REAL:
	    return 'r';
	  case IVL_VT_STRING:
	    return 'S';
	  default:
	    return 0;
      }
}

/* Growable text for decompilation. */
struct lazy_text_ { char*buf; size_t len, cap; };

enum lazy_expr_mode_ { LAZY_ARGUMENT, LAZY_DECLARATION, LAZY_STATEMENT,
			     LAZY_FORCE_RHS, LAZY_FORMAL, LAZY_WAIT, LAZY_OPERAND };

/* Annex M assignment-pattern operation code. */
enum { LAZY_vpiAssignmentPatternOp = 75 };

static void lazy_puts_(struct lazy_text_*t, const char*s)
{
      size_t n = strlen(s);
      if (t->len + n + 1 > t->cap) {
	    t->cap = (t->len + n + 1) * 2;
	    t->buf = realloc(t->buf, t->cap);
      }
      memcpy(t->buf + t->len, s, n + 1);
      t->len += n;
}

/* The canonical word of an array word expression with a constant index
   into a one-dimensional array; false for anything else. */
static int lazy_array_word_(ivl_expr_t expr, long*word)
{
      ivl_expr_t idx = ivl_expr_oper1(expr);
      if (!idx || ivl_signal_dimensions(ivl_expr_signal(expr)) != 1
	  || !number_is_immediate(idx, IMM_WID, 0) || number_is_unknown(idx))
	    return 0;
      *word = get_number_immediate(idx);
      return *word >= 0
	    && (unsigned long)*word < ivl_signal_array_count(ivl_expr_signal(expr));
}

static char* draw_lazy_expr_mode_(ivl_expr_t expr,
				  enum lazy_expr_mode_ mode);

/* The ordinary handle or &A<array,word> operand for a signal access.
   Word expressions are evaluated on demand, just like other selector
   expressions. */
static char* lazy_signal_arg_(ivl_expr_t node, enum lazy_expr_mode_ mode)
{
      ivl_signal_t sig = ivl_expr_signal(node);
      long word;
      char buf[128];
      if (!ivl_expr_oper1(node)) {
	    if (ivl_signal_dimensions(sig)) return 0;
	    snprintf(buf, sizeof buf, "v%p_0", sig);
	    return strdup(buf);
      }
      if (ivl_signal_dimensions(sig) != 1) return 0;
      if (lazy_array_word_(node, &word)) {
	    snprintf(buf, sizeof buf, "&A<v%p, %ld>", sig, word);
	    return strdup(buf);
      }
      char*word_arg = draw_lazy_expr_mode_(ivl_expr_oper1(node),
					   LAZY_ARGUMENT);
      if (!word_arg) return 0;
      snprintf(buf, sizeof buf, "&A<v%p, %s>", sig, word_arg);
      free(word_arg);
      return strdup(buf);
}

struct lazy_select_ {
      ivl_expr_t base;
      long word, left, right;
};

struct lazy_expr_select_ {
      ivl_expr_t base;
      long left, right;
};

struct lazy_packed_select_ {
      ivl_signal_t sig;
      int inside_row;
      long left, right;
      unsigned nindices;
      long indices[32];
};

/* A constant select of a multidimensional packed signal.  Translate the
   canonical LSB-first offset through the declared ranges.  A slice inside
   one rightmost row keeps its declared row prefix and bounds; any other
   slice is a select of the one-dimensional concatenation of the actual. */
static int lazy_packed_select_(ivl_expr_t expr,
			       struct lazy_packed_select_*sel)
{
      ivl_expr_t base = ivl_expr_oper1(expr);
      ivl_expr_t off = ivl_expr_oper2(expr);
      unsigned wid = ivl_expr_width(expr);
      long first;
      unsigned dims;
      unsigned long total, prod = 1, leaf, row_size;
      long msb[32], lsb[32];
      unsigned long counts[32];

      if (!base || ivl_expr_type(base) != IVL_EX_SIGNAL || !off || !wid
	  || !number_is_immediate(off, 32, 0) || number_is_unknown(off)
	  || ivl_expr_oper1(base))
	    return 0;
      sel->sig = ivl_expr_signal(base);
      if (ivl_signal_dimensions(sel->sig) != 0) return 0;
      dims = ivl_signal_packed_dimensions(sel->sig);
      if (dims < 2 || dims > 32) return 0;
      first = get_number_immediate(off);
      total = ivl_signal_width(sel->sig);
      if (first < 0 || (unsigned long)first >= total
	  || wid > total - (unsigned long)first)
	    return 0;
      for (unsigned d = 0; d < dims; d += 1) {
	    long diff;
	    msb[d] = ivl_signal_packed_msb(sel->sig, d);
	    lsb[d] = ivl_signal_packed_lsb(sel->sig, d);
	    diff = msb[d] >= lsb[d] ? msb[d] - lsb[d] : lsb[d] - msb[d];
	    counts[d] = (unsigned long)diff + 1;
	    if (prod > total / counts[d]) return 0;
	    prod *= counts[d];
      }
      if (!prod || total % prod) return 0;
      leaf = total / prod;
      row_size = counts[dims - 1] * leaf;
      if (leaf == 1 && row_size && wid <= row_size
	  && first / (long)row_size
	       == (first + (long)wid - 1) / (long)row_size) {
	    unsigned long row_flat = (unsigned long)first / row_size;
	    unsigned long local_first = (unsigned long)first % row_size;
	    long lm = msb[dims - 1], ll = lsb[dims - 1];
	    long rights = lm >= ll ? ll + (long)local_first
		  : ll - (long)local_first;
	    sel->inside_row = 1;
	    sel->nindices = dims - 1;
	    for (int d = (int)dims - 2; d >= 0; d -= 1) {
		  unsigned long k = row_flat % counts[d];
		  row_flat /= counts[d];
		  sel->indices[d] = msb[d] >= lsb[d]
			? lsb[d] + (long)k : lsb[d] - (long)k;
	    }
	    sel->right = rights;
	    sel->left = lm >= ll ? rights + (long)wid - 1
		  : rights - (long)wid + 1;
	    return 1;
      }
      sel->inside_row = 0;
      sel->nindices = 0;
      sel->left = first + (long)wid - 1;
      sel->right = first;
      return 1;
}

/* Convert a canonical packed offset to the parent's declared range. */
static int lazy_select_(ivl_expr_t expr, enum lazy_expr_mode_ mode,
			struct lazy_select_*sel)
{
      ivl_expr_t base = ivl_expr_oper1(expr);
      ivl_expr_t off = ivl_expr_oper2(expr);
      unsigned wid = ivl_expr_width(expr);
      ivl_signal_t sig;
      long msb, lsb, first;

	/* The packed offset and array-word index are separate coordinates. */
      if (!base || ivl_expr_type(base) != IVL_EX_SIGNAL || !off || !wid
	  || !number_is_immediate(off, 32, 0) || number_is_unknown(off))
	    return 0;
      sig = ivl_expr_signal(base);
      if (ivl_signal_packed_dimensions(sig) != 1) return 0;
      sel->word = -1;
      if (ivl_expr_oper1(base)) {
	    if (ivl_signal_dimensions(sig) != 1)
		  return 0;
	    if (!lazy_array_word_(base, &sel->word))
		  sel->word = -1;
      } else if (ivl_signal_dimensions(sig)) {
	    return 0;
      }
      first = get_number_immediate(off);
      if (first < 0 || (unsigned long)first >= ivl_signal_width(sig)
	  || wid > ivl_signal_width(sig) - (unsigned long)first)
	    return 0;
      msb = ivl_signal_packed_msb(sig, 0);
      lsb = ivl_signal_packed_lsb(sig, 0);
      sel->base = base;
      sel->right = msb >= lsb ? lsb + first : lsb - first;
      sel->left = msb >= lsb ? sel->right + (long)(wid - 1)
	    : sel->right - (long)(wid - 1);
      return 1;
}

/* A packed slice of a general expression has canonical bit bounds. */
static int lazy_expr_select_(ivl_expr_t expr,
			     struct lazy_expr_select_*sel)
{
      ivl_expr_t base = ivl_expr_oper1(expr);
      ivl_expr_t off = ivl_expr_oper2(expr);
      unsigned wid = ivl_expr_width(expr);
      long first, source_wid;

      if (!base || ivl_expr_type(base) == IVL_EX_SIGNAL || !off || !wid
	  || !number_is_immediate(off, 32, 0) || number_is_unknown(off))
	    return 0;
      first = get_number_immediate(off);
      source_wid = ivl_expr_width(base);
      if (first < 0 || source_wid <= 0 || first >= source_wid
	  || (unsigned long)wid > (unsigned long)(source_wid - first))
	    return 0;
      sel->base = base;
      sel->right = first;
      sel->left = first + (long)(wid - 1);
      return 1;
}

/* A dynamic-array, queue or associative-array element select. */
static int lazy_container_select_(ivl_expr_t expr, ivl_expr_t*base_out,
				  ivl_expr_t*key_out)
{
      ivl_expr_t base, key;
      ivl_type_t type;
      ivl_variable_type_t value;
      if (!expr || ivl_expr_type(expr) != IVL_EX_SELECT
	  || ivl_expr_explicit_cast(expr) || ivl_expr_select_source(expr))
	    return 0;
      base = ivl_expr_oper1(expr);
      key = ivl_expr_oper2(expr);
      if (!base || !key) return 0;
      value = ivl_expr_value(base);
      type = ivl_expr_net_type(base);
      if (value != IVL_VT_DARRAY && value != IVL_VT_QUEUE
	  && (!type || (ivl_type_base(type) != IVL_VT_DARRAY
			&& ivl_type_base(type) != IVL_VT_QUEUE)))
	    return 0;
      *base_out = base;
      *key_out = key;
      return 1;
}

/* A signed constant operand handle, as narrow as its value allows. */
static char* lazy_int_const_(long value)
{
      char buf[48];
      unsigned bit, wid = 2;
      while (wid < 32 && (value >= (1L << (wid - 1)) || value < -(1L << (wid - 1))))
	    wid += 1;
      char*dp = buf + snprintf(buf, sizeof buf, "%u'sb", wid);
      for (bit = wid; bit > 0; bit -= 1)
	    *dp++ = ((unsigned long)value >> (bit - 1)) & 1 ? '1' : '0';
      *dp = 0;
      return strdup(buf);
}

static const char*lazy_cast_type_name_(ivl_type_t type, char*buf, size_t len)
{
      const char*name = type ? ivl_type_typedef_name(type) : 0;
      int code;
      if (name && *name) return name;
      code = type ? ivl_type_typedef_vpi_type(type) : 0;
      switch (code) {
	  case vpiByteTypespec: return "byte";
	  case vpiShortIntTypespec: return "shortint";
	  case vpiIntTypespec: return "int";
	  case vpiLongIntTypespec: return "longint";
	  case vpiIntegerTypespec: return "integer";
	  case vpiTimeTypespec: return "time";
	  case vpiRealTypespec: return "real";
	  case vpiStringTypespec: return "string";
	  case vpiLogicTypespec:
	  case vpiBitTypespec:
	    if (type && ivl_type_packed_dimensions(type) == 1) {
		  snprintf(buf, len, "%s [%d:%d]",
			   code == vpiBitTypespec ? "bit" : "logic",
			   ivl_type_packed_msb(type, 0),
			   ivl_type_packed_lsb(type, 0));
		  return buf;
	    }
	    return code == vpiBitTypespec ? "bit" : "logic";
	  default:
	    return 0;
      }
}

/* 37.59 detail 2: decompile with parentheses only where precedence needs
   them and a single space around each binary operator. Returns the
   precedence of EXPR's top operator, or 0 for a shape it cannot write. */
static int lazy_decompile_(ivl_expr_t expr, struct lazy_text_*t,
			  enum lazy_expr_mode_ mode)
{
      char buf[128];
      int statement = mode == LAZY_STATEMENT || mode == LAZY_WAIT;
      int wait_statement = mode == LAZY_WAIT;
      if (mode == LAZY_STATEMENT
	  && (ivl_expr_value(expr) == IVL_VT_CLASS
	      || ivl_expr_value(expr) == IVL_VT_DARRAY
	      || ivl_expr_value(expr) == IVL_VT_QUEUE))
	    return 0;
      char kind = lazy_value_kind_(expr);
      if (wait_statement && (ivl_expr_value(expr) == IVL_VT_CLASS
			     || ivl_expr_value(expr) == IVL_VT_DARRAY
			     || ivl_expr_value(expr) == IVL_VT_QUEUE))
	    kind = 'o';
      if (statement && !kind
	  && !(wait_statement && ivl_expr_type(expr) == IVL_EX_EVENT))
	    return 0;
      expr = lazy_strip_pad_(expr);
      switch (ivl_expr_type(expr)) {
	  case IVL_EX_SIGNAL: {
	    ivl_signal_t sig = ivl_expr_signal(expr);
	    long word;
	    lazy_puts_(t, ivl_signal_basename(sig));
	    if (!ivl_expr_oper1(expr))
		  return !statement || !ivl_signal_dimensions(sig) ? 100 : 0;
	      /* A constant word of a one-dimensional array, by its declared
		 address. */
	    if (!lazy_array_word_(expr, &word)) {
		  struct lazy_text_ s = {0, 0, 0};
		  if (ivl_signal_dimensions(sig) != 1
		      || !lazy_decompile_(ivl_expr_oper1(expr), &s,
					 LAZY_ARGUMENT)
		      || !s.buf) {
			free(s.buf);
			return 0;
		  }
		  lazy_puts_(t, "[");
		  lazy_puts_(t, s.buf);
		  lazy_puts_(t, "]");
		  free(s.buf);
		  return 100;
	    }
	    snprintf(buf, sizeof buf, "[%ld]",
		     ivl_signal_array_base(sig) + word);
	    lazy_puts_(t, buf);
	    return 100;
	  }
	  case IVL_EX_NUMBER: {
	    ivl_parameter_t par = ivl_expr_parameter(expr);
	    unsigned wid = ivl_expr_width(expr), idx;
	    const char*bits = ivl_expr_bits(expr);
	    int is_signed = ivl_expr_signed(expr), known = wid <= 64;
	    uint64_t value = 0;
	    if (par) {
		  lazy_puts_(t, ivl_parameter_basename(par));
		  return 100;
	    }
	    for (idx = 0; known && idx < wid; idx += 1) {
		  if (bits[idx] != '0' && bits[idx] != '1') known = 0;
		  else if (bits[idx] == '1') value |= (uint64_t)1 << idx;
	    }
	    if (known && is_signed && wid == 32) {
		  snprintf(buf, sizeof buf, "%" PRId64,
			   (int64_t)(int32_t)(uint32_t)value);
		  lazy_puts_(t, buf);
	    } else if (known) {
		  snprintf(buf, sizeof buf, "%u'%sd%" PRIu64, wid,
			   is_signed ? "s" : "", value);
		  lazy_puts_(t, buf);
	    } else {
		  snprintf(buf, sizeof buf, "%u'%sb", wid, is_signed ? "s" : "");
		  lazy_puts_(t, buf);
		  for (idx = wid; idx > 0; idx -= 1) {
			buf[0] = bits[idx-1];
			buf[1] = 0;
			lazy_puts_(t, buf);
		  }
	    }
	    return 100;
	  }
	  case IVL_EX_SELECT: {
	    struct lazy_select_ sel;
	    ivl_expr_t base = ivl_expr_oper1(expr);
	    ivl_expr_t src = ivl_expr_select_source(expr);
	    ivl_signal_t sig;
	    unsigned wid = ivl_expr_width(expr);
	    if (ivl_expr_explicit_cast(expr)) {
		  ivl_type_t ctype = ivl_expr_net_type(expr);
		  const char*tname;
		  if (ivl_expr_sign_cast(expr))
			tname = ctype && ivl_type_signed(ctype) ? "signed" : "unsigned";
		  else
			tname = lazy_cast_type_name_(ctype, buf, sizeof buf);
		  struct lazy_text_ a = {0, 0, 0};
		  int ap;
		  if (!tname) return 0;
		  ap = lazy_decompile_(base, &a, mode);
		  if (ap) {
			lazy_puts_(t, tname);
			lazy_puts_(t, "'(");
			lazy_puts_(t, a.buf);
			lazy_puts_(t, ")");
		  }
		  free(a.buf);
		  return ap ? 100 : 0;
	    }
	    if (src) {
		  struct lazy_text_ s = {0, 0, 0};
		  int sp;
		  unsigned char sk = ivl_expr_select_source_kind(expr);
		  sig = ivl_expr_signal(base);
		  if (ivl_signal_packed_dimensions(sig) != 1) return 0;
		  sp = lazy_decompile_(src, &s, mode);
		  if (!sp || !s.buf) { free(s.buf); return 0; }
		  if (!lazy_decompile_(base, t, LAZY_ARGUMENT)) {
			free(s.buf);
			return 0;
		  }
		  lazy_puts_(t, "[");
		  lazy_puts_(t, s.buf);
		  if (sk == 2) {
			lazy_puts_(t, ivl_expr_sel_type(expr) == IVL_SEL_IDX_DOWN
				   ? " -: " : " +: ");
			snprintf(buf, sizeof buf, "%u", wid);
			lazy_puts_(t, buf);
		  }
		  lazy_puts_(t, "]");
		  free(s.buf);
		  return 100;
	    }
	    {
	      ivl_expr_t cbase, ckey;
	      if (lazy_container_select_(expr, &cbase, &ckey)) {
		struct lazy_text_ b = {0, 0, 0}, k = {0, 0, 0};
		int bp = lazy_decompile_(cbase, &b, mode);
		int kp = lazy_decompile_(ckey, &k, LAZY_ARGUMENT);
		int ok = bp && kp && b.buf && k.buf;
		if (ok) {
		      if (bp < 100) lazy_puts_(t, "{");
		      lazy_puts_(t, b.buf);
		      if (bp < 100) lazy_puts_(t, "}");
		      lazy_puts_(t, "[");
		      lazy_puts_(t, k.buf);
		      lazy_puts_(t, "]");
		}
		free(b.buf);
		free(k.buf);
		return ok ? 100 : 0;
	      }
	    }
	        if (lazy_select_(expr, mode, &sel)) {
  if (!lazy_decompile_(sel.base, t, mode)) return 0;
  if (wid == 1)
	snprintf(buf, sizeof buf, "[%ld]", sel.right);
  else
	snprintf(buf, sizeof buf, "[%ld:%ld]", sel.left, sel.right);
  lazy_puts_(t, buf);
  return 100;
    }
    struct lazy_packed_select_ psel;
    if (lazy_packed_select_(expr, &psel)) {
  struct lazy_text_ b = {0, 0, 0};
  if (!lazy_decompile_(ivl_expr_oper1(expr), &b, mode) || !b.buf) {
	free(b.buf);
	return 0;
  }
  if (psel.inside_row) {
	lazy_puts_(t, b.buf);
	for (unsigned i = 0; i < psel.nindices; i += 1) {
	      snprintf(buf, sizeof buf, "[%ld]", psel.indices[i]);
	      lazy_puts_(t, buf);
	}
  } else {
	lazy_puts_(t, "{");
	lazy_puts_(t, b.buf);
	lazy_puts_(t, "}");
  }
  if (wid == 1)
	snprintf(buf, sizeof buf, "[%ld]", psel.left);
  else
	snprintf(buf, sizeof buf, "[%ld:%ld]", psel.left, psel.right);
  lazy_puts_(t, buf);
  free(b.buf);
  return 100;
    }
    struct lazy_expr_select_ esel;
    if (lazy_expr_select_(expr, &esel)) {
	  struct lazy_text_ b = {0, 0, 0};
	  int bp = lazy_decompile_(esel.base, &b, mode);
	  if (!bp || !b.buf) {
		free(b.buf);
		return 0;
	  }
	  if (bp < 100) lazy_puts_(t, "{");
	  lazy_puts_(t, b.buf);
	  if (bp < 100) lazy_puts_(t, "}");
	  if (wid == 1)
		snprintf(buf, sizeof buf, "[%ld]", esel.right);
	  else
		snprintf(buf, sizeof buf, "[%ld:%ld]", esel.left, esel.right);
	  lazy_puts_(t, buf);
	  free(b.buf);
	  return 100;
    }
    return 0;
	  }
	  case IVL_EX_REALNUM:
	    snprintf(buf, sizeof buf, "%.17g", ivl_expr_dvalue(expr));
	    if (!strpbrk(buf, ".eEn")) strcat(buf, ".0");
	    lazy_puts_(t, buf);
	    return 100;
	  case IVL_EX_STRING:
	    lazy_puts_(t, "\"");
	    lazy_puts_(t, ivl_expr_string(expr));
	    lazy_puts_(t, "\"");
	    return 100;
	  case IVL_EX_BINARY: {
	    const struct lazy_op_*op = lazy_find_op_(lazy_binary_ops_,
						     ivl_expr_opcode(expr));
	    struct lazy_text_ l = {0, 0, 0}, r = {0, 0, 0};
	    int lp, rp, ok;
	    if (!op) return 0;
	    lp = lazy_decompile_(ivl_expr_oper1(expr), &l, mode);
	    rp = lazy_decompile_(ivl_expr_oper2(expr), &r, mode);
	    ok = lp && rp;
	    if (ok) {
		    /* Left associative: a right operand of equal
		       precedence needs parentheses. */
		  if (lp < op->prec) lazy_puts_(t, "(");
		  lazy_puts_(t, l.buf);
		  if (lp < op->prec) lazy_puts_(t, ")");
		  lazy_puts_(t, " ");
		  lazy_puts_(t, op->text);
		  lazy_puts_(t, " ");
		  if (rp <= op->prec) lazy_puts_(t, "(");
		  lazy_puts_(t, r.buf);
		  if (rp <= op->prec) lazy_puts_(t, ")");
	    }
	    free(l.buf);
	    free(r.buf);
	    return ok ? op->prec : 0;
	  }
	  case IVL_EX_UNARY: {
	    const struct lazy_op_*op = lazy_find_op_(lazy_unary_ops_,
						     ivl_expr_opcode(expr));
	    struct lazy_text_ a = {0, 0, 0};
	    int ap, post;
	    if (!op) return 0;
	    ap = lazy_decompile_(ivl_expr_oper1(expr), &a, mode);
	    post = op->code == 'i' || op->code == 'd';
	    if (ap) {
		  if (!post) lazy_puts_(t, op->text);
		  if (ap < op->prec) lazy_puts_(t, "(");
		  lazy_puts_(t, a.buf);
		  if (ap < op->prec) lazy_puts_(t, ")");
		  if (post) lazy_puts_(t, op->text);
	    }
	    free(a.buf);
	    return ap ? op->prec : 0;
	  }
	  case IVL_EX_TERNARY: {
	    struct lazy_text_ c = {0, 0, 0}, a = {0, 0, 0}, b = {0, 0, 0};
	    int cp = lazy_decompile_(ivl_expr_oper1(expr), &c, mode);
	    int ap = lazy_decompile_(ivl_expr_oper2(expr), &a, mode);
	    int bp = lazy_decompile_(ivl_expr_oper3(expr), &b, mode);
	    int ok = cp && ap && bp;
	    if (ok) {
		  if (cp <= 10) lazy_puts_(t, "(");
		  lazy_puts_(t, c.buf);
		  if (cp <= 10) lazy_puts_(t, ")");
		  lazy_puts_(t, " ? ");
		  lazy_puts_(t, a.buf);
		  lazy_puts_(t, " : ");
		  lazy_puts_(t, b.buf);
	    }
	    free(c.buf);
	    free(a.buf);
	    free(b.buf);
	    return ok ? 10 : 0;
	  }
	  case IVL_EX_CONCAT: {
	    unsigned idx, rep = ivl_expr_repeat(expr);
	    int ok = 1;
	    if (rep != 1) {
		  snprintf(buf, sizeof buf, "{%u", rep);
		  lazy_puts_(t, buf);
	    }
	    lazy_puts_(t, "{");
	    for (idx = 0; ok && idx < ivl_expr_parms(expr); idx += 1) {
		  if (idx) lazy_puts_(t, ", ");
		  ok = lazy_decompile_(ivl_expr_parm(expr, idx), t, mode) != 0;
	    }
	    lazy_puts_(t, rep != 1 ? "}}" : "}");
	    return ok ? 100 : 0;
	  }
	  case IVL_EX_ARRAY_PATTERN: {
	    unsigned idx;
	    int ok = 1;
	    if (mode == LAZY_STATEMENT) return 0;
	    lazy_puts_(t, "'{");
	    for (idx = 0; ok && idx < ivl_expr_parms(expr); idx += 1) {
		  unsigned pidx = ivl_expr_array_pattern_order(expr, idx);
		  if (idx) lazy_puts_(t, ", ");
		  ok = lazy_decompile_(ivl_expr_parm(expr, pidx), t, mode) != 0;
	    }
	    lazy_puts_(t, "}");
	    return ok ? 100 : 0;
	  }
	  case IVL_EX_PROPERTY: {
	    if (mode == LAZY_STATEMENT) return 0;
	    ivl_expr_t base = ivl_expr_oper2(expr);
	    ivl_expr_t index = ivl_expr_oper1(expr);
	    ivl_signal_t root = ivl_expr_signal(expr);
	    const char*name = ivl_expr_name(expr);
	    struct lazy_text_ b = {0, 0, 0};
	    if (!name) return 0;
	    if (base) {
		  if (!lazy_decompile_(base, &b, mode) || !b.buf) {
			free(b.buf);
			return 0;
		  }
		  lazy_puts_(t, b.buf);
		  free(b.buf);
	    } else if (root) {
		  lazy_puts_(t, ivl_signal_basename(root));
	    } else {
		  return 0;
	    }
	    lazy_puts_(t, ".");
	    lazy_puts_(t, name);
	    if (index) {
		  struct lazy_text_ ix = {0, 0, 0};
		  if (!lazy_decompile_(index, &ix, LAZY_ARGUMENT) || !ix.buf) {
			free(ix.buf);
			return 0;
		  }
		  lazy_puts_(t, "[");
		  lazy_puts_(t, ix.buf);
		  lazy_puts_(t, "]");
		  free(ix.buf);
	    }
	    return 100;
	  }
	  case IVL_EX_EVENT: {
	    if (mode != LAZY_WAIT) return 0;
	    ivl_event_t ev = ivl_expr_event(expr);
	    const char*name = ev ? ivl_event_basename(ev) : 0;
	    if (!name) return 0;
	    lazy_puts_(t, name);
	    return 100;
	  }
	  case IVL_EX_UFUNC:
	  case IVL_EX_SFUNC: {
	    unsigned idx, first = 0;
	    int ok = 1, method = 0;
	    if (mode == LAZY_STATEMENT) return 0;
	    const char*name = ivl_expr_type(expr) == IVL_EX_UFUNC
		  ? ivl_scope_basename(ivl_expr_def(expr))
		  : ivl_expr_name(expr);
	    if (!name) return 0;
	    if (ivl_expr_type(expr) == IVL_EX_SFUNC) {
		  if (strcmp(name, "$ivl_event_method$triggered") == 0
		      || strcmp(name, "$ivl_event_method$handle_triggered") == 0
		      || strcmp(name, "$ivl_class_event_method$triggered") == 0) {
			if (ivl_expr_parms(expr) < 1
			    || !lazy_decompile_(ivl_expr_parm(expr, 0), t, mode))
			      return 0;
			lazy_puts_(t, ".triggered");
			return 100;
		  }
		  if (strcmp(name, "$ivl_event_method$triggered_arr") == 0) {
			struct lazy_text_ ix = {0, 0, 0};
			if (ivl_expr_parms(expr) < 2
			    || !lazy_decompile_(ivl_expr_parm(expr, 0), t, mode)
			    || !lazy_decompile_(ivl_expr_parm(expr, 1), &ix,
						LAZY_ARGUMENT)
			    || !ix.buf) {
			      free(ix.buf);
			      return 0;
			}
			lazy_puts_(t, "[");
			lazy_puts_(t, ix.buf);
			lazy_puts_(t, "].triggered");
			free(ix.buf);
			return 100;
		  }
		  if (lazy_method_suffix_(name)) method = 1;
	    } else if (lazy_call_method_(expr)) {
		  method = 1;
	    }
	    if (method) {
		  if (ivl_expr_parms(expr) < 1
		      || !lazy_decompile_(ivl_expr_parm(expr, 0), t, mode))
			return 0;
		  lazy_puts_(t, ".");
		  lazy_puts_(t, ivl_expr_type(expr) == IVL_EX_SFUNC
			     ? lazy_method_suffix_(name) : name);
		  first = 1;
	    } else {
		  lazy_puts_(t, name);
		  first = 0;
	    }
	    if (method || ivl_expr_parms(expr) > 0) {
		  lazy_puts_(t, "(");
		  for (idx = first; ok && idx < ivl_expr_parms(expr); idx += 1) {
			if (idx != first) lazy_puts_(t, ", ");
			ok = lazy_decompile_(ivl_expr_parm(expr, idx), t, mode) != 0;
		  }
		  lazy_puts_(t, ")");
	    }
	    return ok ? 100 : 0;
	  }
	  default:
	    return 0;
      }
}

static unsigned lazy_expr_count_ = 0;

/* Emit one .vpi_expr record (and the evaluation code it names) for each
   operation node of EXPR, and return the argument text: the root record's
   label, or a leaf's ordinary VPI argument. Returns nil when EXPR has a
   shape the records cannot describe; the caller then evaluates eagerly. */
struct vpi_force_func_label_s {
      uint64_t id;
      struct vpi_force_func_label_s*next;
};

static struct vpi_force_func_label_s*vpi_force_func_labels_ = 0;

/* Compiler-internal system functions are lowered by the ordinary evaluator
   and are not registered VPI calls with a call descriptor to share. */
static int lazy_share_sfunc_(ivl_expr_t expr)
{
      const char*name = ivl_expr_name(expr);
      return name && strncmp(name, "$ivl_", 5) != 0;
}

static char* vpi_sfunc_label_(ivl_expr_t expr, char*buf, size_t len)
{
      snprintf(buf, len, "VF_%" PRIu64,
               (uint64_t)ivl_expr_sfunc_source_id(expr));
      return buf;
}

static int vpi_force_func_label_exists_(ivl_expr_t expr)
{
      struct vpi_force_func_label_s*cur;
      uint64_t id = (uint64_t)ivl_expr_sfunc_source_id(expr);
      for (cur = vpi_force_func_labels_; cur; cur = cur->next)
            if (cur->id == id)
                  return 1;
      return 0;
}

static void vpi_force_func_label_note_(ivl_expr_t expr)
{
      struct vpi_force_func_label_s*node = malloc(sizeof *node);
      node->id = (uint64_t)ivl_expr_sfunc_source_id(expr);
      node->next = vpi_force_func_labels_;
      vpi_force_func_labels_ = node;
}

/* Emit a VPI expression and its value thunk. Alias operands supply their
   source relationships separately from the flattened value expression. */
static char* draw_lazy_expr_record_(ivl_expr_t expr, ivl_expr_t eval_expr,
                                    int type, int op_type, unsigned width,
                                    char kind, const char*text, size_t len,
                                    unsigned nops, char*const*ops, int alias)
{
      char buffer[64];
      unsigned label = lazy_expr_count_++, idx;
      unsigned thunk = local_count++, skip = local_count++;
      fprintf(vvp_out, "XE_%u %s %d, %d, %u, \"%c\", T_%u.%u, \"",
              label, alias ? ".vpi_alias_expr" : ".vpi_expr",
              type, op_type, width, kind,
              thread_count, thunk);
      for (idx = 0; idx < len; idx += 1) {
            if (text[idx] == '"' || text[idx] == '\\')
                  fputc('\\', vvp_out);
            fputc(text[idx], vvp_out);
      }
      fprintf(vvp_out, "\"");
      for (idx = 0; idx < nops; idx += 1)
            fprintf(vvp_out, ", %s", ops[idx]);
      fprintf(vvp_out, ";\n");
      fprintf(vvp_out, "    %%jmp T_%u.%u;\n", thread_count, skip);
      fprintf(vvp_out, "T_%u.%u ;\n", thread_count, thunk);
      switch (kind) {
          case 'r':
            if (eval_expr) draw_eval_real(eval_expr);
            else fprintf(vvp_out, "    %%pushi/real 0, 0;\n");
            break;
          case 'S':
            if (eval_expr) draw_eval_string(eval_expr);
            else fprintf(vvp_out, "    %%pushi/str \"\";\n");
            break;
          case 'o':
            if (eval_expr) draw_eval_object(eval_expr);
            else fprintf(vvp_out, "    %%null;\n");
            break;
          default:
            if (eval_expr) draw_eval_vec4(eval_expr);
            else fprintf(vvp_out, "    %%pushi/vec4 0, 0, %u;\n",
                         width ? width : 1);
            break;
      }
      fprintf(vvp_out, "    %%end;\n");
      fprintf(vvp_out, "T_%u.%u ;\n", thread_count, skip);
      snprintf(buffer, sizeof buffer, "XE_%u", label);
      return strdup(buffer);
}

static int is_inferred_expr_(ivl_expr_t expr);

static char* draw_lazy_expr_mode_(ivl_expr_t expr, enum lazy_expr_mode_ mode)
{
      ivl_expr_t node = lazy_strip_pad_(expr);
      struct lazy_text_ text = {0, 0, 0};
      ivl_expr_type_t node_type = ivl_expr_type(node);
      int declaration = mode == LAZY_DECLARATION;
      int formal = mode == LAZY_FORMAL;
      int argument = mode == LAZY_ARGUMENT || mode == LAZY_FORCE_RHS || formal;
      if (declaration && node_type == IVL_EX_NULL)
	    return strdup("null");
	/* A pure variable reference is already an expression handle, even
	   for a class or container argument. */
      if (declaration && node_type == IVL_EX_SIGNAL && node == expr
	  && !ivl_expr_oper1(node) && !ivl_signal_dimensions(ivl_expr_signal(node))) {
	    char buffer[64];
	    snprintf(buffer, sizeof buffer, "v%p_0", ivl_expr_signal(node));
	    return strdup(buffer);
      }
	/* Whole unpacked-array operands are ordinary array handles, not values
	   that need an expression thunk. Use the .array label directly. */
	if (node_type == IVL_EX_ARRAY) {
	      char buffer[64];
	      snprintf(buffer, sizeof buffer, "v%p", ivl_expr_signal(node));
	      return strdup(buffer);
	}
      char kind = lazy_value_kind_(expr);
      unsigned record_width = ivl_expr_width(expr);
      if (node_type == IVL_EX_ARRAY_PATTERN) {
	    ivl_type_t ptype = ivl_expr_net_type(node);
	    long pwidth = ptype ? (long)ivl_type_packed_width(ptype) : 0;
	    if (ptype && ivl_type_is_packed_vector(ptype)) {
		  kind = ivl_type_signed(ptype) ? 's' : 'u';
		  if (pwidth > 0) record_width = (unsigned)pwidth;
	    } else {
		  kind = 'o';
		  if (pwidth > 0) record_width = (unsigned)pwidth;
	    }
      }
      if ((mode == LAZY_WAIT || (mode == LAZY_OPERAND
				   && node_type != IVL_EX_ARRAY_PATTERN))
	  && (ivl_expr_value(expr) == IVL_VT_CLASS
	      || ivl_expr_value(expr) == IVL_VT_DARRAY
	      || ivl_expr_value(expr) == IVL_VT_QUEUE))
	    kind = 'o';
      if (mode == LAZY_OPERAND && node_type != IVL_EX_ARRAY_PATTERN
	  && !kind && ivl_expr_value(expr) == IVL_VT_NO_TYPE)
	    kind = 'o';
      if (declaration && (ivl_expr_value(expr) == IVL_VT_CLASS
			  || ivl_expr_value(expr) == IVL_VT_DARRAY
			  || ivl_expr_value(expr) == IVL_VT_QUEUE))
	    kind = 'o';
      unsigned op_cap = (node_type == IVL_EX_CONCAT
			 || node_type == IVL_EX_ARRAY_PATTERN)
			? ivl_expr_parms(node) + 1 : 64;
      char**ops = calloc(op_cap, sizeof(char*));
      unsigned nops = 0, idx;
      int type = LAZY_vpiOperation, op_type = 0;
      char buffer[64];

	/* A system function in a force RHS or assignment operand reuses one
	 * call site per elaborated source occurrence. Its metadata node is the
	 * real call handle, resolved by the published label. */
      if ((mode == LAZY_FORCE_RHS || mode == LAZY_OPERAND)
	  && node_type == IVL_EX_SFUNC && kind && lazy_share_sfunc_(node)) {
	    if (mode == LAZY_OPERAND && !vpi_force_func_label_exists_(node)) {
		  if (kind == 'r') draw_vpi_rfunc_call(node);
		  else if (kind == 'S') draw_vpi_sfunc_call(node);
		  else draw_vpi_func_call(node);
	    }
	    if (vpi_force_func_label_exists_(node)) {
		  free(text.buf);
		  free(ops);
		  vpi_sfunc_label_(node, buffer, sizeof buffer);
		  return strdup(buffer);
	    }
      }

      int described = kind && lazy_decompile_(expr, &text, mode);
      if (!kind || (!described && !declaration)) {
	    free(text.buf);
	    free(ops);
	    return 0;
      }
	/* Leaves keep their ordinary argument handles. */
      buffer[0] = 0;
      if (node_type == IVL_EX_SIGNAL
	  && ivl_signal_dimensions(ivl_expr_signal(node)) == 0)
	    snprintf(buffer, sizeof buffer, "v%p_0", ivl_expr_signal(node));
      if (node_type == IVL_EX_SIGNAL && ivl_expr_oper1(node)) {
	    long word;
	    if (lazy_array_word_(node, &word))
		  snprintf(buffer, sizeof buffer, "&A<v%p, %ld>",
			   ivl_expr_signal(node), word);
	    else {
		  char*arg = lazy_signal_arg_(node, mode);
		  if (arg) {
			free(text.buf);
			free(ops);
			return arg;
		  }
	    }
      }
      if (node_type == IVL_EX_NUMBER && ivl_expr_parameter(node))
	    snprintf(buffer, sizeof buffer, "P_%p", ivl_expr_parameter(node));
      if (node_type == IVL_EX_NUMBER && !ivl_expr_parameter(node)
	  && (!argument || formal || ivl_expr_width(node) < sizeof buffer - 8)) {
	    unsigned bit, wid = ivl_expr_width(node);
	    const char*bits = ivl_expr_bits(node);
	    size_t len = (size_t)wid + 16;
	    char*literal = malloc(len);
	    char*dp = literal + snprintf(literal, len, "%u'%sb", wid,
					 ivl_expr_signed(node) ? "s" : "");
	    for (bit = wid; bit > 0; bit -= 1) *dp++ = bits[bit-1];
	    *dp = 0;
	    free(text.buf);
	    free(ops);
	    return literal;
      }
      if (buffer[0]) {
	    free(text.buf);
	    free(ops);
	    return strdup(buffer);
      }
      switch (node_type) {
	  case IVL_EX_REALNUM:
	    if (!argument) {
		  ivl_parameter_t par = ivl_expr_parameter(node);
		  free(text.buf);
		  free(ops);
		  if (par) {
			snprintf(buffer, sizeof buffer, "P_%p", par);
			return strdup(buffer);
		  }
		  return draw_Cr_to_string(ivl_expr_dvalue(node));
	    }
	    type = 7; /* vpiConstant */
	    break;
	  case IVL_EX_STRING: {
	    if (!argument && ivl_expr_parameter(node)) {
		  snprintf(buffer, sizeof buffer, "P_%p", ivl_expr_parameter(node));
		  free(text.buf);
		  free(ops);
		  return strdup(buffer);
	    }
	    size_t len = strlen(ivl_expr_string(node)) + 3;
	    char*str = malloc(len);
	    snprintf(str, len, "\"%s\"", ivl_expr_string(node));
	    free(text.buf);
	    free(ops);
	    return str;
	  }
	  case IVL_EX_BINARY: {
	    const struct lazy_op_*op = lazy_find_op_(lazy_binary_ops_, ivl_expr_opcode(node));
	    if (op)
		  op_type = op->vpi_op;
	    ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper1(node), mode);
	    ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper2(node), mode);
	    break;
	  }
	  case IVL_EX_UNARY: {
	    const struct lazy_op_*op = lazy_find_op_(lazy_unary_ops_, ivl_expr_opcode(node));
	    if (op)
		  op_type = op->vpi_op;
	    ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper1(node), mode);
	    break;
	  }
	  case IVL_EX_TERNARY:
	    op_type = 32; /* vpiConditionOp */
	    ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper1(node), mode);
	    ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper2(node), mode);
	    ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper3(node), mode);
	    break;
	  case IVL_EX_CONCAT:
	    op_type = ivl_expr_repeat(node) != 1 ? 34 : 33;
	    if (op_type == 34) {
		  unsigned bit, rep = ivl_expr_repeat(node);
		  char*dp = buffer + snprintf(buffer, sizeof buffer, "32'sb");
		  for (bit = 32; bit > 0; bit -= 1)
			*dp++ = (rep >> (bit - 1)) & 1 ? '1' : '0';
		  *dp = 0;
		  ops[nops++] = strdup(buffer);
		  buffer[0] = 0;
	    }
	    for (idx = 0; idx < ivl_expr_parms(node); idx += 1)
		  ops[nops++] = draw_lazy_expr_mode_(ivl_expr_parm(node, idx), mode);
	    break;
	  case IVL_EX_ARRAY_PATTERN:
	    type = LAZY_vpiOperation;
	    op_type = LAZY_vpiAssignmentPatternOp;
	    for (idx = 0; idx < ivl_expr_parms(node); idx += 1) {
		  unsigned pidx = ivl_expr_array_pattern_order(node, idx);
		  ops[nops++] = draw_lazy_expr_mode_(ivl_expr_parm(node, pidx),
						      LAZY_ARGUMENT);
	    }
	    break;
	  case IVL_EX_PROPERTY: {
	    ivl_expr_t base = ivl_expr_oper2(node);
	    ivl_expr_t index = ivl_expr_oper1(node);
	    ivl_signal_t root = ivl_expr_signal(node);
	    enum lazy_expr_mode_ base_mode = mode == LAZY_OPERAND
		  ? LAZY_OPERAND : LAZY_ARGUMENT;
	    type = LAZY_vpiMember;
	    if (base) {
		  ops[nops++] = draw_lazy_expr_mode_(base, base_mode);
	    } else if (root && ivl_signal_dimensions(root) == 0) {
		  snprintf(buffer, sizeof buffer, "v%p_0", root);
		  ops[nops++] = strdup(buffer);
	    }
	    if (index)
		  ops[nops++] = draw_lazy_expr_mode_(index, LAZY_ARGUMENT);
	    break;
	  }
	  case IVL_EX_UFUNC: {
	    type = LAZY_vpiFuncCall;
	    if (lazy_call_method_(node)) op_type = 1;
	    for (idx = 0; idx < ivl_expr_parms(node); idx += 1)
		  ops[nops++] = draw_lazy_expr_mode_(ivl_expr_parm(node, idx), mode);
	    break;
	  }
	  case IVL_EX_SFUNC: {
	    const char*name = ivl_expr_name(node);
	    type = LAZY_vpiSysFuncCall;
	    if (name && (strcmp(name, "$ivl_event_method$triggered") == 0
			|| strcmp(name, "$ivl_event_method$handle_triggered") == 0
			|| strcmp(name, "$ivl_class_event_method$triggered") == 0
			|| strcmp(name, "$ivl_event_method$triggered_arr") == 0)) {
		  type = LAZY_vpiMember;
		  break;
	    }
	    if (lazy_method_suffix_(name)) op_type = 1;
	    for (idx = 0; idx < ivl_expr_parms(node); idx += 1)
		  ops[nops++] = draw_lazy_expr_mode_(ivl_expr_parm(node, idx), mode);
	    break;
	  }
	  case IVL_EX_SELECT: {
	    ivl_expr_t src = ivl_expr_select_source(node);
	    if (ivl_expr_explicit_cast(node)) {
		  ivl_type_t cast_type = ivl_expr_net_type(node);
		  type = LAZY_vpiOperation;
		  op_type = LAZY_vpiCastOp;
		  ops[nops++] = draw_lazy_expr_mode_(ivl_expr_oper1(node), mode);
		  if (cast_type) {
		long cwidth = (long)ivl_type_packed_width(cast_type);
		if (cwidth > 0) {
			  record_width = (unsigned)cwidth;
			  kind = ivl_type_signed(cast_type) ? 's' : 'u';
		}
		if (note_cast_expr_vartype(cast_type,
					 cwidth > 0 ? (unsigned)cwidth : ivl_expr_width(node))) {
			snprintf(buffer, sizeof buffer, "PT_%p", cast_type);
			ops[nops++] = strdup(buffer);
		}
	  }
		  break;
	    }
	    if (src) {
		  unsigned char sk = ivl_expr_select_source_kind(node);
		  ops[nops++] = lazy_signal_arg_(ivl_expr_oper1(node), mode);
		  buffer[0] = 0;
		  ops[nops++] = draw_lazy_expr_mode_(src, mode);
		  if (sk == 2) {
			type = LAZY_vpiIndexedPartSelect;
			op_type = ivl_expr_sel_type(node) == IVL_SEL_IDX_DOWN
			      ? 2 /* vpiNegIndexed */ : 1 /* vpiPosIndexed */;
			ops[nops++] = lazy_int_const_(ivl_expr_width(node));
		  } else {
			type = LAZY_vpiBitSelect;
		  }
		  break;
	    }
	    {
	      ivl_expr_t cbase, ckey;
	      if (lazy_container_select_(node, &cbase, &ckey)) {
		type = 30; /* vpiMemoryWord */
		ops[nops++] = draw_lazy_expr_mode_(cbase, mode);
		ops[nops++] = draw_lazy_expr_mode_(ckey, LAZY_ARGUMENT);
		break;
	      }
	    }
	    struct lazy_packed_select_ psel;
	    unsigned wid = ivl_expr_width(node);
	    if (lazy_packed_select_(node, &psel)) {
		  char*base_arg = lazy_signal_arg_(ivl_expr_oper1(node), mode);
		  if (base_arg && psel.inside_row) {
			type = wid == 1 ? LAZY_vpiBitSelect : LAZY_vpiPartSelect;
			ops[nops++] = base_arg;
			if (wid == 1) {
			      ops[nops++] = lazy_int_const_(psel.left);
			} else {
			      ops[nops++] = lazy_int_const_(psel.left);
			      ops[nops++] = lazy_int_const_(psel.right);
			}
			for (unsigned i = 0; i < psel.nindices; i += 1)
			      ops[nops++] = lazy_int_const_(psel.indices[i]);
			break;
		  }
		  if (base_arg) {
			struct lazy_text_ b = {0, 0, 0}, ct = {0, 0, 0};
			char kind_inner = lazy_value_kind_(ivl_expr_oper1(node));
			if (kind_inner
			    && lazy_decompile_(ivl_expr_oper1(node), &b, mode)
			    && b.buf) {
			      char*inner_ops[1] = { base_arg };
			      char*concat_label;
			      lazy_puts_(&ct, "{");
			      lazy_puts_(&ct, b.buf);
			      lazy_puts_(&ct, "}");
			      concat_label = draw_lazy_expr_record_(
				ivl_expr_oper1(node), ivl_expr_oper1(node),
				LAZY_vpiOperation, 33,
				(unsigned)ivl_signal_width(psel.sig), kind_inner,
				ct.buf, ct.len, 1, inner_ops, 0);
			      free(b.buf);
			      free(ct.buf);
			      if (concat_label) {
				type = wid == 1 ? LAZY_vpiBitSelect : LAZY_vpiPartSelect;
				ops[nops++] = concat_label;
				if (wid == 1) {
				      ops[nops++] = lazy_int_const_(psel.left);
				} else {
				      ops[nops++] = lazy_int_const_(psel.left);
				      ops[nops++] = lazy_int_const_(psel.right);
				}
				free(base_arg);
				break;
			      }
			} else {
			      free(b.buf);
			      free(ct.buf);
			}
			free(base_arg);
		  }
	    }
	    struct lazy_select_ sel;
	    if (!lazy_select_(node, mode, &sel)) {
		  struct lazy_expr_select_ esel;
		  if (lazy_expr_select_(node, &esel)) {
			type = LAZY_vpiPartSelect;
			op_type = 0;
			ops[nops++] = draw_lazy_expr_mode_(esel.base, mode);
			ops[nops++] = lazy_int_const_(esel.left);
			ops[nops++] = lazy_int_const_(esel.right);
			break;
		  }
		  type = wid == 1 ? LAZY_vpiBitSelect
			: LAZY_vpiIndexedPartSelect;
		  break;
	    }
	    ivl_signal_t sig = ivl_expr_signal(sel.base);
	    type = wid == 1 ? LAZY_vpiBitSelect : LAZY_vpiPartSelect;
	    if (ivl_signal_dimensions(sig))
		  note_array_signal_use(sig);
	    ops[nops++] = lazy_signal_arg_(sel.base, mode);
	    if (wid != 1) ops[nops++] = lazy_int_const_(sel.left);
	    ops[nops++] = lazy_int_const_(sel.right);
	    break;
	  }
	  default:
	    break;
      }
	/* An operand that cannot be described leaves the node opaque. */
      for (idx = 0; idx < nops; idx += 1)
	    if (!ops[idx]) {
		  for (idx = 0; idx < nops; idx += 1) free(ops[idx]);
		  nops = 0;
		  break;
	    }

      ivl_expr_t thunk_expr = is_inferred_expr_(expr) ? 0 : expr;
      char*result = draw_lazy_expr_record_(expr, thunk_expr, type, op_type,
                                            record_width, kind,
                                            text.buf, described ? text.len : 0,
                                            nops, ops, 0);
      for (idx = 0; idx < nops; idx += 1) free(ops[idx]);
      free(ops);
      free(text.buf);
      return result;
}

static char* draw_lazy_expr_(ivl_expr_t expr)
{
      return draw_lazy_expr_mode_(expr, LAZY_ARGUMENT);
}

/* Strict formal-default emission: keep every literal exact at any width,
   including signed four-state values, and preserve source operations. */
static int is_inferred_expr_(ivl_expr_t expr)
{
      if (!expr || ivl_expr_type(expr) != IVL_EX_SFUNC) return 0;
      const char*name = ivl_expr_name(expr);
      return name && strncmp(name, "$inferred_", 10) == 0;
}

static char* draw_formal_expr_(ivl_expr_t expr)
{
      return draw_lazy_expr_mode_(expr, LAZY_FORMAL);
}

char* draw_vpi_lazy_expr(ivl_expr_t expr)
{
      return draw_lazy_expr_(expr);
}

static int expect_label_safe_(const char*s)
{
      if (!s || !*s) return 0;
      unsigned char c = (unsigned char)s[0];
      return c == '$' || c == '_' || c == '.' || c == '\\'
	    || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* #3902: the property-expression relation takes one handle label.  A
   literal has no label of its own, so wrap it in a vpiConstant record. */
char* draw_vpi_expect_property_expr(ivl_expr_t expr)
{
      char*label = draw_vpi_lazy_expr(expr);
      if (expect_label_safe_(label)) return label;
      struct lazy_text_ text = {0, 0, 0};
      if (!lazy_decompile_(expr, &text, LAZY_ARGUMENT)) {
	    free(text.buf);
	    text.buf = label ? strdup(label) : strdup("");
	    text.len = strlen(text.buf);
      }
      char kind = lazy_value_kind_(expr);
      if (!kind) kind = 'u';
      char*result = draw_lazy_expr_record_(expr, expr, 7, 0,
					    ivl_expr_width(expr), kind,
					    text.buf, text.len, 0, 0, 0);
      free(text.buf);
      free(label);
      return result;
}

/* A clocking declaration mapping may be a direct signal reference or an
   expression handle. Literals have no label of their own, so give them a
   vpiConstant record; callers always receive a handle label. */
char* draw_vpi_clocking_io_expr(ivl_expr_t expr)
{
      char*label = draw_lazy_expr_mode_(expr, LAZY_DECLARATION);
      if (expect_label_safe_(label)) return label;
      struct lazy_text_ text = {0, 0, 0};
      if (!lazy_decompile_(expr, &text, LAZY_DECLARATION)) {
	    free(text.buf);
	    text.buf = label ? strdup(label) : strdup("");
	    text.len = strlen(text.buf);
      }
      char kind = lazy_value_kind_(expr);
      if (!kind) kind = 'u';
      char*result = draw_lazy_expr_record_(expr, expr, 7, 0,
					    ivl_expr_width(expr), kind,
					    text.buf, text.len, 0, 0, 0);
      free(text.buf);
      free(label);
      return result;
}

/* The decompiled source text of an event operand, for the synthetic
   operation records below. */
static char* event_operand_text_(ivl_expr_t expr)
{
      struct lazy_text_ text = {0, 0, 0};
      if (!expr || !lazy_decompile_(expr, &text, LAZY_ARGUMENT)) {
	    free(text.buf);
	    return strdup("expr");
      }
      return text.buf;
}

static char* draw_event_op_(ivl_expr_t meta_expr, ivl_expr_t eval_expr,
			    int op_type, const char*text,
			    unsigned nops, char*const*ops)
{
      if (is_inferred_expr_(eval_expr)) eval_expr = 0;
      char kind = eval_expr ? lazy_value_kind_(eval_expr) : 0;
      if (kind != 'r' && kind != 's' && kind != 'o') kind = 'v';
      return draw_lazy_expr_record_(meta_expr, eval_expr, vpiOperation,
				    op_type, 1, kind, text ? text : "",
				    text ? strlen(text) : 0, nops, ops, 0);
}

static char* event_edge_text_(ivl_expr_t expr, const char*opname)
{
      char*optext = event_operand_text_(expr);
      size_t len = strlen(opname) + strlen(optext) + 2;
      char*text = malloc(len);
      snprintf(text, len, "%s %s", opname, optext);
      free(optext);
      return text;
}

static char* draw_event_edge_op_(ivl_expr_t expr, int op_type,
				 const char*opname, const char*operand)
{
      char*text = event_edge_text_(expr, opname);
      char*ops[1];
      ops[0] = (char*)operand;
      char*result = draw_event_op_(expr, expr, op_type, text, 1, ops);
      free(text);
      return result;
}

static char* event_join_text_(const char*op, unsigned count,
			      char*const*texts, const unsigned char*wrap)
{
      struct lazy_text_ t = {0, 0, 0};
      for (unsigned idx = 0 ; idx < count ; idx += 1) {
	    if (idx) {
		  lazy_puts_(&t, " ");
		  lazy_puts_(&t, op);
		  lazy_puts_(&t, " ");
	    }
	    if (wrap && wrap[idx]) lazy_puts_(&t, "(");
	    lazy_puts_(&t, texts[idx]);
	    if (wrap && wrap[idx]) lazy_puts_(&t, ")");
      }
      return t.buf ? t.buf : strdup("");
}

static char* event_iff_text_(const char*term, const char*guard, int wrap_term)
{
      struct lazy_text_ t = {0, 0, 0};
      if (wrap_term) lazy_puts_(&t, "(");
      lazy_puts_(&t, term);
      lazy_puts_(&t, " iff ");
      lazy_puts_(&t, guard);
      if (wrap_term) lazy_puts_(&t, ")");
      return t.buf ? t.buf : strdup("");
}

/* Emit the complete VPI condition graph of clocking block CB_IDX in SCOPE.
   Terms are kept in source order; explicit edge is the union of posedge and
   negedge, guards wrap their own term, and alternatives are an event-or.
   Returns the condition handle label, or nil when a term cannot be
   described. Ordinary expressions go through draw_vpi_lazy_expr; named
   events keep the E_<event> label path. */
char* draw_vpi_clocking_event(ivl_scope_t scope, unsigned cb_idx)
{
      unsigned count = ivl_scope_clocking_decl_event_count(scope, cb_idx);
      if (count == 0) return 0;
      char**terms = calloc(count, sizeof *terms);
      char**texts = calloc(count, sizeof *texts);
      unsigned char*iff_terms = calloc(count, sizeof *iff_terms);
      ivl_expr_t*evals = calloc(count, sizeof *evals);
      unsigned idx;
      char*result = 0;
      for (idx = 0 ; idx < count ; idx += 1) {
	    int edge = ivl_scope_clocking_decl_event_edge(scope, cb_idx, idx);
	    int named = ivl_scope_clocking_decl_event_named(scope, cb_idx, idx);
	    ivl_expr_t expr =
		  ivl_scope_clocking_decl_event_expr(scope, cb_idx, idx);
	    ivl_expr_t guard =
		  ivl_scope_clocking_decl_event_guard(scope, cb_idx, idx);
	    char*term = 0;
	    char*term_text = 0;
	    ivl_expr_t eval = 0;
	    if (named) {
		  if (!expr || ivl_expr_type(expr) != IVL_EX_EVENT) goto cleanup;
		  char buffer[64];
		  snprintf(buffer, sizeof buffer, "E_%p", ivl_expr_event(expr));
		  term = strdup(buffer);
		  ivl_event_t ev = ivl_expr_event(expr);
		  const char*name = ev ? ivl_event_basename(ev) : 0;
		  term_text = strdup(name && *name ? name : "event");
	    } else {
		  if (!expr) goto cleanup;
		  char*operand = draw_vpi_lazy_expr(expr);
		  if (!operand) goto cleanup;
		  char*operand_text = event_operand_text_(expr);
		  if (edge == 1 || edge == 2) {
			const char*opname = edge == 1 ? "posedge" : "negedge";
			term = draw_event_edge_op_(expr,
			      edge == 1 ? vpiPosedgeOp : vpiNegedgeOp,
			      opname, operand);
			if (term) {
			      eval = expr;
			      term_text = event_edge_text_(expr, opname);
			}
		  } else if (edge == 3) {
			char*pos = draw_event_edge_op_(expr, vpiPosedgeOp,
						       "posedge", operand);
			char*neg = draw_event_edge_op_(expr, vpiNegedgeOp,
						       "negedge", operand);
			if (pos && neg) {
			      char*ops[2] = {pos, neg};
			      char*postext = event_edge_text_(expr, "posedge");
			      char*negtext = event_edge_text_(expr, "negedge");
			      char*childtexts[2] = {postext, negtext};
			      char*uniontext = event_join_text_("or", 2,
							childtexts, 0);
			      term = draw_event_op_(expr, expr, vpiEventOrOp,
						    uniontext, 2, ops);
			      if (term) {
				    eval = expr;
				    term_text = uniontext;
				    uniontext = 0;
			      }
			      free(uniontext);
			      free(postext);
			      free(negtext);
			}
			free(pos);
			free(neg);
		  } else {
			term = operand;
			operand = 0;
			eval = expr;
			term_text = operand_text;
			operand_text = 0;
		  }
		  free(operand_text);
		  free(operand);
		  if (!term) {
			free(term_text);
			goto cleanup;
		  }
	    }
	    if (guard) {
		  char*gh = draw_vpi_lazy_expr(guard);
		  if (!gh) {
			free(term_text);
			free(term);
			goto cleanup;
		  }
		  char*guard_text = event_operand_text_(guard);
		  int wrap_term = strstr(term_text, " or ") != 0;
		  char*wrapped_text = event_iff_text_(term_text, guard_text,
						      wrap_term);
		  ivl_expr_t meta = named ? guard : expr;
		  ivl_expr_t gev = guard;
		  char*ops[2] = {term, gh};
		  char*wrapped = draw_event_op_(meta, gev, vpiIffOp,
						wrapped_text, 2, ops);
		  free(term);
		  free(gh);
		  free(term_text);
		  free(guard_text);
		  if (!wrapped) {
			free(wrapped_text);
			goto cleanup;
		  }
		  term = wrapped;
		  term_text = wrapped_text;
		  eval = gev;
		  iff_terms[idx] = 1;
	    }
	    terms[idx] = term;
	    texts[idx] = term_text;
	    evals[idx] = eval;
      }
      if (count == 1) {
	    result = terms[0];
	    terms[0] = 0;
      } else {
	    ivl_expr_t eval = 0;
	    for (idx = 0 ; idx < count ; idx += 1)
		  if (evals[idx]) {
			eval = evals[idx];
			break;
		  }
	    char*ortext = event_join_text_("or", count, texts, iff_terms);
	    result = draw_event_op_(eval, eval, vpiEventOrOp,
				    ortext, count, terms);
	    free(ortext);
	    if (result) {
		  for (idx = 0 ; idx < count ; idx += 1) {
			free(terms[idx]);
			terms[idx] = 0;
		  }
	    }
      }
cleanup:
      for (idx = 0 ; idx < count ; idx += 1) {
	    free(terms[idx]);
	    free(texts[idx]);
      }
      free(terms);
      free(texts);
      free(iff_terms);
      free(evals);
      return result;
}

/* #3902: emit the VPI clocking-event graph of a plain clocked Boolean
   expect property. Terms keep their source order and polarity; an iff
   guard wraps its own term; alternatives are an event-or. */
char* draw_vpi_expect_clock(ivl_statement_t stmt)
{
      unsigned count = ivl_stmt_expect_spec_clock_count(stmt);
      if (count == 0) return 0;
      char**terms = calloc(count, sizeof *terms);
      char**texts = calloc(count, sizeof *texts);
      unsigned char*iff_terms = calloc(count, sizeof *iff_terms);
      ivl_expr_t*evals = calloc(count, sizeof *evals);
      unsigned idx;
      char*result = 0;
      for (idx = 0 ; idx < count ; idx += 1) {
	    int edge = ivl_stmt_expect_spec_clock_edge(stmt, idx);
	    ivl_expr_t expr = ivl_stmt_expect_spec_clock_expr(stmt, idx);
	    ivl_expr_t guard = ivl_stmt_expect_spec_clock_guard(stmt, idx);
	    char*term = 0;
	    char*term_text = 0;
	    ivl_expr_t eval = 0;
	    if (!expr) goto cleanup;
	    char*operand = edge == 0 ? draw_vpi_expect_property_expr(expr)
				     : draw_vpi_lazy_expr(expr);
	    if (!operand) goto cleanup;
	    char*operand_text = event_operand_text_(expr);
	    if (edge == 1 || edge == 2) {
		  const char*opname = edge == 1 ? "posedge" : "negedge";
		  term = draw_event_edge_op_(expr,
			edge == 1 ? vpiPosedgeOp : vpiNegedgeOp,
			opname, operand);
		  if (term) {
			eval = expr;
			term_text = event_edge_text_(expr, opname);
		  }
	    } else if (edge == 3) {
		  char*pos = draw_event_edge_op_(expr, vpiPosedgeOp,
						 "posedge", operand);
		  char*neg = draw_event_edge_op_(expr, vpiNegedgeOp,
						 "negedge", operand);
		  if (pos && neg) {
			char*ops[2] = {pos, neg};
			char*postext = event_edge_text_(expr, "posedge");
			char*negtext = event_edge_text_(expr, "negedge");
			char*childtexts[2] = {postext, negtext};
			char*uniontext = event_join_text_("or", 2,
							  childtexts, 0);
			term = draw_event_op_(expr, expr, vpiEventOrOp,
					      uniontext, 2, ops);
			if (term) {
			      eval = expr;
			      term_text = uniontext;
			      uniontext = 0;
			}
			free(uniontext);
			free(postext);
			free(negtext);
		  }
		  free(pos);
		  free(neg);
	    } else {
		  term = operand;
		  operand = 0;
		  eval = expr;
		  term_text = operand_text;
		  operand_text = 0;
	    }
	    free(operand_text);
	    free(operand);
	    if (!term) {
		  free(term_text);
		  goto cleanup;
	    }
	    if (guard) {
		  char*gh = draw_vpi_lazy_expr(guard);
		  if (!gh) {
			free(term_text);
			free(term);
			goto cleanup;
		  }
		  char*guard_text = event_operand_text_(guard);
		  int wrap_term = strstr(term_text, " or ") != 0;
		  char*wrapped_text = event_iff_text_(term_text, guard_text,
						      wrap_term);
		  char*ops[2] = {term, gh};
		  char*wrapped = draw_event_op_(expr, guard, vpiIffOp,
						wrapped_text, 2, ops);
		  free(term);
		  free(gh);
		  free(term_text);
		  free(guard_text);
		  if (!wrapped) {
			free(wrapped_text);
			goto cleanup;
		  }
		  term = wrapped;
		  term_text = wrapped_text;
		  eval = guard;
		  iff_terms[idx] = 1;
	    }
	    terms[idx] = term;
	    texts[idx] = term_text;
	    evals[idx] = eval;
      }
      if (count == 1) {
	    result = terms[0];
	    terms[0] = 0;
      } else {
	    ivl_expr_t eval = 0;
	    for (idx = 0 ; idx < count ; idx += 1)
		  if (evals[idx]) {
			eval = evals[idx];
			break;
		  }
	    char*ortext = event_join_text_("or", count, texts, iff_terms);
	    result = draw_event_op_(eval, eval, vpiEventOrOp,
				    ortext, count, terms);
	    free(ortext);
	    if (result) {
		  for (idx = 0 ; idx < count ; idx += 1) {
			free(terms[idx]);
			terms[idx] = 0;
		  }
	    }
      }
cleanup:
      for (idx = 0 ; idx < count ; idx += 1) {
	    free(terms[idx]);
	    free(texts[idx]);
      }
      free(terms);
      free(texts);
      free(iff_terms);
      free(evals);
      return result;
}

/* Emit the VPI condition graph of an event-expression formal default.
   PROPERTY selects a property formal declaration; otherwise a sequence
   formal declaration. IS_NAMED is the declaration index within SCOPE. */
static char* draw_vpi_formal_event_(ivl_scope_t scope, int property,
				   unsigned decl_idx, unsigned formal_idx)
{
      unsigned count = property
	    ? ivl_scope_property_decl_formal_event_count(scope, decl_idx,
							 formal_idx)
	    : ivl_scope_sequence_decl_formal_event_count(scope, decl_idx,
							 formal_idx);
      if (count == 0) return 0;
      char**terms = calloc(count, sizeof *terms);
      char**texts = calloc(count, sizeof *texts);
      unsigned char*iff_terms = calloc(count, sizeof *iff_terms);
      ivl_expr_t*evals = calloc(count, sizeof *evals);
      unsigned idx;
      char*result = 0;
      for (idx = 0 ; idx < count ; idx += 1) {
	    int edge = property
		  ? ivl_scope_property_decl_formal_event_edge(scope, decl_idx,
							 formal_idx, idx)
		  : ivl_scope_sequence_decl_formal_event_edge(scope, decl_idx,
							 formal_idx, idx);
	    int named = property
		  ? ivl_scope_property_decl_formal_event_named(scope, decl_idx,
							 formal_idx, idx)
		  : ivl_scope_sequence_decl_formal_event_named(scope, decl_idx,
							 formal_idx, idx);
	    ivl_expr_t expr = property
		  ? ivl_scope_property_decl_formal_event_expr(scope, decl_idx,
							 formal_idx, idx)
		  : ivl_scope_sequence_decl_formal_event_expr(scope, decl_idx,
							 formal_idx, idx);
	    ivl_expr_t guard = property
		  ? ivl_scope_property_decl_formal_event_guard(scope, decl_idx,
							 formal_idx, idx)
		  : ivl_scope_sequence_decl_formal_event_guard(scope, decl_idx,
							 formal_idx, idx);
	    char*term = 0;
	    char*term_text = 0;
	    ivl_expr_t eval = 0;
	    if (named) {
		  if (!expr || ivl_expr_type(expr) != IVL_EX_EVENT) goto cleanup;
		  char buffer[64];
		  snprintf(buffer, sizeof buffer, "E_%p", ivl_expr_event(expr));
		  term = strdup(buffer);
		  ivl_event_t ev = ivl_expr_event(expr);
		  const char*name = ev ? ivl_event_basename(ev) : 0;
		  term_text = strdup(name && *name ? name : "event");
	    } else {
		  if (!expr) goto cleanup;
		  char*operand = draw_vpi_lazy_expr(expr);
		  if (!operand) goto cleanup;
		  char*operand_text = event_operand_text_(expr);
		  if (edge == 1 || edge == 2) {
			const char*opname = edge == 1 ? "posedge" : "negedge";
			term = draw_event_edge_op_(expr,
			      edge == 1 ? vpiPosedgeOp : vpiNegedgeOp,
			      opname, operand);
			if (term) {
			      eval = expr;
			      term_text = event_edge_text_(expr, opname);
			}
		  } else if (edge == 3) {
			char*pos = draw_event_edge_op_(expr, vpiPosedgeOp,
						       "posedge", operand);
			char*neg = draw_event_edge_op_(expr, vpiNegedgeOp,
						       "negedge", operand);
			if (pos && neg) {
			      char*ops[2] = {pos, neg};
			      char*postext = event_edge_text_(expr, "posedge");
			      char*negtext = event_edge_text_(expr, "negedge");
			      char*childtexts[2] = {postext, negtext};
			      char*uniontext = event_join_text_("or", 2,
							childtexts, 0);
			      term = draw_event_op_(expr, expr, vpiEventOrOp,
						    uniontext, 2, ops);
			      if (term) {
				    eval = expr;
				    term_text = uniontext;
				    uniontext = 0;
			      }
			      free(uniontext);
			      free(postext);
			      free(negtext);
			}
			free(pos);
			free(neg);
		  } else {
			term = operand;
			operand = 0;
			eval = expr;
			term_text = operand_text;
			operand_text = 0;
		  }
		  free(operand_text);
		  free(operand);
		  if (!term) {
			free(term_text);
			goto cleanup;
		  }
	    }
	    if (guard) {
		  char*gh = draw_vpi_lazy_expr(guard);
		  if (!gh) {
			free(term_text);
			free(term);
			goto cleanup;
		  }
		  char*guard_text = event_operand_text_(guard);
		  int wrap_term = strstr(term_text, " or ") != 0;
		  char*wrapped_text = event_iff_text_(term_text, guard_text,
						      wrap_term);
		  ivl_expr_t meta = named ? guard : expr;
		  char*ops[2] = {term, gh};
		  char*wrapped = draw_event_op_(meta, guard, vpiIffOp,
						wrapped_text, 2, ops);
		  free(term);
		  free(gh);
		  free(term_text);
		  free(guard_text);
		  if (!wrapped) {
			free(wrapped_text);
			goto cleanup;
		  }
		  term = wrapped;
		  term_text = wrapped_text;
		  eval = guard;
		  iff_terms[idx] = 1;
	    }
	    terms[idx] = term;
	    texts[idx] = term_text;
	    evals[idx] = eval;
      }
      if (count == 1) {
	    result = terms[0];
	    terms[0] = 0;
      } else {
	    ivl_expr_t eval = 0;
	    for (idx = 0 ; idx < count ; idx += 1)
		  if (evals[idx]) {
			eval = evals[idx];
			break;
		  }
	    char*ortext = event_join_text_("or", count, texts, iff_terms);
	    result = draw_event_op_(eval, eval, vpiEventOrOp,
				    ortext, count, terms);
	    free(ortext);
	    if (result) {
		  for (idx = 0 ; idx < count ; idx += 1) {
			free(terms[idx]);
			terms[idx] = 0;
		  }
	    }
      }
cleanup:
      for (idx = 0 ; idx < count ; idx += 1) {
	    free(terms[idx]);
	    free(texts[idx]);
      }
      free(terms);
      free(texts);
      free(iff_terms);
      free(evals);
      return result;
}

char* draw_vpi_force_rhs(ivl_expr_t expr)
{
      return draw_lazy_expr_mode_(expr, LAZY_FORCE_RHS);
}

/* The functor label whose output is the driver named NAME in SCOPE (a
   logic device or LPM), or nil. An elided BUFZ is represented by its
   input. The runtime resolves this label leniently: a driver that is not
   drawn under it only loses its value-change callbacks. */
static char* contassign_driver_label_(ivl_scope_t scope, const char*name)
{
      char buf[64];
      unsigned idx, pdx;

      if (!name) return 0;
      for (idx = 0; idx < ivl_scope_logs(scope); idx += 1) {
	    ivl_net_logic_t lptr = ivl_scope_log(scope, idx);
	    ivl_nexus_t out;
	    if (strcmp(ivl_logic_basename(lptr), name) != 0) continue;
	    out = ivl_logic_pin(lptr, 0);
	    if (ivl_logic_type(lptr) == IVL_LO_BUFZ)
		  for (pdx = 0; pdx < ivl_nexus_ptrs(out); pdx += 1) {
			ivl_nexus_ptr_t nptr = ivl_nexus_ptr(out, pdx);
			const char*in;
			if (ivl_nexus_ptr_log(nptr) != lptr
			    || ivl_nexus_ptr_pin(nptr) != 0) continue;
			if (!can_elide_bufz(lptr, nptr)) break;
			if (bufz_input_is_var(lptr)) {
			      snprintf(buf, sizeof buf, "S_%p", lptr);
			      return strdup(buf);
			}
			in = draw_net_input(ivl_logic_pin(lptr, 1));
			  /* A literal input never changes. */
			return in[0] == 'C' && strchr(in, '<') ? 0 : strdup(in);
		  }
	    snprintf(buf, sizeof buf, "L_%p", lptr);
	    return strdup(buf);
      }
      for (idx = 0; idx < ivl_scope_lpms(scope); idx += 1) {
	    ivl_lpm_t lpm = ivl_scope_lpm(scope, idx);
	    if (strcmp(ivl_lpm_basename(lpm), name) != 0) continue;
	    snprintf(buf, sizeof buf, "L_%p", lpm);
	    return strdup(buf);
      }
      return 0;
}

static unsigned contassign_count_ = 0;
static unsigned alias_count_ = 0;

/* Pseudo-thread numbers for evaluation code that no thread runs. They
   start far above any real thread, so the real threads keep their labels. */
static unsigned static_thunk_count_ = 1u << 30;

/* Emit a declaration-default expression record outside any thread, using
   a pseudo-thread label so it cannot collide with real process code. */
char* draw_vpi_member_default_expr(ivl_expr_t expr)
{
      unsigned save_local = local_count, save_thread = thread_count;
      char*result;
      thread_count = static_thunk_count_++;
      local_count = 0;
      result = draw_lazy_expr_mode_(expr, LAZY_ARGUMENT);
      local_count = save_local;
      thread_count = save_thread;
      return result;
}

/* Draw a fully described condition before the enclosing thread's entry
   point, using the same labels as the scope-level expression thunks. */
static char* draw_vpi_condition_mode_(ivl_expr_t expr, enum lazy_expr_mode_ mode)
{
      unsigned save_local = local_count, save_thread = thread_count;
      char*text;
      thread_count = static_thunk_count_++;
      local_count = 0;
      text = draw_lazy_expr_mode_(expr, mode);
      local_count = save_local;
      thread_count = save_thread;
      return text;
}

char* draw_vpi_stmt_condition(ivl_expr_t expr)
{
      return draw_vpi_condition_mode_(expr, LAZY_STATEMENT);
}

char* draw_vpi_stmt_operand(ivl_expr_t expr)
{
      return draw_vpi_condition_mode_(expr, LAZY_OPERAND);
}

char* draw_vpi_wait_condition(ivl_expr_t expr)
{
      return draw_vpi_condition_mode_(expr, LAZY_WAIT);
}

/* Emit the VPI objects of SCOPE that describe source expressions: a
   .vpi_contassign record for each continuous assignment (IEEE 1800-2023
   37.47), a .vpi_param_expr record for each parameter whose default is
   not simply its value, and a .vpi_defparam record for each defparam
   (37.28). Their expressions are .vpi_expr handles whose evaluation code
   no thread runs. */
/* A signed 32-bit constant operand. */
static void draw_sconst_(long value)
{
      unsigned bit;
      fprintf(vvp_out, ", 32'sb");
      for (bit = 32; bit > 0; bit -= 1)
	    fputc(((unsigned long)value >> (bit - 1)) & 1 ? '1' : '0', vvp_out);
}

/* An instance array declared in SCOPE (37.11): its name, the number of
   connections, its bounds, its elements in left-to-right order, then its
   connections (none unless all of them can be described). */
static void draw_inst_array_(ivl_scope_t scope, unsigned idx)
{
      long left, right;
      const char*name = ivl_scope_inst_array_name(scope, idx, &left, &right);
      unsigned rank = ivl_scope_inst_array_rank(scope, idx);
      if (rank < 1) rank = 1;
      unsigned nconn = ivl_scope_inst_array_conns(scope, idx);
      unsigned count = ivl_scope_inst_array_count(scope, idx);
      if (rank == 1 && count == 0)
	    count = (unsigned)(left <= right ? right - left : left - right) + 1;
      char** conns = calloc(nconn + 1, sizeof(char*));
      unsigned cdx;

      for (cdx = 0; cdx < nconn; cdx += 1)
	    if (!(conns[cdx] = draw_lazy_expr_(ivl_scope_inst_array_conn(scope, idx, cdx))))
		  break;
      if (cdx < nconn) {
	    for (cdx = 0; cdx < nconn; cdx += 1) free(conns[cdx]);
	    nconn = 0;
      }
      if (rank == 1) {
	    fprintf(vvp_out, " .vpi_inst_array \"%s\", %u", name, nconn);
	    draw_sconst_(left);
	    draw_sconst_(right);
      } else {
	    fprintf(vvp_out, " .vpi_inst_array_rank \"%s\", %u, %u",
		    name, nconn, rank);
	    for (unsigned ridx = 0; ridx < rank; ridx += 1) {
		  long rleft = 0, rright = 0;
		  ivl_scope_inst_array_range(scope, idx, ridx, &rleft, &rright);
		  draw_sconst_(rleft);
		  draw_sconst_(rright);
	    }
      }
      for (cdx = 0; cdx < count; cdx += 1)
	    fprintf(vvp_out, ", S_%p", ivl_scope_inst_array_element(scope, idx, cdx));
      for (cdx = 0; cdx < nconn; cdx += 1) {
	    fprintf(vvp_out, ", %s", conns[cdx]);
	    free(conns[cdx]);
      }
      fprintf(vvp_out, ";\n");
      free(conns);
}

/* Annex M, SystemVerilog operation codes. */
enum { ALIAS_vpiAssignmentPatternOp = 75 };

/* Check that an alias operand can be emitted without leaving an invalid
   .vpi_alias_access or .vpi_alias_expr record behind. */
static int alias_operand_supported_(ivl_alias_operand_t operand)
{
      ivl_signal_t sig = ivl_alias_operand_signal(operand);
      ivl_expr_t value = ivl_alias_operand_expr(operand);
      const char*parent = ivl_alias_operand_parent(operand);
      if (!value) return 0;
      unsigned children = ivl_alias_operand_children(operand);
      if (children) {
            if (sig || ivl_alias_operand_selects(operand)
                || (parent && *parent) || children == 0
                || ivl_expr_type(value) != IVL_EX_CONCAT
                || ivl_expr_parms(value) != children
                || ivl_expr_repeat(value) != 1)
                  return 0;
            for (unsigned i = 0; i < children; ++i)
                  if (!alias_operand_supported_(
                        ivl_alias_operand_child(operand, i)))
                        return 0;
            return 1;
      }
      if (!sig || !signal_has_vpi_handle(sig)) return 0;
      ivl_expr_t ref = ivl_expr_type(value) == IVL_EX_SELECT
            ? ivl_expr_oper1(value) : value;
      if (!ref || ivl_expr_signal(ref) != sig) return 0;
      unsigned count = ivl_alias_operand_selects(operand);
      unsigned unpacked = ivl_signal_dimensions(sig);
      int seen_unpacked = 0;
      if (unpacked == 0 && count == 0 && !(parent && *parent)) return 1;
      if (count == 0) return 0;
      for (unsigned i = 0; i < count; ++i) {
            ivl_alias_select_t sel = ivl_alias_operand_select(operand, i);
            if (sel.type == IVL_ALIAS_UNPACKED_MEMBER) {
                  if (!parent || !*parent || !sel.member || !*sel.member
                      || !sel.member_type || seen_unpacked != (int)i)
                        return 0;
                  seen_unpacked = 1;
                  continue;
            }
            if (parent && *parent && !seen_unpacked) return 0;
            if (sel.type == IVL_ALIAS_MEMBER) {
                  if (!sel.member || !*sel.member || sel.second <= 0
                      || sel.first < 0 || !sel.member_type)
                        return 0;
                  continue;
            }
            if (sel.type == IVL_ALIAS_INDEX) {
                  if (i < unpacked) {
                        ivl_expr_t word = ivl_expr_oper1(ref);
                        if (!word || !number_is_immediate(word, 32, 0)
                            || number_is_unknown(word)
                            || ivl_expr_width(word) > 32)
                              return 0;
                  }
            } else if (sel.type == IVL_ALIAS_PART
                       || sel.type == IVL_ALIAS_INDEXED_UP
                       || sel.type == IVL_ALIAS_INDEXED_DOWN) {
                  char kind = lazy_value_kind_(value);
                  if (kind != 'u' && kind != 's') return 0;
            } else {
                  return 0;
            }
      }
      if (parent && *parent && !seen_unpacked) return 0;
      return 1;
}

static void draw_alias_member_dims_(ivl_type_t type)
{
      unsigned dim, dims;
      if (!type) return;
      dims = ivl_type_packed_dimensions(type);
      for (dim = 0; dim < dims; ++dim)
            fprintf(vvp_out, " [%d:%d]",
                    ivl_type_packed_msb(type, dim),
                    ivl_type_packed_lsb(type, dim));
}

static char* draw_alias_operand_(ivl_alias_operand_t operand,
                                 struct lazy_text_*text)
{
      ivl_expr_t value = ivl_alias_operand_expr(operand);
      size_t start = text->len;
      unsigned children = ivl_alias_operand_children(operand);
      if (children) {
            int pattern = ivl_alias_operand_is_pattern(operand);
            char**ops = calloc(children, sizeof(char*));
            int ok = 1;
            lazy_puts_(text, pattern ? "'{" : "{");
            for (unsigned i = 0; i < children; ++i) {
                  if (i) lazy_puts_(text, ", ");
                  ops[i] = draw_alias_operand_(
                        ivl_alias_operand_child(operand, i), text);
                  if (!ops[i]) ok = 0;
            }
            lazy_puts_(text, "}");
            if (!ok) {
                  for (unsigned i = 0; i < children; ++i) free(ops[i]);
                  free(ops);
                  return 0;
            }
            char*label = draw_lazy_expr_record_(value, value,
                  vpiOperation, pattern ? ALIAS_vpiAssignmentPatternOp
                                        : vpiConcatOp,
                  ivl_expr_width(value), lazy_value_kind_(value),
                  text->buf + start, text->len - start, children, ops, 1);
            for (unsigned i = 0; i < children; ++i) free(ops[i]);
            free(ops);
            return label;
      }
      ivl_signal_t sig = ivl_alias_operand_signal(operand);
      ivl_expr_t ref = ivl_expr_type(value) == IVL_EX_SELECT
            ? ivl_expr_oper1(value) : value;
      unsigned count = ivl_alias_operand_selects(operand);
      unsigned unpacked = ivl_signal_dimensions(sig);
      unsigned leaf_width = ivl_signal_width(sig);
      const char*parent_name = ivl_alias_operand_parent(operand);
      char label[64], next[64], buffer[160];
      snprintf(label, sizeof label, unpacked ? "v%p" : "v%p_0", sig);
      if (parent_name && *parent_name) {
            char source[64];
            snprintf(source, sizeof source, "XA_%u", lazy_expr_count_++);
            fprintf(vvp_out, "%s .vpi_alias_source %s, \"%s\", %u, %d;\n",
                    source, label, vvp_mangle_name(parent_name),
                    leaf_width, ivl_signal_signed(sig) ? 1 : 0);
            strcpy(label, source);
            lazy_puts_(text, parent_name);
      } else {
            lazy_puts_(text, ivl_signal_basename(sig));
      }
      for (unsigned i = 0; i < count; ++i) {
            ivl_alias_select_t sel = ivl_alias_operand_select(operand, i);
            if (sel.type == IVL_ALIAS_UNPACKED_MEMBER) {
                  lazy_puts_(text, ".");
                  lazy_puts_(text, sel.member);
                  snprintf(next, sizeof next, "XA_%u", lazy_expr_count_++);
                  fprintf(vvp_out, "%s .vpi_alias_access %s, \"%s\", 0, %u, %d",
                          next, label, vvp_mangle_name(sel.member),
                          leaf_width,
                          sel.member_type && ivl_type_signed(sel.member_type)
                                ? 1 : (ivl_signal_signed(sig) ? 1 : 0));
                  draw_alias_member_dims_(sel.member_type);
                  fprintf(vvp_out, ";\n");
            } else if (sel.type == IVL_ALIAS_MEMBER) {
                  lazy_puts_(text, ".");
                  lazy_puts_(text, sel.member);
                  snprintf(next, sizeof next, "XA_%u", lazy_expr_count_++);
                  fprintf(vvp_out, "%s .vpi_alias_access %s, \"%s\", %ld, %ld, %d",
                          next, label, vvp_mangle_name(sel.member),
                          sel.first, sel.second,
                          ivl_type_signed(sel.member_type) ? 1 : 0);
                  draw_alias_member_dims_(sel.member_type);
                  fprintf(vvp_out, ";\n");
            } else if (sel.type == IVL_ALIAS_INDEX) {
                  snprintf(buffer, sizeof buffer, "[%ld]", sel.first);
                  lazy_puts_(text, buffer);
                  long index = sel.first;
                  if (i < unpacked) {
                        if (i + 1 < unpacked && i + 1 < count) continue;
                        index = ivl_signal_array_base(sig)
                              + get_number_immediate(ivl_expr_oper1(ref));
                  }
                  snprintf(next, sizeof next, "XA_%u", lazy_expr_count_++);
                  if (i + 1 == count && count < unpacked)
                        fprintf(vvp_out, "%s .vpi_alias_access %s, %ld, %u, \"%s\";\n",
                                next, label, index, count,
                                vvp_mangle_name(text->buf + start));
                  else
                        fprintf(vvp_out, "%s .vpi_alias_access %s, %ld;\n",
                                next, label, index);
            } else {
                  const char*sep = sel.type == IVL_ALIAS_PART ? ":"
                        : sel.type == IVL_ALIAS_INDEXED_UP ? " +: " : " -: ";
                  snprintf(buffer, sizeof buffer, "[%ld%s%ld]",
                           sel.first, sep, sel.second);
                  lazy_puts_(text, buffer);
                  char*ops[] = {label, lazy_int_const_(sel.first),
                                      lazy_int_const_(sel.second)};
                  int type = sel.type == IVL_ALIAS_PART ? vpiPartSelect
                                                        : vpiIndexedPartSelect;
                  int op_type = type == vpiPartSelect ? 0
                        : sel.type == IVL_ALIAS_INDEXED_UP ? vpiPosIndexed
                                                          : vpiNegIndexed;
                  char*result = draw_lazy_expr_record_(
                        value, value, type, op_type, ivl_expr_width(value),
                        lazy_value_kind_(value),
                        text->buf + start, text->len - start, 3, ops, 1);
                  free(ops[1]);
                  free(ops[2]);
                  return result;
            }
            strcpy(label, next);
      }
      return strdup(label);
}

static void draw_alias_stmt_(ivl_alias_stmt_t stmt)
{
      unsigned idx, count = ivl_alias_stmt_operands(stmt);
      const char*file = ivl_alias_stmt_file(stmt);
      unsigned line = ivl_alias_stmt_lineno(stmt);
      if (count < 2 || !file || !*file || line == 0) return;
      for (idx = 0; idx < count; ++idx)
            if (!alias_operand_supported_(
                  ivl_alias_stmt_operand_handle(stmt, idx)))
                  return;
      char**refs = calloc(count, sizeof(char*));
      for (idx = 0; idx < count; ++idx) {
            struct lazy_text_ text = {0, 0, 0};
            refs[idx] = draw_alias_operand_(
                  ivl_alias_stmt_operand_handle(stmt, idx), &text);
            free(text.buf);
            if (!refs[idx]) {
                  for (unsigned j = 0; j < count; ++j) free(refs[j]);
                  free(refs);
                  return;
            }
      }
      fprintf(vvp_out, "AL_%u .vpi_alias_stmt %d, %u",
              alias_count_++, ivl_file_table_index(file), line);
      for (idx = 0; idx < count; ++idx) {
            fprintf(vvp_out, ", %s", refs[idx]);
            free(refs[idx]);
      }
      fprintf(vvp_out, ";\n");
      free(refs);
}

void draw_vpi_objects_in_scope(ivl_scope_t scope)
{
      unsigned idx, pdx, save_local = local_count, save_thread = thread_count;
      unsigned chain_argc = ivl_scope_class_chain_argc(scope);
      unsigned base_params = ivl_scope_class_base_params(scope);
      unsigned nports = ivl_scope_type(scope) == IVL_SCT_MODULE
	    ? ivl_scope_mod_module_ports(scope) : 0;
      int any = chain_argc || base_params || ivl_scope_contassigns(scope)
	    || ivl_scope_alias_stmts(scope) || ivl_scope_defparams(scope)
	    || ivl_scope_clocking_decl_count(scope);

      for (idx = 0; !any && idx < ivl_scope_params(scope); idx += 1)
	    any = ivl_parameter_default_expr(ivl_scope_param(scope, idx)) != 0;
      for (idx = 0; !any && idx < ivl_scope_sequence_decls(scope); idx += 1)
	for (pdx = 0; !any
		     && pdx < ivl_scope_sequence_decl_formal_count(scope, idx);
	     pdx += 1)
	  any = ivl_scope_sequence_decl_formal_default_expr(scope, idx, pdx) != 0
	        || ivl_scope_sequence_decl_formal_event_count(scope, idx, pdx) != 0;
      for (idx = 0; !any && idx < ivl_scope_property_decl_count(scope); idx += 1)
	for (pdx = 0; !any
		     && pdx < ivl_scope_property_decl_formal_count(scope, idx);
	     pdx += 1)
	  any = ivl_scope_property_decl_formal_default_expr(scope, idx, pdx) != 0
	        || ivl_scope_property_decl_formal_event_count(scope, idx, pdx) != 0;
	/* An interface port: the instance it is bound to, and the modport
	   it selects (37.14 detail 5, 37.15). These need no expression code. */
      for (idx = 0; idx < nports; idx += 1) {
	    const char*modport;
	    ivl_scope_t iface = ivl_scope_mod_module_port_iface(scope, idx,
								 &modport);
	    if (iface && modport)
		  fprintf(vvp_out, " .vpi_port_conn %u, 2, S_%p, \"%s\";\n",
			  idx, iface, modport);
	    else if (iface)
		  fprintf(vvp_out, " .vpi_port_conn %u, 2, S_%p;\n", idx, iface);
      }
      for (idx = 0; !any && idx < nports; idx += 1)
	    any = ivl_scope_mod_module_port_highconn(scope, idx) != 0
		  || ivl_scope_mod_module_port_lowconn(scope, idx) != 0;
	/* An instance array with no connections needs no expression code. */
      for (idx = 0; idx < ivl_scope_inst_arrays(scope); idx += 1) {
	    if (ivl_scope_inst_array_conns(scope, idx) == 0)
		  draw_inst_array_(scope, idx);
	    else
		  any = 1;
      }
      if (!any) return;
      thread_count = static_thunk_count_++;
      local_count = 0;
      for (idx = 0; idx < ivl_scope_clocking_decl_count(scope); idx += 1) {
	char*event_cond = draw_vpi_clocking_event(scope, idx);
	if (event_cond) {
	  fprintf(vvp_out, " .vpi_clocking_event C_%p_%u, %s;\n",
		  scope, idx, event_cond);
	  free(event_cond);
	}
	for (unsigned io = 0
		     ; io < ivl_scope_clocking_decl_io_count(scope, idx)
		     ; io += 1) {
	  const char*ioname = ivl_scope_clocking_decl_io_name(scope, idx, io);
	  const char*iotarget = ivl_scope_clocking_decl_io_expr(scope, idx, io);
	  ivl_expr_t ioexpr =
		ivl_scope_clocking_decl_io_expr_node(scope, idx, io);
	  char*iolabel = ioexpr ? draw_vpi_clocking_io_expr(ioexpr) : 0;
	  fprintf(vvp_out, "C_%p_%u .vpi_clocking_io_decl %d \"%s\" \"%s\"",
		  scope, idx,
		  ivl_scope_clocking_decl_io_direction(scope, idx, io),
		  ioname ? vvp_mangle_name(ioname) : "",
		  iotarget ? vvp_mangle_name(iotarget) : "");
	  if (iolabel) fprintf(vvp_out, " %s", iolabel);
	  fprintf(vvp_out, ";\n");
	  free(iolabel);
	}
      }
      for (idx = 0; idx < base_params; idx += 1) {
	    ivl_expr_t rhs;
	    int by_name;
	    ivl_parameter_t formal = ivl_scope_class_base_param(scope, idx, &rhs, &by_name);
	    char*text = rhs ? draw_lazy_expr_mode_(rhs, LAZY_DECLARATION) : 0;
	    bool formal_emitted = ivl_parameter_is_type(formal);
	    if (!formal_emitted) {
		  ivl_expr_t pex = ivl_parameter_expr(formal);
		  if (pex) {
			switch (ivl_expr_type(pex)) {
			    case IVL_EX_STRING:
			    case IVL_EX_NUMBER:
			    case IVL_EX_REALNUM:
			      formal_emitted = true;
			      break;
			    default:
			      break;
			}
		  }
	    }
	    if (formal_emitted && (!rhs || text)) {
		  fprintf(vvp_out, " .class/param P_%p %d", formal, by_name);
		  if (text)
			fprintf(vvp_out, ", %s", text);
		  fprintf(vvp_out, ";\n");
	    }
	    free(text);
	  }
      if (chain_argc) {
	    char**args = calloc(chain_argc, sizeof *args);
	    for (idx = 0; idx < chain_argc; idx += 1) {
		  ivl_expr_t arg = ivl_scope_class_chain_arg(scope, idx);
		  args[idx] = arg ? draw_lazy_expr_mode_(arg, LAZY_DECLARATION)
				  : strdup("__ivl_vpi_null_op__");
		  if (!args[idx]) {
			fprintf(stderr, "vvp.tgt: cannot emit constructor chaining argument %u in %s\n",
				idx + 1, ivl_scope_basename(scope));
			vvp_errors += 1;
		  }
	    }
	    fprintf(vvp_out, " .class/ctor D_%p", ivl_scope_class_chain(scope));
	    for (idx = 0; idx < chain_argc; idx += 1) {
		  if (args[idx])
			fprintf(vvp_out, ", %s", args[idx]);
		  free(args[idx]);
	    }
	    fprintf(vvp_out, ";\n");
	    free(args);
      }
      for (idx = 0; idx < ivl_scope_inst_arrays(scope); idx += 1)
	    if (ivl_scope_inst_array_conns(scope, idx) != 0)
		  draw_inst_array_(scope, idx);
      for (idx = 0; idx < ivl_scope_params(scope); idx += 1) {
	    ivl_parameter_t par = ivl_scope_param(scope, idx);
	    ivl_expr_t def = ivl_parameter_default_expr(par);
	    char*text = def ? draw_lazy_expr_(def) : 0;
	    if (text)
		  fprintf(vvp_out, " .vpi_param_expr P_%p, %s;\n", par, text);
	    free(text);
      }
      for (idx = 0; idx < ivl_scope_sequence_decls(scope); idx += 1) {
	unsigned nformal = ivl_scope_sequence_decl_formal_count(scope, idx);
	for (pdx = 0; pdx < nformal; pdx += 1) {
	      char*evcond = draw_vpi_formal_event_(scope, 0, idx, pdx);
	      if (evcond) {
		fprintf(vvp_out, " .vpi_seq_formal_event %u, %u, %s;\n",
			idx, pdx, evcond);
		free(evcond);
		continue;
	      }
	      ivl_expr_t def = ivl_scope_sequence_decl_formal_default_expr(
								 scope, idx, pdx);
	      if (!def) continue;
	      char*text = 0;
	      if (ivl_expr_type(def) == IVL_EX_EVENT) {
		    char buffer[64];
		    snprintf(buffer, sizeof buffer, "E_%p", ivl_expr_event(def));
		    text = strdup(buffer);
	      } else if (ivl_expr_type(def) == IVL_EX_SEQUENCE) {
		    ivl_scope_t decl_scope = ivl_expr_sequence_scope(def);
		    unsigned decl_idx = ivl_expr_sequence_index(def);
		    fprintf(vvp_out, "QI_%p_%u_%u .vpi_seq_inst Q_%p_%u;\n",
			    scope, idx, pdx, decl_scope, decl_idx);
		    char buffer[96];
		    snprintf(buffer, sizeof buffer, "QI_%p_%u_%u",
			     scope, idx, pdx);
		    text = strdup(buffer);
	      } else {
		    text = draw_lazy_expr_(def);
	      }
	      if (text)
		    fprintf(vvp_out, " .vpi_seq_formal_expr %u, %u, %s;\n",
			    idx, pdx, text);
	      free(text);
	}
      }
      for (idx = 0; idx < ivl_scope_property_decl_count(scope); idx += 1) {
	unsigned nformal = ivl_scope_property_decl_formal_count(scope, idx);
	for (pdx = 0; pdx < nformal; pdx += 1) {
	      char*evcond = draw_vpi_formal_event_(scope, 1, idx, pdx);
	      if (evcond) {
		fprintf(vvp_out, " .vpi_property_formal_event %u, %u, %s;\n",
			idx, pdx, evcond);
		free(evcond);
		continue;
	      }
	      ivl_expr_t def = ivl_scope_property_decl_formal_default_expr(
								 scope, idx, pdx);
	      if (!def) continue;
	      char*text = 0;
	      if (ivl_expr_type(def) == IVL_EX_EVENT) {
		char buffer[64];
		snprintf(buffer, sizeof buffer, "E_%p", ivl_expr_event(def));
		text = strdup(buffer);
	      } else if (ivl_expr_type(def) == IVL_EX_SEQUENCE) {
		ivl_scope_t decl_scope = ivl_expr_sequence_scope(def);
		unsigned decl_idx = ivl_expr_sequence_index(def);
		fprintf(vvp_out, "QI_%p_%u_%u .vpi_seq_inst Q_%p_%u;\n",
			scope, idx, pdx, decl_scope, decl_idx);
		char buffer[96];
		snprintf(buffer, sizeof buffer, "QI_%p_%u_%u", scope, idx, pdx);
		text = strdup(buffer);
	      } else if (ivl_expr_type(def) == IVL_EX_PROPERTY_REF) {
		ivl_scope_t decl_scope = ivl_expr_property_ref_scope(def);
		unsigned decl_idx = ivl_expr_property_ref_index(def);
		fprintf(vvp_out, "QP_%p_%u_%u .vpi_prop_inst QP_%p_%u;\n",
			scope, idx, pdx, decl_scope, decl_idx);
		char buffer[96];
		snprintf(buffer, sizeof buffer, "QP_%p_%u_%u", scope, idx, pdx);
		text = strdup(buffer);
	      } else {
		text = draw_formal_expr_(def);
	      }
	      if (text)
		    fprintf(vvp_out, " .vpi_property_formal_expr %u, %u, %s;\n",
			    idx, pdx, text);
	      free(text);
	}
      }
      for (idx = 0; idx < ivl_scope_clocking_decl_count(scope); idx += 1) {
	unsigned nprop = ivl_scope_clocking_decl_property_count(scope, idx);
	for (unsigned prop = 0; prop < nprop; prop += 1) {
	      unsigned decl_idx =
		    ivl_scope_clocking_property_decl_index(scope, idx, prop);
	      unsigned nformal =
		    ivl_scope_property_decl_formal_count(scope, decl_idx);
	      for (pdx = 0; pdx < nformal; pdx += 1) {
		char*evcond = draw_vpi_formal_event_(scope, 1, decl_idx,
						     pdx);
		if (evcond) {
		      fprintf(vvp_out,
			      "QP_%p_%u .vpi_clocking_property_formal_event %u, %s;\n",
			      scope, decl_idx, pdx, evcond);
		      free(evcond);
		      continue;
		}
		ivl_expr_t def = ivl_scope_property_decl_formal_default_expr(
		      scope, decl_idx, pdx);
		if (!def) continue;
		char*text = 0;
		if (ivl_expr_type(def) == IVL_EX_EVENT) {
		      char buffer[64];
		      snprintf(buffer, sizeof buffer, "E_%p", ivl_expr_event(def));
		      text = strdup(buffer);
		} else if (ivl_expr_type(def) == IVL_EX_SEQUENCE) {
		      ivl_scope_t decl_scope = ivl_expr_sequence_scope(def);
		      unsigned seq_idx = ivl_expr_sequence_index(def);
		      fprintf(vvp_out,
			      "QI_%p_%u_%u .vpi_clocking_seq_inst Q_%p_%u;\n",
			      scope, decl_idx, pdx, decl_scope, seq_idx);
		      char buffer[96];
		      snprintf(buffer, sizeof buffer, "QI_%p_%u_%u",
			       scope, decl_idx, pdx);
		      text = strdup(buffer);
		} else if (ivl_expr_type(def) == IVL_EX_PROPERTY_REF) {
		      ivl_scope_t decl_scope = ivl_expr_property_ref_scope(def);
		      unsigned ref_idx = ivl_expr_property_ref_index(def);
		      fprintf(vvp_out,
			      "QP_%p_%u_%u .vpi_clocking_prop_inst QP_%p_%u;\n",
			      scope, decl_idx, pdx, decl_scope, ref_idx);
		      char buffer[96];
		      snprintf(buffer, sizeof buffer, "QP_%p_%u_%u",
			       scope, decl_idx, pdx);
		      text = strdup(buffer);
		} else {
		      text = draw_formal_expr_(def);
		}
		if (text) {
		      fprintf(vvp_out,
			      "QP_%p_%u .vpi_clocking_property_formal_expr %u, %s;\n",
			      scope, decl_idx, pdx, text);
		      free(text);
		}
	      }
	}
      }
	/* The actual of each connected port (vpiHighConn, IEEE 1800-2023
	   37.14). vvp finds the port's own signal, its vpiLowConn, by name. */
      for (idx = 0; idx < nports; idx += 1) {
	    ivl_expr_t high = ivl_scope_mod_module_port_highconn(scope, idx);
	    char*text = high ? draw_lazy_expr_(high) : 0;
	    if (text)
		  fprintf(vvp_out, " .vpi_port_conn %u, 1, %s;\n", idx, text);
	    free(text);
	      /* A port expression formal is its vpiLowConn (23.2.2.1). */
	    ivl_expr_t low = ivl_scope_mod_module_port_lowconn(scope, idx);
	    text = low ? draw_lazy_expr_(low) : 0;
	    if (text)
		  fprintf(vvp_out, " .vpi_port_conn %u, 4, %s;\n", idx, text);
	    free(text);
      }
      for (idx = 0; idx < ivl_scope_defparams(scope); idx += 1) {
	    ivl_defparam_t dp = ivl_scope_defparam(scope, idx);
	    char*text = draw_lazy_expr_(ivl_defparam_rhs(dp));
	    if (text)
		  fprintf(vvp_out, " .vpi_defparam P_%p, %u, %u, %s;\n",
			  ivl_defparam_parameter(dp),
			  ivl_file_table_index(ivl_defparam_file(dp)),
			  ivl_defparam_lineno(dp), text);
	    free(text);
      }
      for (idx = 0; idx < ivl_scope_contassigns(scope); idx += 1) {
	    ivl_contassign_t ca = ivl_scope_contassign(scope, idx);
	    char*lhs = ivl_contassign_lval(ca)
		  ? draw_lazy_expr_(ivl_contassign_lval(ca)) : 0;
	    char*rhs = draw_lazy_expr_(ivl_contassign_rval(ca));
	    char*drv = rhs ? contassign_driver_label_(scope,
				ivl_contassign_driver(ca)) : 0;
	      /* The delays as written (vpiDelay), only if all are described. */
	    unsigned ndel = ivl_contassign_delays(ca), ddx;
	    char*dels[3] = { 0, 0, 0 };
	    for (ddx = 0; rhs && ddx < ndel && ddx < 3; ddx += 1)
		  if (!(dels[ddx] = draw_lazy_expr_(ivl_contassign_delay(ca, ddx))))
			break;
	    if (ddx < ndel) ndel = 0;
	    if (rhs) {
		  note_modpath_contassign(scope, ivl_contassign_driver(ca),
					  contassign_count_);
		  fprintf(vvp_out, "CA_%u .vpi_contassign %d, %d, %d, %u, %u, "
			  "\"%s\"", contassign_count_++,
			  (ivl_contassign_net_decl(ca) ? 1 : 0) | (lhs ? 2 : 0)
			  | (ndel ? 4 : 0),
			  1 << ivl_contassign_drive0(ca),
			  1 << ivl_contassign_drive1(ca),
			  ivl_file_table_index(ivl_contassign_file(ca)),
			  ivl_contassign_lineno(ca), drv ? drv : "");
		  if (lhs) fprintf(vvp_out, ", %s", lhs);
		  fprintf(vvp_out, ", %s", rhs);
		  for (ddx = 0; ddx < ndel; ddx += 1)
			fprintf(vvp_out, ", %s", dels[ddx]);
		  fprintf(vvp_out, ";\n");
	    }
	    for (ddx = 0; ddx < 3; ddx += 1) free(dels[ddx]);
	    free(lhs);
	    free(rhs);
	    free(drv);
      }
      for (idx = 0; idx < ivl_scope_alias_stmts(scope); idx += 1) {
	    ivl_alias_stmt_t as = ivl_scope_alias_stmt(scope, idx);
	    if (ivl_alias_stmt_operands(as) >= 2) draw_alias_stmt_(as);
      }
      thread_count = save_thread;
      local_count = save_local;
}

static int is_mutating_string_method_(const char*name)
{
      return name && (!strcmp(name, "$ivl_string_method$itoa")
                   || !strcmp(name, "$ivl_string_method$hextoa")
                   || !strcmp(name, "$ivl_string_method$octtoa")
                   || !strcmp(name, "$ivl_string_method$bintoa")
                   || !strcmp(name, "$ivl_string_method$realtoa")
                   || !strcmp(name, "$ivl_string_method$putc"));
}

static const char* magic_sfuncs[] = {
      "$time",
      "$stime",
      "$realtime",
      "$simtime",
      0
};
static unsigned char warned_unsupported_vpi_arg_type[32];

static ivl_signal_t expr_signal_base_(ivl_expr_t expr)
{
      if (!expr)
            return 0;

      switch (ivl_expr_type(expr)) {
          case IVL_EX_SIGNAL:
          case IVL_EX_ARRAY:
          case IVL_EX_PROPERTY:
            return ivl_expr_signal(expr);

          case IVL_EX_SELECT:
            return expr_signal_base_(ivl_expr_oper1(expr));

          default:
            return 0;
      }
}

static char* vpi_class_arg_type_label_(ivl_expr_t expr)
{
      ivl_type_t net_type = ivl_expr_net_type(expr);
      char buffer[64];
      ivl_signal_t sig;

      if (!net_type) {
            sig = expr_signal_base_(expr);
            if (sig)
                  net_type = ivl_signal_net_type(sig);
      }

      if (!net_type)
            return 0;

      if (ivl_type_base(net_type) != IVL_VT_CLASS)
            return 0;

      draw_class_in_scope(net_type);
      snprintf(buffer, sizeof buffer, "C%p", net_type);
      return strdup(buffer);
}

/* Object-backed aggregate expressions need their integral leaf signedness
   when VPI formats the materialized value. */
static char* vpi_container_arg_type_(ivl_expr_t expr)
{
      if (assoc_property_packed_leaf_(property_expr_value_type_(expr))) {
            ivl_type_t owner = property_receiver_class_type_(expr);
            if (ivl_type_base(owner) == IVL_VT_CLASS) {
                  char buffer[48];
                  draw_class_in_scope(owner);
                  snprintf(buffer, sizeof buffer, "P%u:C%p",
                           ivl_expr_property_idx(expr), owner);
                  return strdup(buffer);
            }
      }
      ivl_type_t type = property_expr_type_(expr);
      if (!type) type = ivl_expr_net_type(expr);
      if (!type || !ivl_type_element(type)) return 0;
      while (ivl_type_element(type)) type = ivl_type_element(type);
      if ((ivl_type_base(type) == IVL_VT_BOOL
           || ivl_type_base(type) == IVL_VT_LOGIC)
          && ivl_type_signed(type))
            return strdup("signed");
      return 0;
}

/* A packed-struct value expression, used to give a conditional argument
   of %p the member layout the frontend already checked for both arms. */
static ivl_type_t packed_struct_arg_type_(ivl_expr_t expr)
{
      if (!expr)
	    return 0;
      ivl_type_t type = ivl_expr_net_type(expr);
      if (!type && ivl_expr_type(expr) == IVL_EX_SIGNAL && ivl_expr_signal(expr))
	    type = ivl_signal_net_type(ivl_expr_signal(expr));
      if (type
	  && (ivl_type_base(type) == IVL_VT_LOGIC
	      || ivl_type_base(type) == IVL_VT_BOOL)
	  && ivl_type_properties(type) > 0)
	    return type;
      return 0;
}

/* t-dll omits net_type from a TERNARY node. When both arms are the same
   packed struct type, that shared type is the conditional's type (IEEE
   1800-2023 11.4.11), so %p can print member names instead of a number. */
static ivl_type_t ternary_packed_struct_arg_type_(ivl_expr_t expr)
{
      if (!expr || ivl_expr_type(expr) != IVL_EX_TERNARY)
	    return 0;
      ivl_type_t true_type = packed_struct_arg_type_(ivl_expr_oper2(expr));
      ivl_type_t false_type = packed_struct_arg_type_(ivl_expr_oper3(expr));
      return true_type && true_type == false_type ? true_type : 0;
}

static int expr_is_tagged_union_(ivl_expr_t expr)
{
      ivl_type_t type = ivl_expr_net_type(expr);
      if (!type && ivl_expr_type(expr) == IVL_EX_SIGNAL)
	    type = ivl_signal_net_type(ivl_expr_signal(expr));
      if (type)
	    return ivl_type_is_tagged_union(type);
      if (ivl_expr_type(expr) == IVL_EX_TERNARY)
	    return expr_is_tagged_union_(ivl_expr_oper2(expr))
		  && expr_is_tagged_union_(ivl_expr_oper3(expr));
      return 0;
}

static int expr_is_class_like_(ivl_expr_t expr)
{
      ivl_type_t net_type = ivl_expr_net_type(expr);
      ivl_signal_t sig;

      /* Conditional tagged unions can lack their own net type even though
         both operands retain their object-backed aggregate types. */
      if (!net_type && ivl_expr_type(expr) == IVL_EX_TERNARY
	  && ivl_expr_value(expr) == IVL_VT_NO_TYPE)
	    return expr_is_tagged_union_(expr);

	/* A selected unpacked aggregate is an object-backed r-value even when
	 * nested associative dimensions hide its leaf type from the root signal. */
      if (ivl_expr_type(expr) == IVL_EX_SELECT
	  && ivl_expr_value(expr) == IVL_VT_NO_TYPE)
	    return 1;

	/* The expression's own VALUE type is authoritative when it is
	 * a definite non-class kind: a chained element select like
	 * c.dd[0][1] evaluates to an int even though its ROOT signal
	 * is class-typed. Falling back to the root signal's type here
	 * used to classify such reads as objects — $display printed
	 * "null" for perfectly scalar values. */
      if (!net_type) {
            switch (ivl_expr_value(expr)) {
                case IVL_VT_BOOL:
                case IVL_VT_LOGIC:
                case IVL_VT_REAL:
                case IVL_VT_STRING:
                  return 0;
                default:
                  break;
            }
      }

      if (!net_type) {
            sig = expr_signal_base_(expr);
            if (sig)
                  net_type = ivl_signal_net_type(sig);
            /* Fall back to the return signal for object-backed aggregates
             * without a resolved expression type. */
            else if (ivl_expr_type(expr) == IVL_EX_UFUNC) {
                  ivl_scope_t def = ivl_expr_def(expr);
                  sig = def ? ivl_scope_port(def, 0) : 0;
                  if (sig)
                        net_type = ivl_signal_net_type(sig);
            }
      }

      if (net_type
          && (ivl_type_base(net_type) == IVL_VT_CLASS
              || (ivl_type_base(net_type) == IVL_VT_NO_TYPE
                  && ivl_type_properties(net_type) > 0)))
            return 1;

	/* An element select of an object-backed dynamic array or queue
	   (e.g. `da[i]` where the element is a class handle or an
	   object-backed unpacked struct) is itself an object and must be
	   passed to %p / $display as an object handle, not read as a garbage
	   vector. The base signal's type is the DARRAY/QUEUE container, so the
	   check above (which matches a struct-array signal whose net_type IS
	   the element) does not fire. The whole container reads with value
	   IVL_VT_DARRAY/QUEUE and is handled elsewhere; only an element select
	   (value NO_TYPE or CLASS) is class-like here. */
      if (net_type
          && (ivl_type_base(net_type) == IVL_VT_DARRAY
              || ivl_type_base(net_type) == IVL_VT_QUEUE)) {
            ivl_type_t et = ivl_type_element(net_type);
            int ev = ivl_expr_value(expr);
            if (et
                && (ivl_type_base(et) == IVL_VT_CLASS
                    || (ivl_type_base(et) == IVL_VT_NO_TYPE
                        && ivl_type_properties(et) > 0))
                && (ev == IVL_VT_CLASS || ev == IVL_VT_NO_TYPE))
                  return 1;
      }

      return ivl_expr_value(expr) == IVL_VT_CLASS;
}

static int is_magic_sfunc(const char*name)
{
      int idx;
      for (idx = 0 ;  magic_sfuncs[idx] ;  idx += 1)
	    if (strcmp(magic_sfuncs[idx],name) == 0)
		  return 1;

      return 0;
}

static int is_fixed_memory_word(ivl_expr_t net)
{
      ivl_signal_t sig;

      if (ivl_expr_type(net) != IVL_EX_SIGNAL
          && ivl_expr_type(net) != IVL_EX_PROPERTY)
	    return 0;

      sig = expr_signal_base_(net);
      if (!sig)
            return 0;

      if (ivl_signal_dimensions(sig) == 0)
	    return 1;

      if (ivl_signal_type(sig) == IVL_SIT_REG)
	    return 0;

      if (number_is_immediate(ivl_expr_oper1(net), IMM_WID, 0))
	    return 1;

      return 0;
}

/* L33: walk a class-property chain like foo.bar.baz down to its root
 * signal, collecting each hop's property index in root-to-leaf order
 * (so for foo.bar.baz: [bar's idx, baz's idx]).
 *
 * ivl_expr_signal() on a PROPERTY node is a shortcut elaboration only
 * takes for a single, non-chained property access: it is set when this
 * property's base is directly the root signal AND nothing further
 * chains off of the parent expression. Once a property access is used
 * as the BASE of another property access (foo.bar.baz), elaboration
 * builds the intermediate node ("foo.bar") through the generic
 * base-expression path instead, even though foo really is a plain
 * signal -- ivl_expr_signal() on THAT node is null and ivl_expr_oper2()
 * gives a genuine IVL_EX_SIGNAL/IVL_EX_ARRAY expression rather than
 * another IVL_EX_PROPERTY. So the chain can terminate two ways: the
 * shortcut (checked first), or a plain-signal base (checked second,
 * below). Established empirically against a 2-level (obj.inner.s)
 * reducer; see evidence/campaign-20260908/dd046/c3.sv.
 *
 * Returns 0 (chain not usable, caller should fall back to the rvalue-only
 * path) if any hop -- leaf or intermediate -- is itself array-indexed
 * (ivl_expr_oper1() set, e.g. obj.arr[i].s or obj.arr[i].inner.s), or if
 * a hop's base is anything other than a plain signal or another
 * property (a method-call result, say): the runtime handle this feeds
 * only understands a straight-line chain of scalar object/string
 * properties. That scoping choice is deliberate; those are separate,
 * untested code paths left for a future pass. */
static int collect_property_chain_(ivl_expr_t expr, ivl_signal_t*sig,
                                    long*idx, unsigned*count, unsigned max,
                                    int leaf_index_ok)
{
      if (ivl_expr_type(expr) != IVL_EX_PROPERTY)
            return 0;
      if (ivl_expr_oper1(expr) && !leaf_index_ok)
            return 0;

      if (ivl_expr_signal(expr)) {
            *sig = ivl_expr_signal(expr);
      } else {
            ivl_expr_t base = ivl_expr_oper2(expr);
            if (!base)
                  return 0;
            switch (ivl_expr_type(base)) {
                case IVL_EX_SIGNAL:
                case IVL_EX_ARRAY:
                      /* A word-indexed array-of-objects base (e.g.
                         fixed[0].id, arr[1].tag) carries its index via
                         ivl_expr_oper1(base) -- per ivl_target.h's
                         IVL_EX_SIGNAL docs, "[the array] is addressed by
                         the expression returned by the ivl_expr_oper1
                         function". Silently ignoring that index and
                         treating the whole array as if it were the
                         scalar word this chain hardcodes ("_0" in the
                         emitted &CPS/&CPV label) resolved to an
                         unrelated/nonexistent functor at runtime
                         (observed: vvp's "unresolved functor stub"
                         diagnostic and the read coming back X instead of
                         the real value -- ivtest sv_array_port_object_event
                         and sv_cast_container_task_failure both caught
                         this). Out of scope, same as an array-indexed
                         property hop above: reject and let the caller
                         fall back to the rvalue-only path, which resolves
                         the word correctly via the generic machinery. */
                      if (ivl_expr_oper1(base))
                            return 0;
                      *sig = ivl_expr_signal(base);
                      if (!*sig)
                            return 0;
                      break;
                case IVL_EX_PROPERTY:
                      if (!collect_property_chain_(base, sig, idx, count, max, 0))
                            return 0;
                      break;
                default:
                      return 0;
            }
      }

      if (*count >= max)
            return 0;
      idx[(*count)++] = ivl_expr_property_idx(expr);
      return 1;
}

/* L33/L34: a writable &CPS (string) or &CPV (integral) handle on the class
   property PROP (a chain collect_property_chain_() accepts), so a system
   task's output updates the property rather than a discarded temporary.
   #2475, #2745: with ELEM, the handle names that element of a fixed-array,
   dynamic-array or queue property; the index is evaluated now, onto the
   vec4 stack, and read when the handle is used, and the runtime handle
   tells slots from container elements by the property's storage kind.
   VALUE is the argument itself. For &CPV it gives the width and the flags:
   bit 0 signed, bit 1 two-state (a missing element then reads 0, not X;
   IEEE 1800-2023 7.4.6). A task that samples its arguments after the call
   ($monitor, $strobe) cannot use an element handle, because the index it
   reads is a vec4 stack entry popped when the call returns. */
static int cpv_elem_live_sample_ = 0;
static int draw_cpv_arg_(struct args_info*result, ivl_expr_t prop,
                         ivl_expr_t elem, ivl_expr_t value)
{
      char buffer[4096];
      char const_index[70];
      ivl_signal_t root_sig = 0;
      long chain[16];
      unsigned chain_len = 0, idx;
      int n;
      int live_const_elem = 0;

      if (elem && cpv_elem_live_sample_) {
            if (!number_is_immediate(elem, 64, 1)
                || number_is_unknown(elem))
                  return 0;
            uint64_t index = get_number_immediate64(elem);
            const_index[0] = 'C';
            const_index[1] = '4';
            const_index[2] = '<';
            for (int bit = 63 ; bit >= 0 ; --bit)
                  const_index[3 + (63 - bit)] =
                        (index >> bit) & 1 ? '1' : '0';
            const_index[67] = '>';
            const_index[68] = 0;
            live_const_elem = 1;
      }
      if (!collect_property_chain_(prop, &root_sig, chain, &chain_len,
                                   sizeof chain/sizeof chain[0], elem != 0))
            return 0;

      if (ivl_expr_value(value) == IVL_VT_STRING)
            n = snprintf(buffer, sizeof buffer, "&CPS<v%p_0", (void*)root_sig);
      else if (ivl_expr_value(value) == IVL_VT_REAL)
            n = snprintf(buffer, sizeof buffer, "&CPR<v%p_0", (void*)root_sig);
      else {
            unsigned cpv_width = ivl_expr_width(value);
            unsigned value_type = ivl_expr_value(value);
            if (value_type == IVL_VT_NO_TYPE || value_type == IVL_VT_QUEUE
                || value_type == IVL_VT_DARRAY)
                  cpv_width = 1;
            n = snprintf(buffer, sizeof buffer, "&CPV<v%p_0, %u, %u",
                         (void*)root_sig, cpv_width,
                         (ivl_expr_signed(value) ? 1 : 0)
                         | (value_type == IVL_VT_BOOL ? 2 : 0));
      }
      for (idx = 0 ; idx < chain_len && n > 0 && (size_t)n < sizeof buffer
           ; idx += 1)
            n += snprintf(buffer+n, sizeof buffer-n, ", %ld", chain[idx]);
      if (live_const_elem) {
            snprintf(buffer+n, sizeof buffer-n, ", %s>", const_index);
      } else if (elem) {
            draw_eval_vec4(elem);
            result->cpv_index = 1;
            result->cpv_index_sign = ivl_expr_signed(elem) ? 's' : 'u';
            result->cpv_index_width = ivl_expr_width(elem);
      } else {
            snprintf(buffer+n, sizeof buffer-n, ">");
      }
      result->text = strdup(buffer);
      return 1;
}

static int get_vpi_taskfunc_signal_arg(struct args_info *result,
                                       ivl_expr_t expr)
{
      char buffer[4096];
      ivl_signal_t sig;
      int class_like;

      switch (ivl_expr_type(expr)) {
	  case IVL_EX_SIGNAL:
	  case IVL_EX_PROPERTY:
	      /* L33: for a string-typed class property, try the chain-walk
	         FIRST, before the expr_signal_base_()-based logic below --
	         that helper returns null for any nested property expression
	         (see its own IVL_EX_PROPERTY case, and the ivl_target.h docs
	         for IVL_EX_PROPERTY), which would otherwise bail out of this
	         whole function via the "if (!sig) return 0" a few lines down
	         before a nested obj.inner.s ever got a chance to be handled.
	         Emits &CPS<vSIG_0,pidx...> so the runtime handle supports
	         both vpi_get_value and vpi_put_value on the specific string
	         property. A chain with an array-indexed hop anywhere in it
	         isn't handled here; collect_property_chain_() says so and
	         this falls through to the ordinary signal-base logic below,
	         which itself falls through to the rvalue-only fallback for
	         a nested/array-indexed string property. #2745: an element of
	         a fixed-array, dynamic-array or queue string property is
	         addressed like its integral sibling below. */
	      if (ivl_expr_type(expr) == IVL_EX_PROPERTY
		  && ivl_expr_value(expr) == IVL_VT_STRING) {
		    ivl_expr_t elem = (property_selects_fixed_uarray_slot_(expr)
				       || property_is_indexed_darray_expr_(expr)
				       || property_is_indexed_queue_expr_(expr))
			  ? ivl_expr_oper1(expr) : 0;
		    if (draw_cpv_arg_(result, expr, elem, expr))
			  return 1;
	      }
	      /* L34: integral class properties need the same property-aware
	         VPI lvalue treatment as strings (L33), for the same reason --
	         $value$plusargs("N=%d", obj.inner.n) must update obj.inner.n
	         rather than a discarded vec4 stack temporary, and a nested
	         chain hits the identical expr_signal_base_()==null bailout a
	         few lines down before ever reaching the old direct-only CPV
	         check below. Tried first, same as the string case above; a
	         chain collect_property_chain_() can't take (array-indexed hop,
	         non-signal/non-property base) falls through to the old
	         direct-only check below, which itself falls through further to
	         the M14 rvalue-only fallback for anything neither handles. */
	      if (ivl_expr_type(expr) == IVL_EX_PROPERTY
		  && (ivl_expr_value(expr) == IVL_VT_LOGIC
		      || ivl_expr_value(expr) == IVL_VT_BOOL)) {
		    /* #2475: an element of a fixed-array property (c.arr[i])
		       is just as writable. #2745: so is an element of a
		       dynamic-array or queue property (c.dq[i], c.q[i]). */
		    ivl_expr_t elem = (property_selects_fixed_uarray_slot_(expr)
				       || property_is_indexed_darray_expr_(expr)
				       || property_is_indexed_queue_expr_(expr))
			  ? ivl_expr_oper1(expr) : 0;
		    if (draw_cpv_arg_(result, expr, elem, expr))
			  return 1;
	      }
	  /* L35: real class properties need the same property-aware VPI lvalue
	     treatment as integral/string siblings, so %p (and $value$plusargs)
	     can reach every slot instead of only slot zero. */
      if (ivl_expr_type(expr) == IVL_EX_PROPERTY
          && ivl_expr_value(expr) == IVL_VT_REAL) {
            ivl_expr_t elem = (property_selects_fixed_uarray_slot_(expr)
                               || property_is_indexed_darray_expr_(expr)
                               || property_is_indexed_queue_expr_(expr))
              ? ivl_expr_oper1(expr) : 0;
            if (draw_cpv_arg_(result, expr, elem, expr))
                  return 1;
      }
      /* Whole aggregate class properties (unpacked structs, queues and
         dynamic arrays), and scalar or fixed-array-element class-handle
         properties, need a property handle too: $monitor cannot attach a
         change callback to an object-stack temporary. */
      ivl_expr_t class_elem = 0;
      if (cpv_elem_live_sample_
          && ivl_expr_type(expr) == IVL_EX_PROPERTY
          && ivl_expr_value(expr) == IVL_VT_CLASS
          && property_selects_fixed_uarray_slot_(expr))
            class_elem = ivl_expr_oper1(expr);
      /* A whole fixed-array unpacked-struct property has NO_TYPE at the
         scalar ABI, so the ordinary value path warns and prints a handle
         boolean ("1") instead of the array pattern. Give it a property
         handle for $display too, not only for live-sampled $monitor. */
      int whole_struct_fixed_uarray =
          ivl_expr_type(expr) == IVL_EX_PROPERTY
          && !ivl_expr_oper1(expr)
          && ivl_expr_value(expr) == IVL_VT_NO_TYPE
          && type_is_fixed_uarray_property_(property_expr_type_(expr));
      if ((cpv_elem_live_sample_ || whole_struct_fixed_uarray)
          && ivl_expr_type(expr) == IVL_EX_PROPERTY
          && (ivl_expr_value(expr) == IVL_VT_NO_TYPE
              || ivl_expr_value(expr) == IVL_VT_QUEUE
              || ivl_expr_value(expr) == IVL_VT_DARRAY
              || (ivl_expr_value(expr) == IVL_VT_CLASS
                  && !property_is_indexed_darray_expr_(expr)
                  && !property_is_indexed_queue_expr_(expr)))
          && draw_cpv_arg_(result, expr, class_elem, expr))
            return 1;
      sig = expr_signal_base_(expr);
	      if (!sig)
		    return 0;
	      class_like = expr_is_class_like_(expr);
	      /* For a class-typed property access (e.g., $cast(dst, this.m_parent)),
	         the base signal handle is the CONTAINING object, not the property
	         value. Fall back to draw_eval_object so the property is loaded at
	         runtime and pushed onto the obj_stack. */
	      if (class_like && ivl_expr_type(expr) == IVL_EX_PROPERTY)
		    return 0;
	      /* Integral (L34) and string (L33) class-property chains are both
	         tried above, before this point, so reaching here with either
	         value type means collect_property_chain_() rejected the chain
	         (an array-indexed hop somewhere in it, or a base that's
	         neither a plain signal nor another property) -- fall through
	         to the M14 rvalue-only path below (draw_eval_string /
	         draw_eval_vec4) for both. */
	      /* M14: A class data property has no standalone VPI signal
	         handle — its value lives inside the containing object, and
	         `sig` here is that object. The signal-handle fast path
	         below is only valid for real signals, so always fall back
	         to evaluating the property into a temp. Previously a
	         property whose width happened to equal the object-handle
	         width (notably ANY 1-bit bit/logic property) slipped past
	         the width-mismatch guard below and passed the OBJECT handle
	         to the system task, which printed garbage. */
	      if (ivl_expr_type(expr) == IVL_EX_PROPERTY)
		    return 0;
	      /* If the signal node is narrower than the signal itself,
	         then this is a part select so I'm going to need to
	         evaluate the expression.

	         Also, if the signedness of the expression is different
	         from the signedness of the signal. This could be
	         caused by a $signed or $unsigned system function.

	         If I don't need to do any evaluating, then skip it as
	         I'll be passing the handle to the signal itself. */
	    if ((ivl_expr_width(expr) !=
	         ivl_signal_width(sig)) &&
	         ivl_expr_value(expr) != IVL_VT_DARRAY &&
	         !class_like) {
		    /* This can happen for class/property wrapper expressions.
		       Fall back instead of asserting. */
		  return 0;

	    } else if (signal_is_return_value(sig)) {
		    /* If the signal is the return value of a function,
		       then this can't be handled as a true signal, so
		       fall back on general expression processing. */
		  return 0;

	    } else if (!class_like &&
	               ivl_expr_signed(expr) !=
	               ivl_signal_signed(sig)) {
		  return 0;
	    } else if (is_fixed_memory_word(expr)) {
		  /* This is a word of a non-array, or a word of a net
		     array, so we can address the word directly. */
		  unsigned use_word = 0;
		  ivl_expr_t word_ex = ivl_expr_oper1(expr);
		  if (word_ex) {
			  /* Some array select have been evaluated. */
			if (number_is_immediate(word_ex,IMM_WID, 0)) {
			      assert(! number_is_unknown(word_ex));
			      use_word = get_number_immediate(word_ex);
			      word_ex = 0;
			}
		  }
		  if (word_ex) return 0;

		  assert(word_ex == 0);
		  snprintf(buffer, sizeof buffer, "v%p_%u", sig, use_word);
		  result->text = strdup(buffer);
		  return 1;

	    } else {
		  /* What's left, this is the work of a var array.
		     Create the right code to handle it. */
		  unsigned use_word = 0;
		  unsigned use_word_defined = 0;
		  ivl_expr_t word_ex = ivl_expr_oper1(expr);
		  if (word_ex) {
			  /* Some array select have been evaluated. */
			if (number_is_immediate(word_ex, IMM_WID, 0)) {
			      assert(! number_is_unknown(word_ex));
			      use_word = get_number_immediate(word_ex);
			      use_word_defined = 1;
			      word_ex = 0;
			}
		  }
		  if (word_ex && (ivl_expr_type(word_ex)==IVL_EX_SIGNAL ||
		                  ivl_expr_type(word_ex)==IVL_EX_SELECT)) {
			  /* Special case: the index is a signal/select. */
			result->child = calloc(1, sizeof(struct args_info));
			if (get_vpi_taskfunc_signal_arg(result->child,
			                                word_ex)) {
			      snprintf(buffer, sizeof buffer, "&A<v%p, %s >",
			               sig, result->child->text);
			      free(result->child->text);
			} else {
			      free(result->child);
			      result->child = NULL;
			      return 0;
			}
		  } else if (word_ex) {
			/* Fallback case: Give up and evaluate expression. */
			return 0;

		  } else {
			assert(use_word_defined);
			snprintf(buffer, sizeof buffer, "&A<v%p, %u>",
			         sig, use_word);
		  }
		  result->text = strdup(buffer);
		  return 1;
	    }

	  case IVL_EX_SELECT: {
	    ivl_expr_t vexpr = ivl_expr_oper1(expr);
	    ivl_expr_t bexpr;
	    ivl_expr_t wexpr;
	    int indexed = ivl_expr_sel_type(expr) != IVL_SEL_OTHER;

	    /* An element of a local dynamic array or queue needs a persistent
	       word handle when it is a live-sampled argument. Otherwise it is
	       passed as a stack value and $monitor refuses the argument. */
	    if (cpv_elem_live_sample_ && vexpr
	        && ivl_expr_type(vexpr) == IVL_EX_SIGNAL) {
	      ivl_signal_t base_sig = ivl_expr_signal(vexpr);
	      ivl_expr_t index_expr = ivl_expr_oper2(expr);
	      if (base_sig && !ivl_signal_dimensions(base_sig)
	          && (ivl_signal_data_type(base_sig) == IVL_VT_DARRAY
	              || ivl_signal_data_type(base_sig) == IVL_VT_QUEUE)
	          && index_expr && number_is_immediate(index_expr, IMM_WID, 0)
	          && !number_is_unknown(index_expr)
	          && get_number_immediate64(index_expr) >= 0) {
	        snprintf(buffer, sizeof buffer, "&APV<v%p_0, %" PRId64 ">",
	                 base_sig, get_number_immediate64(index_expr));
	        result->text = strdup(buffer);
	        return 1;
	      }
	    }

	    /* #2745: an element of a dynamic-array or queue property reached
	     * through a nested chain (c.in.q[i]) arrives as a select over the
	     * unindexed container property, with the element index as its
	     * operand. A keyed (associative) container is not one. */
	    if (vexpr && ivl_expr_type(vexpr) == IVL_EX_PROPERTY
		&& !ivl_expr_oper1(vexpr) && ivl_expr_oper2(expr)
		&& (ivl_expr_value(expr) == IVL_VT_LOGIC
		    || ivl_expr_value(expr) == IVL_VT_BOOL
		    || ivl_expr_value(expr) == IVL_VT_STRING)
		&& expr_is_dynarray_container_(vexpr)
		&& !(receiver_container_type_(vexpr)
		     && ivl_type_queue_assoc_compat(receiver_container_type_(vexpr)))
		&& draw_cpv_arg_(result, vexpr, ivl_expr_oper2(expr), expr))
		  return 1;

	    /* An aggregate select is a value, not a signal handle with one
	     * array index. Let the object evaluator preserve every select. */
	    if (ivl_expr_value(expr) == IVL_VT_NO_TYPE)
	      return 0;

	    /* A direct VPI signal select bypasses vec4 evaluation, so it cannot
	     * apply the 2-state conversion required by a bit-valued result. */
	    if (ivl_expr_value(expr) == IVL_VT_BOOL)
	      return 0;

	    assert(vexpr);

	      /* This code is only for signals or selects. */
	    if (ivl_expr_type(vexpr) != IVL_EX_SIGNAL &&
	        ivl_expr_type(vexpr) != IVL_EX_SELECT) return 0;

	      /* If the expression is a substring expression, then
		 the xPV method of passing the argument will not work
		 and we have to resort to the default method. */
	    if (ivl_expr_value(vexpr) == IVL_VT_STRING)
		  return 0;

	      /* If the sub-expression is a DARRAY, then this select
		 is a dynamic-array word select. Handle that
		 elsewhere. */
	    if (ivl_expr_value(vexpr) == IVL_VT_DARRAY)
		  return 0;

	      /* Part select is always unsigned. If the expression is signed
	       * fallback. */
	    if (ivl_expr_signed(expr))
		  return 0;

	      /* The signal is part of an array. */
	      /* Add &APV<> code here when it is finished. */
	    bexpr = ivl_expr_oper2(expr);

              /* This is a pad operation. */
	    if (!bexpr) return 0;

	    wexpr = ivl_expr_oper1(vexpr);

	      /* If vexpr has an operand, then that operand is a word
		 index and we are taking a select from an array
		 word. This would come up in expressions like
		 "array[<word>][<part>]" where wexpr is <word> */
	    if (wexpr && number_is_immediate(wexpr, 64, 1)
		&& number_is_immediate(bexpr, 64, 1)) {
		  assert(! number_is_unknown(bexpr));
		  assert(! number_is_unknown(wexpr));
		  snprintf(buffer, sizeof buffer, "&APV<v%p, %ld, %ld, %u>",
			   ivl_expr_signal(vexpr),
			   get_number_immediate(wexpr),
			   get_number_immediate(bexpr),
			   ivl_expr_width(expr));

	    } else if (wexpr) {
		  return 0;

	      /* This is a constant bit/part select. */
	    } else if (number_is_immediate(bexpr, 64, 1)) {
		  assert(! number_is_unknown(bexpr));
		  if (indexed)
			snprintf(buffer, sizeof buffer,
			         "&PV<v%p_0, %" PRId64 ", %u, 1>",
			         ivl_expr_signal(vexpr),
			         (int64_t)get_number_immediate64(bexpr),
			         ivl_expr_width(expr));
		  else
			snprintf(buffer, sizeof buffer, "&PV<v%p_0, %" PRId64 ", %u>",
			         ivl_expr_signal(vexpr),
			         (int64_t)get_number_immediate64(bexpr),
			         ivl_expr_width(expr));

	      /* This is an indexed bit/part select. */
	    } else if (ivl_expr_type(bexpr) == IVL_EX_SIGNAL ||
	               ivl_expr_type(bexpr) == IVL_EX_SELECT) {
		    /* Special case: the base is a signal/select. */
		  result->child = calloc(1, sizeof(struct args_info));
		  if (get_vpi_taskfunc_signal_arg(result->child, bexpr)) {
			if (indexed)
			      snprintf(buffer, sizeof buffer,
			               "&PV<v%p_0, %s, %u, 1>",
			               ivl_expr_signal(vexpr), result->child->text,
			               ivl_expr_width(expr));
			else
			      snprintf(buffer, sizeof buffer,
			               "&PV<v%p_0, %s, %u>",
			               ivl_expr_signal(vexpr), result->child->text,
			               ivl_expr_width(expr));
			free(result->child->text);
		  } else {
			free(result->child);
			result->child = NULL;
			return 0;
		  }
	    } else {
		    /* Fallback case: Punt and let caller handle it. */
		  return 0;
	    }
	    result->text = strdup(buffer);
	    return 1;
	  }

	  default:
	    return 0;
      }
}

/*
 * $cast(dest, src) where dest is a class variable or a class-typed
 * property (IEEE 1800-2017 6.24.2). The generic VPI path cannot serve
 * this: the destination reaches the systf as a handle to the CONTAINING
 * class object rather than to the property, so the runtime checked the
 * wrong type and wrote to the wrong place. This lowers the whole thing
 * to opcodes instead.
 *
 * Three things it must get right, all of which the previous shortcut got
 * wrong, silently:
 *
 *   * the TYPE CHECK. The old code emitted an unconditional store and an
 *     unconditional 1, so a cast between unrelated classes reported
 *     success and installed the incompatible handle. 6.24.2 requires 0
 *     and the destination left alone.
 *   * the ELEMENT INDEX of a fixed unpacked array property. The store
 *     was emitted with a literal index selector of 0, so
 *     `$cast(p.arr[2], h)' wrote p.arr[0].
 *   * an element of a CONTAINER property -- a queue, dynamic array or
 *     associative array held in the property. The slot holds the
 *     container, not the element, so storing into the slot REPLACED the
 *     whole container with the handle: `$cast(p.q[1], h)' left p.q with
 *     size 0. (Same shape as M1C-3, on the one path that did not go
 *     through the assignment lowering.)
 *
 * Returns 0 for any destination shape it does not handle, leaving the
 * caller to fall back to the generic path.
 *
 * result_width == 0 means the statement form (no value pushed);
 * otherwise the 1/0 result is pushed onto the vec4 stack.
 */
static int draw_sv_cast_class_common_(ivl_expr_t dest, ivl_expr_t src,
                                      unsigned result_width,
                                      unsigned file_idx, unsigned lineno)
{
      ivl_signal_t base_sig = 0;
      ivl_type_t dest_type = 0;
      ivl_expr_t idx;
      int pidx;
      int is_container;
      int is_assoc;
      ivl_expr_t recv = 0;
      ivl_expr_t container = 0;
      ivl_signal_t container_sig = 0;
      int is_fixed_signal = 0;
      int is_select_signal = 0;
      int is_select_object = 0;
      int select_is_queue = 0;
      unsigned lab_fail, lab_done;
      int depth_on_fail;
      char src_type_buf[64];

      if (!(dest && src))
            return 0;
      if (ivl_expr_value(dest) != IVL_VT_CLASS)
            return 0;

      /* ivl_expr_signal() asserts on an expression that has no signal,
         so the shape has to be established BEFORE asking for one. Any
         other destination shape falls back to the generic path. */
      switch (ivl_expr_type(dest)) {
          case IVL_EX_SIGNAL:
          case IVL_EX_PROPERTY:
          case IVL_EX_SELECT:
            break;
          default:
            return 0;
      }

      if (ivl_expr_type(dest) == IVL_EX_SIGNAL) {
            base_sig = ivl_expr_signal(dest);
            if (!base_sig)
                  return 0;
            if (ivl_signal_dimensions(base_sig) != 0) {
                  ivl_type_t signal_type = ivl_signal_net_type(base_sig);
                  is_fixed_signal = 1;
                  idx = ivl_expr_oper1(dest);
                  dest_type = signal_type
                        ? ivl_type_element(signal_type) : 0;
                  if (!dest_type)
                        dest_type = signal_type;
            } else {
                  dest_type = ivl_signal_net_type(base_sig);
            }
      } else if (ivl_expr_type(dest) == IVL_EX_PROPERTY) {
              /* A property always carries its receiver as oper2, and a
                 NESTED receiver (p.inn.arr[i]) has no single signal to
                 ask for -- so drive everything off the receiver
                 expression and never reach for a signal here. */
            recv = ivl_expr_oper2(dest);
            if (!recv) {
                  base_sig = ivl_expr_signal(dest);
                  if (!base_sig)
                        return 0;
            }
            dest_type = ivl_expr_net_type(dest);
      } else {
            container = ivl_expr_oper1(dest);
            idx = ivl_expr_oper2(dest);
            if (!container || !idx)
                  return 0;

            is_container = 1;

            if (ivl_expr_type(container) == IVL_EX_SIGNAL) {
                  container_sig = ivl_expr_signal(container);
                  if (!container_sig)
                        return 0;
                  is_select_signal = 1;
            } else {
                  is_select_object = 1;
            }
            ivl_type_t container_type = is_select_signal
                  ? ivl_signal_net_type(container_sig)
                  : ivl_expr_net_type(container);
            dest_type = container_type
                  ? ivl_type_element(container_type) : 0;
            is_assoc = container_type
                  && ivl_type_base(container_type) == IVL_VT_QUEUE
                  && ivl_type_queue_assoc_compat(container_type);
            select_is_queue = container_type
                  && ivl_type_base(container_type) == IVL_VT_QUEUE;
      }

      /* Without the destination's class type there is nothing to check
         against; hand the call back rather than store unchecked. */
      if (!(dest_type && ivl_type_base(dest_type) == IVL_VT_CLASS))
            return 0;

      if (ivl_expr_type(dest) == IVL_EX_PROPERTY)
            idx = ivl_expr_oper1(dest);
      pidx = (ivl_expr_type(dest) == IVL_EX_PROPERTY)
            ? (int) ivl_expr_property_idx(dest) : 0;
      if (ivl_expr_type(dest) == IVL_EX_PROPERTY) {
            is_container = property_is_indexed_container_expr_(dest);
            is_assoc = property_is_assoc_indexed_expr_(dest);
      } else if (ivl_expr_type(dest) != IVL_EX_SELECT) {
            is_container = 0;
            is_assoc = 0;
      }

      lab_fail = local_count++;
      lab_done = local_count++;

      /* Push the destination context first where there is one, so the
         source ends up on top of the OBJECT stack for the type test in
         every shape. */
      if (ivl_expr_type(dest) == IVL_EX_PROPERTY) {
              /* The receiver may itself be a property path (p.inn.arr[i]),
                 so evaluate it rather than assuming the base signal IS
                 the receiver -- that would store into the wrong object. */
            if (recv)
                  draw_eval_object(recv);
            else
                  fprintf(vvp_out, "    %%load/obj v%p_0; $cast: receiver\n",
                          base_sig);
            depth_on_fail = 2;
            if (is_assoc) {
                  fprintf(vvp_out, "    %%prop/obj %d, 0; $cast: the map\n",
                          pidx);
                  depth_on_fail = 3;
            } else if (is_container) {
                  draw_eval_expr_into_integer(idx, 4);
                  fprintf(vvp_out, "    %%flag_set/imm 4, 0;\n");
                  fprintf(vvp_out, "    %%prop/obj %d, 0; $cast: the container\n",
                          pidx);
                  fprintf(vvp_out, "    %%pop/obj 1, 1; $cast: drop receiver\n");
            }
      } else if (is_select_object) {
            draw_eval_object(container);
            depth_on_fail = 2;
      } else {
            depth_on_fail = 1;
      }

      draw_eval_object(src);
      ivl_type_t src_type = ivl_expr_net_type(src);
      if (!src_type && ivl_expr_type(src) == IVL_EX_SIGNAL)
            src_type = ivl_signal_net_type(ivl_expr_signal(src));
      if (src_type && ivl_type_base(src_type) == IVL_VT_CLASS)
            draw_class_in_scope(src_type);
      if (src_type && ivl_type_base(src_type) == IVL_VT_CLASS)
            snprintf(src_type_buf, sizeof src_type_buf, "C%p", src_type);
      else
            snprintf(src_type_buf, sizeof src_type_buf, "C%p", dest_type);
      fprintf(vvp_out, "    %%test/class C%p, %s; $cast: 6.24.2 type check\n",
              dest_type, src_type_buf);
      fprintf(vvp_out, "    %%jmp/0xz T_%u.%u, 4;\n",
              thread_count, lab_fail);

      if (is_fixed_signal) {
            draw_eval_expr_into_integer(idx, 4);
            fprintf(vvp_out, "    %%flag_set/imm 4, 0;\n");
            note_array_signal_use(base_sig);
            fprintf(vvp_out, "    %%store/obja v%p, 4; $cast\n", base_sig);
      } else if (is_select_signal && is_assoc) {
            const char*key_kind = draw_eval_assoc_key_(idx, 0);
            fprintf(vvp_out, "    %%aa/store/sig/obj/%s v%p_0;"
                    " $cast: store assoc entry\n",
                    key_kind, container_sig);
      } else if (is_select_signal) {
            draw_eval_expr_into_integer(idx, 3);
            if (select_is_queue) {
                  fprintf(vvp_out, "    %%ix/load 5, %u, 0;\n",
                          ivl_signal_array_count(container_sig));
                  fprintf(vvp_out, "    %%store/qdar/obj v%p_0, 5;"
                          " $cast: store queue element\n", container_sig);
            } else {
                  fprintf(vvp_out, "    %%store/dar/obj v%p_0;"
                          " $cast: store darray element\n", container_sig);
            }
      } else if (is_select_object && is_assoc) {
            const char*key_kind = draw_eval_assoc_key_(idx, 0);
            fprintf(vvp_out, "    %%aa/store/obj/%s;"
                    " $cast: store nested assoc entry\n", key_kind);
            fprintf(vvp_out, "    %%pop/obj 1, 0;"
                    " $cast: drop nested map\n");
      } else if (is_select_object) {
            draw_eval_expr_into_integer(idx, 4);
            fprintf(vvp_out, "    %%set/dar/obj/obj 4;"
                    " $cast: store nested container element\n");
            fprintf(vvp_out, "    %%pop/obj 1, 0;"
                    " $cast: drop nested container\n");
      } else if (ivl_expr_type(dest) != IVL_EX_PROPERTY) {
            fprintf(vvp_out, "    %%store/obj v%p_0; $cast\n", base_sig);
      } else if (is_assoc) {
              /* The key goes on its own stack, so it may be pushed
                 after the value; the store consumes key and value and
                 leaves the map and the receiver to be dropped. */
            {     /* The shared helper pushes the key on whichever stack
                     it belongs to and names the matching store. */
                  const char*key_kind = draw_eval_assoc_key_(idx, 0);
                  fprintf(vvp_out, "    %%aa/store/obj/%s; $cast: store entry\n",
                          key_kind);
            }
            fprintf(vvp_out, "    %%pop/obj 2, 0; $cast: drop map and receiver\n");
      } else if (is_container) {
            fprintf(vvp_out, "    %%set/dar/obj/obj 4; $cast: store element\n");
            fprintf(vvp_out, "    %%pop/obj 1, 0; $cast: drop container\n");
      } else {
            if (idx) {
                  draw_eval_expr_into_integer(idx, 4);
                  fprintf(vvp_out, "    %%flag_set/imm 4, 0;\n");
                  fprintf(vvp_out, "    %%store/prop/obj %d, 4; $cast\n", pidx);
            } else {
                  fprintf(vvp_out, "    %%store/prop/obj %d, 0; $cast\n", pidx);
            }
            fprintf(vvp_out, "    %%pop/obj 1, 0; $cast: drop receiver\n");
      }
      if (result_width)
            fprintf(vvp_out, "    %%pushi/vec4 1, 0, %u; $cast: success\n",
                    result_width);
      fprintf(vvp_out, "    %%jmp T_%u.%u;\n", thread_count, lab_done);

      /* Failure: the destination is left exactly as it was (6.24.2). */
      fprintf(vvp_out, "T_%u.%u ; $cast failed\n", thread_count, lab_fail);
      fprintf(vvp_out, "    %%pop/obj %d, 0;\n", depth_on_fail);
      if (result_width) {
            fprintf(vvp_out, "    %%pushi/vec4 0, 0, %u; $cast: failure\n",
                    result_width);
      } else {
              /* Task form: 6.24.2 requires a diagnostic, because the
                 caller has no return value to inspect. */
            fprintf(vvp_out, "    %%vpi_call %u %u \"$ivl_cast_error\" {0 0 0 0};\n",
                    file_idx, lineno);
      }
      fprintf(vvp_out, "T_%u.%u ;\n", thread_count, lab_done);
      return 1;
}

static int draw_sv_cast_class_task(ivl_statement_t tnet)
{
      if (!(tnet && ivl_stmt_name(tnet)))
            return 0;
      if (strcmp(ivl_stmt_name(tnet), "$cast") != 0)
            return 0;
      if (ivl_stmt_parm_count(tnet) != 2)
            return 0;

      return draw_sv_cast_class_common_(ivl_stmt_parm(tnet, 0),
                                        ivl_stmt_parm(tnet, 1), 0,
                                        ivl_file_table_index(ivl_stmt_file(tnet)),
                                        ivl_stmt_lineno(tnet));
}

static int get_vpi_taskfunc_lvalue_arg(struct args_info *result,
                                       ivl_expr_t expr)
{
      ivl_signal_t sig = expr_signal_base_(expr);
      char buffer[4096];

      if (!sig && ivl_expr_type(expr) != IVL_EX_PROPERTY)
            return 0;

      switch (ivl_expr_type(expr)) {
	  case IVL_EX_SIGNAL:
	    if (ivl_signal_dimensions(sig) != 0)
		  return 0;
	    snprintf(buffer, sizeof buffer, "v%p_0", sig);
	    result->text = strdup(buffer);
	    return 1;

	  case IVL_EX_PROPERTY:
	    /* The root signal is the containing class handle. $cast needs
	     * the writable property handle, not that object. */
	    return get_vpi_taskfunc_signal_arg(result, expr);

	  case IVL_EX_SELECT:
	    return get_vpi_taskfunc_signal_arg(result, expr);

	  default:
	    return 0;
      }
}

/* Only synchronous built-in writers may use a handle backed by the caller's
 * stacks. The positions here identify output (including inout) arguments. */
static int vpi_arg_is_positional_output_(const char*name, unsigned arg)
{
      if (!strcmp(name, "$fscanf") || !strcmp(name, "$sscanf"))
	    return arg >= 2;
      if (!strcmp(name, "$value$plusargs") || !strcmp(name, "$ferror"))
	    return arg == 1;
      return arg == 0
	  && (!strcmp(name, "$sformat") || !strcmp(name, "$swrite")
	      || !strcmp(name, "$swriteb") || !strcmp(name, "$swriteh")
	      || !strcmp(name, "$swriteo") || !strcmp(name, "$fgets")
	      || !strcmp(name, "$fread") || !strcmp(name, "$cast")
	      || !strcmp(name, "$ivl_cast_task") || !strcmp(name, "$random")
	      || !strncmp(name, "$dist_", 6));
}

static int positional_element_vpi_type_(ivl_type_t type)
{
      switch (ivl_type_typedef_vpi_type(type)) {
	  case vpiBitTypespec:      return vpiBitVar;
	  case vpiByteTypespec:     return vpiByteVar;
	  case vpiShortIntTypespec: return vpiShortIntVar;
	  case vpiIntTypespec:      return vpiIntVar;
	  case vpiLongIntTypespec:  return vpiLongIntVar;
	  case vpiIntegerTypespec:  return vpiIntegerVar;
	  case vpiTimeTypespec:     return vpiTimeVar;
	  default:                 return vpiReg;
      }
}

static int draw_positional_output_arg_(struct args_info*arg, ivl_expr_t expr)
{
      /* Match the flags on &PE in the VVP argument grammar. */
      enum { SIGNED = 1, TWO_STATE = 2, INDEX_SIGNED = 4,
	     QUEUE = 8, BARE_QUEUE = 16, ASSOC = 32, KEY_STRING = 64,
	     KEY_OBJECT = 96, KEY_MASK = 96 };
      ivl_expr_t receiver = 0, index = 0;
      ivl_type_t container, element;
      unsigned flags = 0;
      int last = 0;
      int assoc = 0;

      if (ivl_expr_type(expr) == IVL_EX_SELECT
	  && ivl_expr_sel_type(expr) == IVL_SEL_OTHER) {
	    receiver = ivl_expr_oper1(expr);
	    index = ivl_expr_oper2(expr);
	    container = receiver_container_type_(receiver);
      } else if (ivl_expr_type(expr) == IVL_EX_PROPERTY
		 && (property_is_indexed_darray_expr_(expr)
		     || property_is_indexed_queue_expr_(expr)
		     || property_is_assoc_indexed_expr_(expr))) {
	    index = ivl_expr_oper1(expr);
	    container = property_expr_type_(expr);
	    last = property_uses_synthesized_last_index_(expr);
      } else if (ivl_expr_type(expr) == IVL_EX_SFUNC
		 && !strcmp(ivl_expr_name(expr), "$ivl_queue$last")) {
	    receiver = ivl_expr_parm(expr, 0);
	    container = receiver_container_type_(receiver);
	    last = 1;
      } else {
	    return 0;
      }
      if ((!index && !last) || !container)
	    return 0;
      if (ivl_type_base(container) == IVL_VT_QUEUE
	  && !ivl_type_queue_assoc_compat(container)) {
	    flags |= QUEUE;
	    if (receiver && ivl_expr_type(receiver) == IVL_EX_SIGNAL
		&& !ivl_expr_oper1(receiver)
		&& ivl_signal_dimensions(ivl_expr_signal(receiver)) == 0)
		  flags |= BARE_QUEUE;
      } else if (ivl_type_base(container) == IVL_VT_QUEUE
		 && ivl_type_queue_assoc_compat(container)) {
	    assoc = 1;
	    flags |= ASSOC;
	    if (receiver && ivl_expr_type(receiver) == IVL_EX_SIGNAL
		&& !ivl_expr_oper1(receiver)
		&& ivl_signal_dimensions(ivl_expr_signal(receiver)) == 0)
		  flags |= BARE_QUEUE;
      } else if (ivl_type_base(container) != IVL_VT_DARRAY) {
	    return 0;
      }

      /* Packed selects operate on the scalar element, and slices produce
       * a container. Only a whole scalar element is writable here. */
      element = ivl_type_element(container);
      if (!element || type_is_fixed_uarray_property_(element)
	  || ivl_type_base(element) != ivl_expr_value(expr))
	    return 0;
      switch (ivl_type_base(element)) {
	  case IVL_VT_BOOL:
	    flags |= TWO_STATE;
	    /* fall through */
	  case IVL_VT_LOGIC:
	    arg->vec_wid = ivl_type_packed_width(element);
	    if (!arg->vec_wid || arg->vec_wid != ivl_expr_width(expr))
		  return 0;
	    arg->positional_type = positional_element_vpi_type_(element);
	    break;
	  case IVL_VT_REAL:
	    arg->positional_type = vpiRealVar;
	    arg->vec_wid = 1;
	    break;
	  case IVL_VT_STRING:
	    arg->positional_type = vpiStringVar;
	    break;
	  default:
	    return 0;
      }

      if (receiver) {
	    draw_eval_object(receiver);
      } else {
	    ivl_signal_t sig = ivl_expr_signal(expr);
	    if (sig)
		  fprintf(vvp_out, "    %%load/obj v%p_0; output property owner\n", sig);
	    else
		  draw_eval_object(ivl_expr_oper2(expr));

	    unsigned null_lab = local_count++;
	    fprintf(vvp_out, "    %%test_nul/obj;\n");
	    fprintf(vvp_out, "    %%jmp/1 T_%u.%u, 4;\n", thread_count, null_lab);
	    fprintf(vvp_out, "    %%prop/obj %u, 0; output container\n",
		    ivl_expr_property_idx(expr));
	    fprintf(vvp_out, "    %%pop/obj 1, 1;\n");
	    fprintf(vvp_out, "T_%u.%u;\n", thread_count, null_lab);
      }

      if (last) {
	    fprintf(vvp_out, "    %%dup/obj/ref;\n");
	    fprintf(vvp_out, "    %%qsize/o;\n");
	    fprintf(vvp_out, "    %%subi 1, 0, 32;\n");
      } else if (assoc) {
	    const char*kind = draw_eval_assoc_key_(index, 0);
	    if (!strcmp(kind, "str")) {
		  flags = (flags & ~KEY_MASK) | KEY_STRING;
		  arg->positional_key_string = 1;
	    } else if (!strcmp(kind, "obj")) {
		  flags = (flags & ~KEY_MASK) | KEY_OBJECT;
		  arg->positional_key_object = 1;
		  fprintf(vvp_out, "    %%aa/copy/key/obj; capture object key\n");
	    } else {
		  flags = (flags & ~KEY_MASK) | ASSOC;
	    }
      } else {
	    draw_eval_vec4(index);
      }
      arg->positional_flags = flags | (ivl_type_signed(element) ? SIGNED : 0)
	    | ((!assoc && (last || ivl_expr_signed(index))) ? INDEX_SIGNED : 0)
	    | ((assoc && !(flags & KEY_STRING) && ivl_expr_signed(index))
	       ? INDEX_SIGNED : 0);
      arg->queue_capacity = assoc ? 0 : queue_type_max_count_(container);
      return 1;
}

/* The call site supplies a recipe handle. Only the PLA writer enters the
 * store thunk, with one full-width four-state result on its stack. */
static int draw_pla_output(ivl_statement_t net, char*label, size_t label_size)
{
      uint64_t width = 0;
      for (unsigned idx = 0; idx < ivl_stmt_lvals(net); idx += 1) {
	    ivl_lval_t lval = ivl_stmt_lval(net, idx);
	    ivl_signal_t sig = ivl_lval_sig(lval);
	    if (!sig || ivl_lval_property_idx(lval) >= 0
		|| (ivl_signal_data_type(sig) != IVL_VT_LOGIC
		    && ivl_signal_data_type(sig) != IVL_VT_BOOL)
		|| (ivl_signal_dimensions(sig) && !ivl_lval_idx(lval))
		|| ivl_lval_is_array_slice(lval) || !ivl_lval_width(lval)) {
		  fprintf(stderr, "%s:%u: sorry: %s requires a packed signal "
			  "or select in its output terms.\n",
			  ivl_stmt_file(net), ivl_stmt_lineno(net), ivl_stmt_name(net));
		  vvp_errors += 1;
		  return 0;
	    }
	    width += ivl_lval_width(lval);
      }
      if (width > INT_MAX) {
	    fprintf(stderr, "%s:%u: error: %s output width is too large.\n",
		    ivl_stmt_file(net), ivl_stmt_lineno(net), ivl_stmt_name(net));
	    vvp_errors += 1;
	    return 0;
      }

      unsigned thunk = local_count++;
      unsigned skip = local_count++;
      snprintf(label, label_size, "PLA_%u.%u", thread_count, thunk);
      fprintf(vvp_out, "%s .vpi_pla_output %" PRIu64 ", T_%u.%u;\n",
	      label, width, thread_count, thunk);
      fprintf(vvp_out, "    %%jmp T_%u.%u;\n", thread_count, skip);
      fprintf(vvp_out, "T_%u.%u ;\n", thread_count, thunk);
      store_vec4_to_lval(net, IVL_VT_LOGIC);
      fprintf(vvp_out, "    %%end;\n");
      fprintf(vvp_out, "T_%u.%u ;\n", thread_count, skip);
      return 1;
}

/* PLA sampling uses an executable recipe even for expressions that have
 * no public VPI decompilation record. */
static int draw_pla_input(ivl_statement_t net, char*label, size_t label_size)
{
      ivl_expr_t input = ivl_stmt_parm(net, 1);
      unsigned width = ivl_expr_width(input);
      if (!width || width > INT_MAX) {
	    fprintf(stderr, "%s:%u: error: %s input width is invalid.\n",
		    ivl_stmt_file(net), ivl_stmt_lineno(net), ivl_stmt_name(net));
	    vvp_errors += 1;
	    return 0;
      }
      unsigned thunk = local_count++;
      unsigned skip = local_count++;
      snprintf(label, label_size, "PLA_%u.%u", thread_count, thunk);
      fprintf(vvp_out, "%s .vpi_pla_input %u, T_%u.%u", label, width,
	      thread_count, thunk);
      for (unsigned arg = 0; arg < 2; arg += 1) {
	    ivl_event_t probe = ivl_stmt_pla_probe(net, arg);
	    if (probe)
		  fprintf(vvp_out, ", \"E_%p\"", probe);
	    else
		  fprintf(vvp_out, ", \"\"");
      }
      fprintf(vvp_out, ";\n    %%jmp T_%u.%u;\n", thread_count, skip);
      fprintf(vvp_out, "T_%u.%u ;\n", thread_count, thunk);
      draw_eval_vec4(input);
      fprintf(vvp_out, "    %%end;\nT_%u.%u ;\n", thread_count, skip);
      return 1;
}

static int draw_vpi_taskfunc_args_omit_operands_ = 0;

static void draw_vpi_taskfunc_args(const char*call_string,
				   ivl_statement_t tnet,
				   ivl_expr_t fnet,
				   unsigned parm_base,
				   const char*tf_name_override,
				   int force_value_capture,
				   const struct deferred_vpi_call_info*deferred,
				   const char*display_roles)
{
      unsigned idx;
      const char*tf_name = tf_name_override ? tf_name_override
	    : (tnet ? ivl_stmt_name(tnet) : ivl_expr_name(fnet));
      unsigned parm_count = tnet
	    ? ivl_stmt_parm_count(tnet) - parm_base
	    : ivl_expr_parms(fnet);
      unsigned ref_arg = tnet ? ivl_stmt_ref_lval_arg(tnet) : ~0U;
      int pla_async = ref_arg != ~0U && strncmp(tf_name, "$async$", 7) == 0;
      char pla_output[64], pla_input[64];
      if (ref_arg != ~0U && !draw_pla_output(tnet, pla_output, sizeof pla_output))
	    return;
      if (pla_async && !draw_pla_input(tnet, pla_input, sizeof pla_input))
	    return;

      struct args_info *args = calloc(parm_count, sizeof(struct args_info));
      int lazy_args = !force_value_capture && !deferred
	    && !is_live_sample_task_(tf_name) && vpi_args_are_lazy_(tf_name);
	/* $ivl_assert_nfa_guard(idx, guard, expr) registers the elaborated
	   predicate of one automaton guard. Only its last argument is an
	   expression handle; the two indices stay ordinary scalars. */
      int lazy_last_arg = !force_value_capture && !deferred && tf_name
	    && strcmp(tf_name, "$ivl_assert_nfa_guard") == 0;
	/* $ivl_assert_step_row(idx, row, reason, from, to, {file, line, text,
	   has_expr, expr} x n): the expression of each row is a handle too. */
      int lazy_row_expr = !force_value_capture && !deferred && tf_name
	    && strcmp(tf_name, "$ivl_assert_step_row") == 0;
	/* A failing immediate assertion's optional third argument is the
	   predicate expression handle for detail.failExpr. */
      int lazy_fail_expr = !force_value_capture && !deferred && tf_name
	    && strcmp(tf_name, "$ivl_report_immediate_assertion") == 0
	    && parm_count == 3;

      char buffer[4096];

      ivl_parameter_t par;

	/* Keep track of how much string stack this function call is
	   going to need. We'll need this for making stack references,
	   and also to clean out the stack when done. */
      unsigned vec4_stack_need = 0;
      unsigned str_stack_need = 0;
      unsigned real_stack_need = 0;
      unsigned obj_stack_need = 0;

	/* Figure out how many expressions are going to be evaluated
	   for this task call. I won't need to evaluate expressions
	   for items that are VPI objects directly. */
      for (idx = 0 ;  idx < parm_count ;  idx += 1) {
	    if (parm_base + idx == ref_arg) {
		  args[idx].text = strdup(pla_output);
		  continue;
	    }
	    if (pla_async && parm_base + idx == 1) {
		  args[idx].text = strdup(pla_input);
		  continue;
	    }
	    ivl_expr_t expr = tnet
		  ? ivl_stmt_parm(tnet, parm_base + idx)
		  : ivl_expr_parm(fnet, idx);
	    int positional_output = !force_value_capture && !deferred && !lazy_args
		  && tf_name && vpi_arg_is_positional_output_(tf_name, idx);

	    if (lazy_last_arg && idx == parm_count - 1
		&& !expr_is_class_like_(expr)
		&& (args[idx].text = draw_lazy_expr_(expr)))
	      continue;
    if (lazy_fail_expr && idx == parm_count - 1
		&& !expr_is_class_like_(expr)
		&& (args[idx].text = draw_lazy_expr_(expr)))
	      continue;
	    if (lazy_row_expr && parm_base + idx >= 5
		&& (parm_base + idx - 5) % 5 == 4
		&& !expr_is_class_like_(expr)
		&& (args[idx].text = draw_lazy_expr_(expr)))
	      continue;

	      /* A selected instance-array scope can arrive as a zero-extension
	       * select around IVL_EX_SCOPE. System-task arguments use the scope as
	       * a VPI handle (for example `$asserton(0, ifs[0])'); evaluating this
	       * wrapper as a vector loses the scope and produces a zero fallback.
	       * Strip only a padding select -- a real part-select has oper2. */
	    if (ivl_expr_type(expr) == IVL_EX_SELECT
		&& ivl_expr_oper2(expr) == 0
		&& ivl_expr_oper1(expr)
		&& ivl_expr_type(ivl_expr_oper1(expr)) == IVL_EX_SCOPE) {
		  snprintf(buffer, sizeof buffer, "S_%p",
		           ivl_expr_scope(ivl_expr_oper1(expr)));
		  args[idx].text = strdup(buffer);
		  continue;
	    }

	    if (!force_value_capture && tf_name
		&& strcmp(tf_name, "$cast") == 0 && idx == 0) {
		  if (get_vpi_taskfunc_lvalue_arg(&args[idx], expr)) {
			if (args[idx].cpv_index)
			      args[idx].stack = vec4_stack_need++;
			continue;
		  }
	    }

	    /* VPI array-word aliases support fixed arrays. Queue and dynamic-array
	     * variables have a separate VPI handle, so pass the container and its
	     * captured index to the string method for a writable word lookup. */
	    if (!force_value_capture && idx == 0
		&& tf_name && !strcmp(tf_name, "$ivl_string_method$itoa")
		&& ivl_expr_type(expr) == IVL_EX_SELECT
		&& ivl_expr_value(expr) == IVL_VT_STRING
		&& ivl_expr_oper1(expr)
		&& ivl_expr_type(ivl_expr_oper1(expr)) == IVL_EX_SIGNAL
		&& (ivl_signal_data_type(ivl_expr_signal(ivl_expr_oper1(expr)))
		      == IVL_VT_DARRAY
		    || ivl_signal_data_type(ivl_expr_signal(ivl_expr_oper1(expr)))
		      == IVL_VT_QUEUE)) {
	      ivl_expr_t address = ivl_expr_oper2(expr);
	      draw_eval_vec4(address);
	      args[idx].index_stack = vec4_stack_need++;
	      args[idx].container_word = 1;
	      args[idx].index_sign = ivl_expr_signed(address) ? 's' : 'u';
	      args[idx].index_width = ivl_expr_width(address);
	      snprintf(buffer, sizeof buffer, "v%p_0",
	               ivl_expr_signal(ivl_expr_oper1(expr)));
	      args[idx].text = strdup(buffer);
	      continue;
	    }

	    switch (ivl_expr_type(expr)) {

		    /* These expression types can be handled directly,
		       with VPI handles of their own. Therefore, skip
		       them in the process of evaluating expressions. */
		case IVL_EX_NONE:
		  /* Resolve this VVP-only symbol to a vpiNullOp expression. */
		  args[idx].text = strdup("__ivl_vpi_null_op__");
		  continue;

		case IVL_EX_ARRAY:
		  snprintf(buffer, sizeof buffer,
			   "v%p", ivl_expr_signal(expr));
		  args[idx].text = strdup(buffer);
		  continue;

		case IVL_EX_NUMBER: {
		  if (( par = ivl_expr_parameter(expr) )) {
			snprintf(buffer, sizeof buffer, "P_%p", par);
		  } else {
			args[idx].packed_type = note_packed_expr_vartype(
			      ivl_expr_net_type(expr), ivl_expr_width(expr));
			args[idx].packed_constant = args[idx].packed_type != 0;
			unsigned bit, wid = ivl_expr_width(expr);
			const char*bits = ivl_expr_bits(expr);
			char*dp;

			/* Leave room for every bit and the literal syntax. */
			size_t length = (size_t)wid + 16;
			args[idx].text = malloc(length);
			dp = args[idx].text + snprintf(args[idx].text, length, "%u'%sb",
			         wid, ivl_expr_signed(expr)? "s" : "");
			for (bit = wid ;  bit > 0 ;  bit -= 1)
			      *dp++ = bits[bit-1];
			*dp = 0;
			continue;
		  }
		  args[idx].text = strdup(buffer);
		  continue;
		}

		case IVL_EX_STRING:
		  if (( par = ivl_expr_parameter(expr) )) {
			snprintf(buffer, sizeof buffer, "P_%p", par);
			args[idx].text = strdup(buffer);

		  } else {
			size_t needed_len = strlen(ivl_expr_string(expr)) + 3;
			args[idx].text = malloc(needed_len);
			snprintf(args[idx].text, needed_len, "\"%s\"",
			         ivl_expr_string(expr));
		  }
		  continue;

		case IVL_EX_REALNUM:
		  if (( par = ivl_expr_parameter(expr) )) {
			snprintf(buffer, sizeof buffer, "P_%p", par);
			args[idx].text = strdup(buffer);
			continue;
		  }
		  break;

		case IVL_EX_ENUMTYPE:
		  snprintf(buffer, sizeof buffer, "enum%p", ivl_expr_enumtype(expr));
		  args[idx].text = strdup(buffer);
		  continue;
		case IVL_EX_EVENT:
		  snprintf(buffer, sizeof buffer, "E_%p", ivl_expr_event(expr));
		  args[idx].text = strdup(buffer);
		  continue;
		case IVL_EX_SCOPE:
		  snprintf(buffer, sizeof buffer, "S_%p", ivl_expr_scope(expr));
		  args[idx].text = strdup(buffer);
		  continue;

		case IVL_EX_SFUNC:
		  if (positional_output && draw_positional_output_arg_(&args[idx], expr)) {
			args[idx].stack = obj_stack_need++;
			if (args[idx].positional_key_string)
			      args[idx].index_stack = str_stack_need++;
			else if (args[idx].positional_key_object)
			      args[idx].index_stack = obj_stack_need++;
			else
			      args[idx].index_stack = vec4_stack_need++;
			continue;
		  }
		  if (!force_value_capture
		      && is_magic_sfunc(ivl_expr_name(expr))) {
			snprintf(buffer, sizeof buffer, "%s", ivl_expr_name(expr));
			args[idx].text = strdup(buffer);
			continue;
		  }
		  break;

	case IVL_EX_SIGNAL:
	case IVL_EX_PROPERTY:
	case IVL_EX_SELECT:
	  {
	  /* These internal methods mutate their first argument. A general array
	   * word expression would normally be passed as a temporary string value,
	   * losing the update. Capture its address now and pass a writable array
	   * word handle. This also fixes receiver-before-argument evaluation. */
	  if (!force_value_capture && idx == 0
	      && is_mutating_string_method_(tf_name)
	      && ivl_expr_type(expr) == IVL_EX_SIGNAL
	      && ivl_signal_dimensions(ivl_expr_signal(expr)) != 0
	      && ivl_signal_data_type(ivl_expr_signal(expr)) == IVL_VT_STRING
	      && ivl_expr_oper1(expr)) {
		draw_eval_vec4(ivl_expr_oper1(expr));
		args[idx].vec_flag = ivl_expr_signed(ivl_expr_oper1(expr)) ? 's' : 'u';
		args[idx].vec_wid = ivl_expr_width(ivl_expr_oper1(expr));
		args[idx].stack = vec4_stack_need++;
		args[idx].array_word_sig = ivl_expr_signal(expr);
		continue;
	  }
	  int live_sample = !force_value_capture
		&& is_live_sample_task_(tf_name);
	  if (!force_value_capture) {
		args[idx].stack = vec4_stack_need;
		/* normalize_variable_unpacked represents an unsigned index as a
		 * one-bit zero extension followed by a signed wrapper. In the IVL
		 * expression both are pad selects (no base operand). Peel only those
		 * wrappers when forming a live sampled array handle. Any real
		 * bit/part selection beneath them retains its base operand. */
		if (live_sample && ivl_expr_type(expr) == IVL_EX_SIGNAL
		    && ivl_signal_dimensions(ivl_expr_signal(expr)) != 0) {
		      ivl_expr_t outer = ivl_expr_oper1(expr);
		      ivl_expr_t inner = outer && ivl_expr_type(outer) == IVL_EX_SELECT
			    && !ivl_expr_oper2(outer) ? ivl_expr_oper1(outer) : 0;
		      ivl_expr_t word = inner && ivl_expr_type(inner) == IVL_EX_SELECT
			    && !ivl_expr_oper2(inner) ? ivl_expr_oper1(inner) : 0;
		      if (!(outer && inner && word
			    && ivl_expr_signed(outer)
			    && !ivl_expr_signed(inner)
			    && !ivl_expr_signed(word)
			    && ivl_expr_width(outer) == ivl_expr_width(inner)
			    && ivl_expr_width(inner) > ivl_expr_width(word)))
			    word = 0;
		      /* An explicit leading-zero concatenation is another lossless
		       * spelling of the same live index. Preserve the selected source;
		       * nonzero/multiple data operands still use value capture. */
		      if (word && ivl_expr_type(word) == IVL_EX_CONCAT
			  && ivl_expr_repeat(word) == 1 && ivl_expr_parms(word) == 2) {
			    ivl_expr_t zero = ivl_expr_parm(word, 0);
			    ivl_expr_t data = ivl_expr_parm(word, 1);
			    if (zero && data && number_is_immediate(zero, 64, 1)
				&& !number_is_unknown(zero)
				&& get_number_immediate64(zero) == 0)
			      word = data;
			    else
			      word = 0;
		      }
		      if (word) {
			    if (ivl_expr_type(word) == IVL_EX_SIGNAL
				|| ivl_expr_type(word) == IVL_EX_SELECT) {
				  args[idx].child = calloc(1, sizeof(struct args_info));
				  if (get_vpi_taskfunc_signal_arg(args[idx].child, word)) {
					char live[4096];
					snprintf(live, sizeof live, "&A<v%p, %s >",
						 ivl_expr_signal(expr), args[idx].child->text);
					free(args[idx].child->text);
					args[idx].text = strdup(live);
					args[idx].stack = 0;
					continue;
				  }
				  free(args[idx].child);
				  args[idx].child = NULL;
			    }
		      }
		}
		cpv_elem_live_sample_ = live_sample;
		int got = get_vpi_taskfunc_signal_arg(&args[idx], expr);
		cpv_elem_live_sample_ = 0;
		if (got) {
		      if (ivl_expr_type(expr) == IVL_EX_SELECT && !args[idx].cpv_index)
			    args[idx].packed_type = note_packed_expr_vartype(
			          ivl_expr_net_type(expr), ivl_expr_width(expr));
		      if (args[idx].vec_flag || args[idx].cpv_index)
			    vec4_stack_need += 1;
		      else
			    args[idx].stack = 0;
		      continue;
		}
		args[idx].stack = 0;
		if (positional_output
		    && draw_positional_output_arg_(&args[idx], expr)) {
		      args[idx].stack = obj_stack_need++;
		      if (args[idx].positional_key_string)
			args[idx].index_stack = str_stack_need++;
		      else if (args[idx].positional_key_object)
			args[idx].index_stack = obj_stack_need++;
		      else
			args[idx].index_stack = vec4_stack_need++;
		      continue;
		}
	  }
	  }
	  break;
		case IVL_EX_NULL:
		  snprintf(buffer, sizeof buffer, "null");
		  args[idx].text = strdup(buffer);
		  continue;
		case IVL_EX_ARRAY_PATTERN:
		    /* Unpacked aggregate constants such as array parameters are
		       represented as array-pattern expressions. They are VPI object
		       values for display formatting, not vector expressions. Keep
		       packed assignment patterns on the ordinary vector path. */
		  {
			ivl_type_t type = ivl_expr_net_type(expr);
			if (type && !ivl_type_is_packed_vector(type)
			    && (ivl_type_base(type) == IVL_VT_DARRAY
				|| ivl_type_base(type) == IVL_VT_QUEUE
				|| ivl_type_element(type)
				|| ivl_type_properties(type) > 0)) {
			      draw_eval_object(expr);
			      args[idx].vec_flag = 0;
			      args[idx].str_flag = 0;
			      args[idx].real_flag = 0;
			      args[idx].obj_flag = 1;
			      args[idx].obj_type = 0;
			      args[idx].stack = obj_stack_need;
			      obj_stack_need += 1;
			      args[idx].text = strdup("");
			      continue;
			}
		  }
		  break;
		    /* Everything else will need to be evaluated and
		       passed as a constant to the vpi task. */
		default:
		  break;
	    }

	    if (lazy_args && !expr_is_class_like_(expr)
		&& (args[idx].text = draw_lazy_expr_(expr)))
		  continue;

	    if (expr_is_class_like_(expr)) {
		  draw_eval_object(expr);
		  args[idx].vec_flag = 0;
		  args[idx].str_flag = 0;
		  args[idx].real_flag = 0;
		  args[idx].obj_flag = 1;
		  args[idx].obj_type = vpi_container_arg_type_(expr);
		  if (!args[idx].obj_type)
			args[idx].obj_type = vpi_class_arg_type_label_(expr);
		  args[idx].stack = obj_stack_need;
		  obj_stack_need += 1;
		  buffer[0] = 0;
	    } else switch (ivl_expr_value(expr)) {
		case IVL_VT_LOGIC:
		case IVL_VT_BOOL:
		  draw_eval_vec4(expr);
		  args[idx].vec_flag = ivl_expr_signed(expr)? 's' : 'u';
		  args[idx].str_flag = 0;
		  args[idx].real_flag = 0;
		  args[idx].stack = vec4_stack_need;
		  args[idx].vec_wid = ivl_expr_width(expr);
		  ivl_type_t type = ivl_expr_net_type(expr);
		  if (!type && ivl_expr_type(expr) == IVL_EX_SIGNAL)
			type = ivl_signal_net_type(ivl_expr_signal(expr));
		  if (!type)
			type = ternary_packed_struct_arg_type_(expr);
		  args[idx].packed_type = note_packed_expr_vartype(type, args[idx].vec_wid);
		  vec4_stack_need += 1;
		  buffer[0] = 0;
		  break;
		case IVL_VT_REAL:
		  draw_eval_real(expr);
		  args[idx].vec_flag = 0;
		  args[idx].str_flag = 0;
		  args[idx].real_flag = 1;
		  args[idx].stack = real_stack_need;
		  real_stack_need += 1;
		  buffer[0] = 0;
		  break;
		case IVL_VT_STRING:
		    /* Eval the string into the stack, and tell VPI
		       about the stack position. */
		  draw_eval_string(expr);
		  args[idx].vec_flag = 0;
		  args[idx].str_flag = 1;
		  args[idx].real_flag = 0;
		  args[idx].obj_flag = 0;
		  args[idx].stack = str_stack_need;
		  args[idx].real_flag = 0;
			  str_stack_need += 1;
			  buffer[0] = 0;
			  break;
		case IVL_VT_DARRAY:
		case IVL_VT_QUEUE:
		    /* A whole-container EXPRESSION (e.g. a queue slice
		       q[1:2] or a container-valued function result —
		       container signals were already handled above):
		       pass the object handle so %p can render the
		       elements instead of reading a garbage vector. */
		  draw_eval_object(expr);
		  args[idx].vec_flag = 0;
		  args[idx].str_flag = 0;
		  args[idx].real_flag = 0;
		  args[idx].obj_flag = 1;
		  args[idx].obj_type = vpi_container_arg_type_(expr);
		  args[idx].stack = obj_stack_need;
		  obj_stack_need += 1;
		  buffer[0] = 0;
		  break;
		default:
		  /* Fallback: For unsupported types (CLASS, VOID, etc.), try to
		     evaluate as vec4. This handles cases like $cast which may return
		     unexpected types but can still be evaluated to a boolean/logic value. */
		  {
			int vtype = ivl_expr_value(expr);
			int emit_warn = 1;
			/* Object-like values are lowered by draw_eval_vec4 as
			   handle-bool casts, so don't warn here. */
			if (vtype == IVL_VT_CLASS || vtype == IVL_VT_QUEUE || vtype == IVL_VT_DARRAY) {
			      emit_warn = 0;
			} else if (vtype >= 0 && vtype < (int)(sizeof warned_unsupported_vpi_arg_type)) {
			      emit_warn = !warned_unsupported_vpi_arg_type[vtype];
			      warned_unsupported_vpi_arg_type[vtype] = 1;
			}
			if (emit_warn) {
			      fprintf(stderr, "Warning: Unsupported VPI argument type %d at %s:%u; "
				              "treating as logic (further similar warnings suppressed)\n",
				              vtype, ivl_expr_file(expr), ivl_expr_lineno(expr));
			}
		  }
		  draw_eval_vec4(expr);
		  args[idx].vec_flag = ivl_expr_signed(expr)? 's' : 'u';
		  args[idx].str_flag = 0;
		  args[idx].real_flag = 0;
		  args[idx].stack = vec4_stack_need;
		  args[idx].vec_wid = ivl_expr_width(expr);
		  vec4_stack_need += 1;
		  buffer[0] = 0;
	    }
	    args[idx].text = strdup(buffer);
      }
      if (deferred) {
	    if (deferred->is_final)
		  fprintf(vvp_out, "    %%defer/final T_%u.%u, S_%p;\n",
			  thread_count, deferred->action_lab, deferred->scope);
	    else
		  fprintf(vvp_out,
			  "    %%defer/enqueue T_%u.%u, S_%p;\n",
			  thread_count, deferred->action_lab, deferred->scope);
	    fprintf(vvp_out, "    %%jmp T_%u.%u;\n",
		    thread_count, deferred->after_lab);
	    fprintf(vvp_out, "T_%u.%u ;\n",
		    thread_count, deferred->action_lab);
	    if (deferred->is_final)
		  fprintf(vvp_out, "    %%defer/final/key %ld, %u;\n",
			  deferred->source_id, deferred->result);
	    else
		  fprintf(vvp_out, "    %%defer/enqueue/key %ld, %u;\n",
			  deferred->source_id, deferred->result);
      }

      fprintf(vvp_out, "%s", call_string);

      for (idx = 0 ;  idx < parm_count ;  idx += 1) {
	    struct args_info*ptr;

	    if (!draw_vpi_taskfunc_args_omit_operands_) {
	    if (args[idx].array_word_sig) {
		  unsigned pos = vec4_stack_need - args[idx].stack - 1;
		  fprintf(vvp_out, ", &A<v%p, S<%u,vec4,%c%u> >",
		          args[idx].array_word_sig, pos,
		          args[idx].vec_flag, args[idx].vec_wid);
	    } else if (args[idx].positional_type) {
		  unsigned object = obj_stack_need - args[idx].stack - 1;
		  unsigned index = args[idx].positional_key_string
			? str_stack_need - args[idx].index_stack - 1
			: args[idx].positional_key_object
			? obj_stack_need - args[idx].index_stack - 1
			: vec4_stack_need - args[idx].index_stack - 1;
		  fprintf(vvp_out, ", &PE<%u, %u, %d, %u, %u, %" PRIu64 ">",
			  object, index, args[idx].positional_type,
			  args[idx].vec_wid, args[idx].positional_flags,
			  args[idx].queue_capacity);
	    } else if (args[idx].str_flag) {
		    /* If this is a stack reference, then
		       calculate the stack depth and use that to
		       generate the completed string. */
		  unsigned pos = str_stack_need - args[idx].stack - 1;
		  fprintf(vvp_out, ", S<%u,str>",pos);
	    } else if (args[idx].obj_flag) {
		  unsigned pos = obj_stack_need - args[idx].stack - 1;
		  if (args[idx].obj_type) {
			fprintf(vvp_out, ", S<%u,obj,%s>", pos, args[idx].obj_type);
		  } else {
			fprintf(vvp_out, ", S<%u,obj>", pos);
		  }
	    } else if (args[idx].real_flag) {
		  unsigned pos = real_stack_need - args[idx].stack - 1;
		  fprintf(vvp_out, ", W<%u,r>",pos);
	    } else if (args[idx].cpv_index) {
		  unsigned pos = vec4_stack_need - args[idx].stack - 1;
		  fprintf(vvp_out, ", %s, S<%u,vec4,%c%u>>", args[idx].text,
		          pos, args[idx].cpv_index_sign,
		          args[idx].cpv_index_width);
	    } else if (args[idx].vec_flag) {
		  unsigned pos = vec4_stack_need - args[idx].stack - 1;
		  char sign_flag = args[idx].vec_flag;
		  unsigned wid = args[idx].vec_wid;
		  fprintf(vvp_out, ", S<%u,vec4,%c%u", pos, sign_flag, wid);
		  if (args[idx].packed_type)
			fprintf(vvp_out, ",PT_%p", args[idx].packed_type);
		  fputc('>', vvp_out);
	    } else if (args[idx].packed_type) {
		  fprintf(vvp_out, ", %s<%s, PT_%p>",
		          args[idx].packed_constant ? "&PC" : "&PS", args[idx].text,
		          args[idx].packed_type);
	    } else {
		  fprintf(vvp_out, ", %s", args[idx].text);
	    }
	    if (args[idx].container_word) {
		  unsigned pos = vec4_stack_need - args[idx].index_stack - 1;
		  fprintf(vvp_out, ", S<%u,vec4,%c%u>", pos,
		          args[idx].index_sign, args[idx].index_width);
	    }
	    }

	    free(args[idx].text);
	    free(args[idx].obj_type);
	      /* Free the nested children. */
	    ptr = args[idx].child;
	    while (ptr != NULL) {
		struct args_info*tptr = ptr;
		ptr = ptr->child;
		free(tptr);
	    }
      }

      free(args);

      fprintf(vvp_out, " {%u %u %u %u",
              vec4_stack_need, real_stack_need, str_stack_need, obj_stack_need);
	/* IEEE 1800-2017/2023 21.2.1: display argument roles ('f' format
	 * literal, 's' string value, 'v' ordinary value) follow the stack
	 * counts. Untagged calls, including hand-written VVP, keep the
	 * historical rendering. */
      if (display_roles && display_roles[0])
	    fprintf(vvp_out, " \"%s\"", display_roles);
      fprintf(vvp_out, "};\n");

      if (deferred) {
	    fprintf(vvp_out, "    %%end;\n");
	    fprintf(vvp_out, "T_%u.%u ;\n",
		    thread_count, deferred->after_lab);
      }
}

void draw_vpi_task_call(ivl_statement_t tnet)
{
      unsigned parm_count = ivl_stmt_parm_count(tnet);
      const char *command = "error";
      const char *task_name = ivl_stmt_name(tnet);

      if (draw_sv_cast_class_task(tnet))
            return;

      /* VPI exposes $cast as a system function even when its return value is
         discarded. Route statement-form calls through a private task callback
         so the runtime can report an invalid assignment without diagnosing
         function-form failures. */
      if (task_name && strcmp(task_name, "$cast") == 0)
            task_name = "$ivl_cast_task";

      switch (ivl_stmt_sfunc_as_task(tnet)) {
	  case IVL_SFUNC_AS_TASK_ERROR:
	    command = "%vpi_call";
	    break;
	  case IVL_SFUNC_AS_TASK_WARNING:
	    command = "%vpi_call/w";
	    break;
	  case IVL_SFUNC_AS_TASK_IGNORE:
	    command = "%vpi_call/i";
	    break;
      }

      if (parm_count == 0) {
            fprintf(vvp_out, "    %s %u %u \"%s\" {0 0 0 0};\n", command,
                    ivl_file_table_index(ivl_stmt_file(tnet)),
                    ivl_stmt_lineno(tnet), task_name);
      } else {
	    char call_string[1024];
	    snprintf(call_string, sizeof(call_string),
		     "    %s %u %u \"%s\"", command,
		     ivl_file_table_index(ivl_stmt_file(tnet)),
                     ivl_stmt_lineno(tnet), task_name);
	    draw_vpi_taskfunc_args(call_string, tnet, 0, 0, task_name, 0, 0,
				   ivl_stmt_display_roles(tnet));
      }
}

int draw_vpi_deferred_call(ivl_statement_t tnet, unsigned parm_base,
			   const char*task_name, long source_id,
			   ivl_scope_t scope, int is_final, unsigned result)
{
      unsigned total = tnet ? ivl_stmt_parm_count(tnet) : 0;

      if (!tnet || !task_name || source_id <= 0 || !scope
	  || parm_base > total
	  || (strcmp(task_name, "$display") != 0
	      && strcmp(task_name, "$error") != 0)) {
	    fprintf(stderr, "%s:%u: error: malformed deferred VPI action; "
		    "no action was emitted.\n",
		    tnet ? ivl_stmt_file(tnet) : "<internal>",
		    tnet ? ivl_stmt_lineno(tnet) : 0);
	    vvp_errors += 1;
	    return 1;
      }

      /* Validate the complete list before emitting any evaluation code. A
	 deferred marker rejected here must leave every source-thread stack
	 untouched. Fixed unpacked arrays still need a value-copy representation;
	 dynamic arrays, queues and class handles already use owned vvp_object_t
	 stack payloads and are safe to snapshot. */
      for (unsigned idx = parm_base ; idx < total ; idx += 1) {
	    ivl_expr_t expr = ivl_stmt_parm(tnet, idx);
	    int supported = expr != 0;
	    if (supported && ivl_expr_type(expr) == IVL_EX_ARRAY)
		  supported = 0;
	    if (supported && ivl_expr_type(expr) == IVL_EX_SIGNAL) {
		  ivl_signal_t sig = ivl_expr_signal(expr);
		  if (sig && ivl_signal_dimensions(sig) != 0)
			supported = 0;
	    }
	    if (supported) {
		  switch (ivl_expr_value(expr)) {
		      case IVL_VT_LOGIC:
		      case IVL_VT_BOOL:
		      case IVL_VT_REAL:
		      case IVL_VT_STRING:
		      case IVL_VT_DARRAY:
		      case IVL_VT_QUEUE:
		      case IVL_VT_CLASS:
			break;
		      default:
			switch (ivl_expr_type(expr)) {
			    case IVL_EX_NONE:
			    case IVL_EX_NULL:
			    case IVL_EX_ENUMTYPE:
			    case IVL_EX_EVENT:
			    case IVL_EX_SCOPE:
				break;
			    default:
				supported = 0;
				break;
			}
			break;
		  }
	    }
	    if (!supported) {
		  fprintf(stderr, "%s:%u: error: deferred %s argument %u "
			  "has an unsupported capture shape; no argument was "
			  "evaluated and no action was emitted.\n",
			  ivl_stmt_file(tnet), ivl_stmt_lineno(tnet), task_name,
			  idx - parm_base + 1);
		  vvp_errors += 1;
		  return 1;
	    }
      }

      struct deferred_vpi_call_info deferred;
      deferred.source_id = source_id;
      deferred.result = result;
      deferred.scope = scope;
      deferred.action_lab = local_count++;
      deferred.after_lab = local_count++;
      deferred.is_final = is_final != 0;

      /* The compiler tags every marker argument; the action thunk only
	 carries the source action actuals, so start at parm_base
	 (IEEE 1800-2017/2023 16.4.2). */
      const char*display_roles = ivl_stmt_display_roles(tnet);
      if (display_roles) {
	    size_t roles_len = strlen(display_roles);
	    display_roles += parm_base < roles_len ? parm_base : roles_len;
	    if (!*display_roles) display_roles = 0;
      }

      char call_string[1024];
      snprintf(call_string, sizeof(call_string),
	       "    %%vpi_call %u %u \"%s\"",
	       ivl_file_table_index(ivl_stmt_file(tnet)),
	       ivl_stmt_lineno(tnet), task_name);
      draw_vpi_taskfunc_args(call_string, tnet, 0, parm_base, task_name,
			     1, &deferred, display_roles);
      return 0;
}

/* Function form: the same lowering, plus the 1/0 result. */
static int draw_sv_cast_class_func(ivl_expr_t fnet)
{
      const char*name = ivl_expr_name(fnet);
      if (!(name && strcmp(name, "$cast") == 0))
            return 0;
      if (ivl_expr_parms(fnet) != 2)
            return 0;

      return draw_sv_cast_class_common_(ivl_expr_parm(fnet, 0),
                                        ivl_expr_parm(fnet, 1),
                                        ivl_expr_width(fnet),
                                        ivl_file_table_index(ivl_expr_file(fnet)),
                                        ivl_expr_lineno(fnet));
}

static void draw_vpi_func_ref_args_(const char*call_string, ivl_expr_t fnet)
{
      int saved = draw_vpi_taskfunc_args_omit_operands_;
      draw_vpi_taskfunc_args_omit_operands_ = 1;
      draw_vpi_taskfunc_args(call_string, 0, fnet, 0, 0, 0, 0, 0);
      draw_vpi_taskfunc_args_omit_operands_ = saved;
}

void draw_vpi_func_call(ivl_expr_t fnet)
{
      char call_string[1024];
      char label[64];

      if (vpi_force_func_label_exists_(fnet)) {
	    snprintf(call_string, sizeof(call_string),
		     "    %%vpi_func_ref %s",
		     vpi_sfunc_label_(fnet, label, sizeof label));
	    draw_vpi_func_ref_args_(call_string, fnet);
	    return;
      }

      if (draw_sv_cast_class_func(fnet))
            return;

      vpi_force_func_label_note_(fnet);

      snprintf(call_string, sizeof(call_string),
	       "%s %%vpi_func %u %u \"%s\" %u",
	       vpi_sfunc_label_(fnet, label, sizeof label),
	       ivl_file_table_index(ivl_expr_file(fnet)),
	       ivl_expr_lineno(fnet), ivl_expr_name(fnet),
	       ivl_expr_width(fnet));

      draw_vpi_taskfunc_args(call_string, 0, fnet, 0, 0, 0, 0, 0);
}

void draw_vpi_rfunc_call(ivl_expr_t fnet)
{
      char call_string[1024];
      char label[64];

      if (vpi_force_func_label_exists_(fnet)) {
	    snprintf(call_string, sizeof(call_string),
		     "    %%vpi_func_ref/r %s",
		     vpi_sfunc_label_(fnet, label, sizeof label));
	    draw_vpi_func_ref_args_(call_string, fnet);
	    return;
      }

      vpi_force_func_label_note_(fnet);

      snprintf(call_string, sizeof(call_string),
	       "%s %%vpi_func/r %u %u \"%s\"",
	       vpi_sfunc_label_(fnet, label, sizeof label),
	       ivl_file_table_index(ivl_expr_file(fnet)),
	       ivl_expr_lineno(fnet), ivl_expr_name(fnet));

      draw_vpi_taskfunc_args(call_string, 0, fnet, 0, 0, 0, 0, 0);
}

void draw_vpi_sfunc_call(ivl_expr_t fnet)
{
      char call_string[1024];
      char label[64];

      if (vpi_force_func_label_exists_(fnet)) {
	    snprintf(call_string, sizeof(call_string),
		     "    %%vpi_func_ref/s %s",
		     vpi_sfunc_label_(fnet, label, sizeof label));
	    draw_vpi_func_ref_args_(call_string, fnet);
	    return;
      }

      vpi_force_func_label_note_(fnet);

      snprintf(call_string, sizeof(call_string),
	       "%s %%vpi_func/s %u %u \"%s\"",
	       vpi_sfunc_label_(fnet, label, sizeof label),
	       ivl_file_table_index(ivl_expr_file(fnet)),
	       ivl_expr_lineno(fnet), ivl_expr_name(fnet));

      draw_vpi_taskfunc_args(call_string, 0, fnet, 0, 0, 0, 0, 0);
}
