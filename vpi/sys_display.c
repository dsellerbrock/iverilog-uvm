/*
 * Copyright (c) 1999-2026 Stephen Williams (steve@icarus.com)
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

# include  "sys_priv.h"
# include  <assert.h>
# include  <string.h>
# include  <errno.h>
# include  <ctype.h>
# include  <stdio.h>
# include  <stdlib.h>
# include  <math.h>
# include  "ivl_alloc.h"

// Flag to enable better compatibility with other simulators
static unsigned compatible_flag = 0;

static void check_command_line_args(void)
{
      struct t_vpi_vlog_info vlog_info;

      vpi_get_vlog_info(&vlog_info);

      for (int idx = 0 ;  idx < vlog_info.argc ;  idx += 1) {
	    if (strcmp(vlog_info.argv[idx],"-compatible") == 0) {
		  compatible_flag = 1;

	    }
      }
}

/* Printf wrapper to handle both MCD/FD */
static PLI_INT32 my_mcd_printf(PLI_UINT32 mcd, const char *fmt, ...)
{
      int r = 0;

      va_list ap;
      va_start(ap, fmt);

      if (IS_MCD(mcd)) {
	    r = vpi_mcd_vprintf(mcd, fmt, ap);
      } else {
	    FILE *fp = vpi_get_file(mcd);
	    if (fp) r = vfprintf(fp, fmt, ap);
      }

      va_end(ap);
      return r;
}

static void my_mcd_rawwrite(PLI_UINT32 mcd, const char*buf, size_t count)
{
      if (IS_MCD(mcd)) {
	    vpip_mcd_rawwrite(mcd, buf, count);
      } else {
	    FILE*fp = vpi_get_file(mcd);
	    if (fp) {
		  while (count > 0) {
			size_t rc = fwrite(buf, 1, count, fp);
			if (rc == 0) break;
			count -= rc;
			buf += rc;
		  }
	    }
      }
}

struct timeformat_info_s timeformat_info = { 0, 0, 0, 20 };

struct strobe_cb_info {
      const char*name;
      char*filename;
      int lineno;
      int default_format;
      vpiHandle scope;
      vpiHandle*items;
      unsigned nitems;
      unsigned fd_mcd;
	/* Per-argument roles from the compiler ('f' format literal, 's' string
	 * value, 'v' ordinary value), or null for an untagged call
	 * (IEEE 1800-2017/2023 21.2.1). */
      char*roles;
	/* The file variants consume their descriptor before the item array is
	 * built, so their roles start one argument later. */
      unsigned roles_base;
};

static char display_role_at(const struct strobe_cb_info*info, unsigned idx)
{
      if (!info->roles) return 0;
      idx += info->roles_base;
      if (strlen(info->roles) <= idx) return 0;
      return info->roles[idx];
}

/*
 * The number of decimal digits needed to represent a
 * nr_bits binary number is floor(nr_bits*log_10(2))+1,
 * where log_10(2) = 0.30102999566398....  and I approximate
 * this transcendental number as 146/485, to avoid the vagaries
 * of floating-point.  The smallest nr_bits for which this
 * approximation fails is 2621,
 * 2621*log_10(2)=789.9996, but (2621*146+484)/485=790 (exactly).
 * In cases like this, all that happens is we allocate one
 * unneeded char for the output.  I add a "L" suffix to 146
 * to make sure the computation is done as long ints, otherwise
 * on a 16-bit int machine (allowed by ISO C) we would mangle
 * this computation for bit-length of 224.  I'd like to put
 * in a test for nr_bits < LONG_MAX/146, but don't know how
 * to fail, other than crashing.
 *
 * In an April 2000 thread in comp.unix.programmer, with subject
 * "integer -> string", I <LRDoolittle@lbl.gov> give the 28/93
 * approximation, but overstate its accuracy: that version first
 * fails when the number of bits is 289, not 671.
 *
 * This result does not include space for a trailing '\0', if any.
*/
__inline__ static int calc_dec_size(int nr_bits, int is_signed)
{
	int r;
	if (is_signed) --nr_bits;
	r = (nr_bits * 146L + 484) / 485;
	if (is_signed) ++r;
	return r;
}

static int vpi_get_dec_size(vpiHandle item)
{
	return calc_dec_size(
		vpi_get(vpiSize, item),
		vpi_get(vpiSigned, item)==1
	);
}

static void array_from_iterator(struct strobe_cb_info*info, vpiHandle argv)
{
      if (argv) {
	    vpiHandle item;
	    unsigned nitems = 1;
	    vpiHandle*items = malloc(sizeof(vpiHandle));
	    items[0] = vpi_scan(argv);
	    if (items[0] == 0) {
		  free(items);
		  info->nitems = 0;
		  info->items  = 0;
		  return;
	    }

	    for (item = vpi_scan(argv) ;  item ;  item = vpi_scan(argv)) {
		  items = realloc(items, (nitems+1)*sizeof(vpiHandle));
		  items[nitems] = item;
		  nitems += 1;
	    }

	    info->nitems = nitems;
	    info->items = items;

      } else {
	    info->nitems = 0;
	    info->items = 0;
      }
}

static int get_default_format(const char *name)
{
    int default_format;

    switch(name[ strlen(name)-1 ]){
	/*  (f)writE/(f)strobE or (f)monitoR or (f)displaY or sformaT/sformatF */
    case 'e':
    case 'r':
    case 't':
    case 'f':
    case 'y': default_format = vpiDecStrVal; break;
    case 'h': default_format = vpiHexStrVal; break;
    case 'o': default_format = vpiOctStrVal; break;
    case 'b': default_format = vpiBinStrVal; break;
    default:
	default_format = -1;
	assert(0);
    }

    return default_format;
}

/* Build the format using the variables that control how the item will
 * be printed. This is used in error messages and directly by the e/f/g
 * format codes (minus the enclosing <>). The user needs to free the
 * returned string. */
static char * format_as_string(int ljust, int plus, int ld_zero, int width,
                               int prec, char fmt)
{
  char buf[256];
  unsigned int size = 0;

  /* Do not remove/change the "<" without also changing the e/f/g format
   * code below! */
  buf[size++] = '<';
  buf[size++] = '%';
  if (ljust == 1) buf[size++] = '-';
  if (plus == 1) buf[size++] = '+';
  if (ld_zero == 1) buf[size++] = '0';
  if (width != -1)
    size += sprintf(&buf[size], "%d", width);
  if (prec != -1)
    size += sprintf(&buf[size], ".%d", prec);
  if (fmt) buf[size++] = fmt;
  /* The same goes here ">"! */
  buf[size++] = '>';
  buf[size] = '\0';
  return strdup(buf);
}

static void get_time(char *rtn, const char *value, int prec,
                     PLI_INT32 time_units)
{
  int shift = time_units - timeformat_info.units;

  /* Strip any leading zeros, but leave a single zero. */
  while (value[0] == '0' && value[1] != '\0') value += 1;
  /* We need to scale the number up. */
  if (shift >= 0) {
    strcpy(rtn, value);
    /* Shift only non-zero values. */
    while (shift > 0 && value[0] != '0') {
      strcat(rtn, "0");
      shift -= 1;
    }
    if (prec > 0) strcat(rtn, ".");
    while (prec > 0) {
      strcat(rtn, "0");
      prec -= 1;
    }

  /* We need to scale the number down. */
  } else {
    int len = strlen(value);
    int head = len + shift;
    int tail;
    /* We have digits to the left of the decimal point. */
    if (head > 0) {
      strncpy(rtn, value, head);
      *(rtn+head) = '\0';
      if (prec > 0) {
        strcat(rtn, ".");
        strncat(rtn, &value[head], prec);
        tail = prec + shift;
        while (tail > 0) {
          strcat(rtn, "0");
          tail -= 1;
        }
      }
    /* All digits are to the right of the decimal point. */
    } else {
      strcpy(rtn, "0");
      if (prec > 0) strcat(rtn, ".");
      /* Add leading zeros as needed. */
      head = -head;
      if (head > prec) head = prec;
      while (head > 0) {
        strcat(rtn, "0");
        head -= 1;
      }
      /* Add digits from the value if they fit. */
      tail = prec + len + shift;
      if (tail > 0) {
        strncat(rtn, value, tail);
        /* Add trailing zeros to fill out the precision. */
        tail = prec + shift + 1 - len;
        while (tail > 0) {
          strcat(rtn, "0");
          tail -= 1;
        }
      }
    }
  }

  strcat(rtn, timeformat_info.suff);
}

static void get_time_real(char *rtn, double value, int prec,
                          PLI_INT32 time_units)
{
  /* Scale the value from its time units to the format time units. */
  if (time_units >= timeformat_info.units) {
    value *= pow(10.0, time_units - timeformat_info.units);
  } else {
    value /= pow(10.0, timeformat_info.units - time_units);
  }
  sprintf(rtn, "%0.*f%s", prec, value, timeformat_info.suff);
}

struct p_array_range {
  int left;
  int right;
};

static char* format_p_value_depth(vpiHandle item, int depth,
                                  int64_t *active_ids);
static char* format_p_value(vpiHandle item)
{
  int64_t active_ids[64] = {0};
  return format_p_value_depth(item, 0, active_ids);
}

static void format_p_memory_dimension(vpiHandle item,
                                      const struct p_array_range *ranges,
                                      unsigned dimensions, unsigned dimension,
                                      size_t offset, char **acc, size_t *used,
                                      int *first, int depth,
                                      int64_t *active_ids)
{
  int left = ranges[dimension].left;
  int right = ranges[dimension].right;
  int step = left <= right ? 1 : -1;
  int low = left < right ? left : right;
  size_t dimension_size = (size_t)((int64_t)(left <= right ? right : left) - low) + 1;
  for (int index = left;; index += step) {
    size_t coordinate = (size_t)((int64_t)index - low);
    size_t next = offset * dimension_size + coordinate;
    if (dimension + 1 < dimensions) {
      int sub_first = 1;
      *acc = realloc(*acc, *used + (*first ? 0 : 2) + 3);
      if (!*first) { strcpy(*acc + *used, ", "); *used += 2; }
      strcpy(*acc + *used, "'{"); *used += 2;
      format_p_memory_dimension(item, ranges, dimensions, dimension + 1,
                                next, acc, used, &sub_first, depth,
                                active_ids);
      *acc = realloc(*acc, *used + 2);
      strcpy(*acc + *used, "}"); *used += 1;
      *first = 0;
    } else {
      /* NEXT is the row-major flat position (IEEE 1800-2023 21.4.3). */
      vpiHandle word = sys_array_word(item, (PLI_INT32)next);
      if (word) {
        char *value = format_p_value_depth(word, depth + 1, active_ids);
        size_t value_length = strlen(value);
        *acc = realloc(*acc, *used + (*first ? 0 : 2) + value_length + 2);
        if (!*first) { strcpy(*acc + *used, ", "); *used += 2; }
        strcpy(*acc + *used, value); *used += value_length;
        free(value);
        *first = 0;
      }
    }
    if (index == right) break;
  }
}

/*
 * SV %p (IEEE 1800-2017 21.2.1.7): pretty-print a value using assignment-
 * pattern notation. Returns a malloc'd NUL-terminated string; the caller
 * frees it. Recurses into arrays/queues/dynamic/associative arrays so
 * nested aggregates format element-by-element. Leaf values format by their
 * natural element type: integral in decimal, real via %g, string quoted.
 *
 * This replaced an earlier hand-rolled handler that asked every element
 * for vpiStringVal, which rendered integral elements as raw ASCII bytes
 * (e.g. the value 99 came out as the character 'c') and hit an
 * unimplemented get_word(string) path for queue/dynamic-array elements,
 * so integral aggregates printed empty or garbage.
 */
/* Quote a string as a legal SystemVerilog string literal for %p. The
   associative-array renderer in vvp uses the same escaping rules. */
static char* quote_p_string(const char*value)
{
  size_t len = 0;
  const unsigned char *p;
  for (p = (const unsigned char *)value; *p; p += 1) {
    if (*p == '"' || *p == '\\') len += 2;
    else if (*p >= 32 && *p <= 126) len += 1;
    else len += 4;
  }
  char *out = malloc(len + 3);
  char *q = out;
  *q++ = '"';
  for (p = (const unsigned char *)value; *p; p += 1) {
    if (*p == '"' || *p == '\\') {
      *q++ = '\\';
      *q++ = (char)*p;
    } else if (*p >= 32 && *p <= 126) {
      *q++ = (char)*p;
    } else {
      snprintf(q, 5, "\\%03o", (unsigned)*p);
      q += 4;
    }
  }
  *q++ = '"';
  *q = '\0';
  return out;
}

/* Return true when KEY is a reserved Verilog or SystemVerilog keyword. */
static int sv_keyword_is_reserved(const char*key)
{
  static const char kw[] =
    " accept_on alias always always_comb always_ff always_latch and assert assign"
    " assume automatic before begin bind bins binsof bit break buf bufif0 bufif1 "
    "byte case casex casez cell chandle checker class clocking cmos config const "
    "constraint context continue cover covergroup coverpoint cross deassign "
    "default defparam design disable dist do edge else end endcase endchecker "
    "endconfig endclass endclocking endfunction endgenerate endgroup endinterface"
    " endmodule endpackage endprimitive endprogram endproperty endspecify "
    "endsequence endtable endtask enum event eventually expect export extends "
    "extern final first_match for foreach force forever fork forkjoin function "
    "generate genvar global highz0 highz1 if iff ifnone ignore_bins illegal_bins "
    "implies implements import incdir include initial inout input inside instance"
    " int integer interconnect interface intersect join join_any join_none large "
    "let liblist library local localparam logic longint macromodule matches "
    "medium modport module nand negedge nettype new nexttime nmos nor "
    "noshowcancelled not notif0 notif1 null or output package packed parameter "
    "pmos posedge primitive priority program property protected pull0 pull1 "
    "pulldown pullup pulsestyle_onevent pulsestyle_ondetect pure rand randc "
    "randcase randsequence rcmos real realtime ref reg reject_on release repeat "
    "restrict return rnmos rpmos rtran rtranif0 rtranif1 s_always s_eventually "
    "s_nexttime s_until s_until_with scalared sequence shortint shortreal "
    "showcancelled signed small soft solve specify specparam static string strong"
    " strong0 strong1 super supply0 supply1 sync_accept_on sync_reject_on table "
    "tagged task this throughout time timeprecision timeunit tran tranif0 tranif1"
    " tri tri0 tri1 triand trior trireg type typedef union unique unique0 "
    "unsigned until until_with untyped use uwire var vectored virtual void wait "
    "wait_order wand weak weak0 weak1 while wildcard wire with within wone wor "
    "xnor xor ";
  size_t n;
  const char *p;
  if (!key || !key[0]) return 0;
  n = strlen(key);
  p = kw;
  while ((p = strstr(p, key)) != 0) {
    if (p > kw && p[-1] == ' ' && p[n] == ' ') return 1;
    p += n;
  }
  return 0;
}

/* A string index is printed bare only when it is a simple identifier that
   is not a reserved keyword; other string keys need quotes and escapes to
   form a legal assignment pattern. */
static int assoc_string_key_is_bare(const char*key)
{
  if (!key || !key[0]) return 0;
  /* Reserved words, including the assignment-pattern `default' label, must
     stay quoted so they cannot be confused with syntax. */
  if (sv_keyword_is_reserved(key)) return 0;
  for (size_t i = 0; key[i]; i += 1) {
    unsigned char ch = (unsigned char)key[i];
    int alpha = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
    int digit = ch >= '0' && ch <= '9';
    if (i == 0 ? !(alpha || ch == '_') : !(alpha || digit || ch == '_'))
      return 0;
  }
  return 1;
}

static char* format_p_value_depth(vpiHandle item, int depth,
                                  int64_t *active_ids)
{
  if (depth > 32) return strdup("...");
  active_ids[depth] = 0;
  s_vpi_value value;
  PLI_INT32 itype = sys_object_vpi_type(item);

  const char *packed = vpip_format_packed_p(item);
  if (packed) return strdup(packed);

  /* vpiArrayVar (queues, dynamic and associative arrays) is an alias of
     vpiRegArray, so this one test covers packed-reg fixed arrays (vpiMemory)
     and all SV dynamic containers. */
  if (itype == vpiRegArray || itype == vpiNetArray || itype == vpiMemory) {
    PLI_INT32 atype = vpi_get(vpiArrayType, item);
    int is_assoc = (atype == vpiAssocArray);
    char *acc = strdup("'{");
    size_t used = strlen(acc);
    int first = 1;
    vpiHandle iter = 0;
    vpiHandle left = 0, right = 0;
    PLI_INT32 index = 0, right_index = 0, step = 0;
    /* VPI memory iteration is in numeric index order. A fixed array's
       assignment-pattern order is instead its declared left-to-right
       order, which is descending for a range such as [2:0]. */
    if ((itype == vpiMemory || itype == vpiNetArray) && !is_assoc) {
      vpiHandle range_iter = vpi_iterate(vpiRange, item);
      struct p_array_range *ranges = 0;
      unsigned dimensions = 0;
      vpiHandle range;
      while (range_iter && (range = vpi_scan(range_iter)) != 0) {
        ranges = realloc(ranges, (dimensions + 1) * sizeof *ranges);
        s_vpi_value bound;
        vpiHandle left_bound = vpi_handle(vpiLeftRange, range);
        vpiHandle right_bound = vpi_handle(vpiRightRange, range);
        bound.format = vpiIntVal;
        vpi_get_value(left_bound, &bound);
        ranges[dimensions].left = bound.value.integer;
        bound.format = vpiIntVal;
        vpi_get_value(right_bound, &bound);
        ranges[dimensions].right = bound.value.integer;
        dimensions += 1;
      }
      if (dimensions > 1) {
        format_p_memory_dimension(item, ranges, dimensions, 0, 0,
                                  &acc, &used, &first, depth, active_ids);
        free(ranges);
        acc = realloc(acc, used + 2);
        strcpy(acc + used, "}");
        return acc;
      }
      free(ranges);
      left = vpi_handle(vpiLeftRange, item);
      right = vpi_handle(vpiRightRange, item);
      if (left && right) {
        s_vpi_value bound;
        bound.format = vpiIntVal;
        vpi_get_value(left, &bound);
        index = bound.value.integer;
        bound.format = vpiIntVal;
        vpi_get_value(right, &bound);
        right_index = bound.value.integer;
        step = index <= right_index ? 1 : -1;
      }
    }
    if (!step) iter = vpi_iterate(vpiMemoryWord, item);
    if (iter) {
      vpiHandle word;
      word = vpi_scan(iter);
      while (word) {
        char *key = 0;
        if (is_assoc) {
          /* The element's vpiName is its associative key text. */
          char *kn = vpi_get_str(vpiName, word);
          if (kn) {
            if (vpip_assoc_string_index(item) && !assoc_string_key_is_bare(kn))
              key = quote_p_string(kn);
            else
              key = strdup(kn);
          }
        }
        char *ev = format_p_value_depth(word, depth + 1, active_ids);
        size_t klen = key ? strlen(key) + 1 /* ':' */ : 0;
        size_t elen = strlen(ev);
        acc = realloc(acc, used + (first ? 0 : 2) + klen + elen + 2);
        if (!first) { strcpy(acc + used, ", "); used += 2; }
        if (key) { used += (size_t)sprintf(acc + used, "%s:", key); }
        strcpy(acc + used, ev); used += elen;
        free(ev);
        free(key);
        first = 0;
        word = vpi_scan(iter);
      }
    } else if (step) {
      for (;;) {
        vpiHandle word = vpi_handle_by_index(item, index);
        if (!word) break;
        char *ev = format_p_value_depth(word, depth + 1, active_ids);
        size_t elen = strlen(ev);
        acc = realloc(acc, used + (first ? 0 : 2) + elen + 2);
        if (!first) { strcpy(acc + used, ", "); used += 2; }
        strcpy(acc + used, ev); used += elen;
        free(ev);
        first = 0;
        if (index == right_index) break;
        index += step;
      }
    }
    if (is_assoc) {
      const char *def = vpip_assoc_default_p(item);
      if (def) {
        size_t dlen = strlen(def) + 8 /* "default:" */;
        acc = realloc(acc, used + (first ? 0 : 2) + dlen + 2);
        if (!first) { strcpy(acc + used, ", "); used += 2; }
        used += (size_t)sprintf(acc + used, "default:%s", def);
        first = 0;
      }
    }
    /* Ensure room for the closing brace and NUL — for an empty container no
       in-loop realloc ran, so acc is still just the "'{" from strdup. */
    acc = realloc(acc, used + 2);
    strcpy(acc + used, "}");
    return acc;
  }

  /* A class/struct object: render as '{member:value, ...} by iterating its
     properties. Covers a scalar object-backed unpacked struct and an element
     of an object array (which would otherwise fall through to the integral
     path below and, for an array element, abort the decimal formatter). A
     null handle has no live members and prints "null". */
  if (itype == vpiClassVar || itype == vpiVirtualInterfaceVar) {
    /* A null handle still enumerates its member *declarations*, so the member
       iterator alone cannot distinguish null from a live object. Query the
       handle's truth value first: vpiIntVal is 0 for a null class handle and 1
       for a live one (an object-backed unpacked struct is never null). */
    value.format = vpiIntVal;
    vpi_get_value(item, &value);
    if (value.format == vpiIntVal && value.value.integer == 0)
      return strdup("null");

    /* Object-backed structs and unions expose their assignment-pattern
       rendering directly. This lets tagged unions select only the active
       alternative (and render a void alternative without an artificial
       value) while leaving ordinary class-member iteration unchanged. */
    value.format = vpiStringVal;
    vpi_get_value(item, &value);
    if (value.format == vpiStringVal && value.value.str
        && value.value.str[0] == '\'' && value.value.str[1] == '{')
      return strdup(value.value.str);
    /* A null class member reports the descriptive string "null" through
       vpiStringVal. It is a handle value, not a string literal. */
    if (value.format == vpiStringVal && value.value.str
        && strcmp(value.value.str, "null") == 0)
      return strdup("null");
    /* A live virtual interface handle is also a handle value, not a
       string literal; print its description without quotes. */
    if (itype == vpiVirtualInterfaceVar
        && value.format == vpiStringVal && value.value.str)
      return strdup(value.value.str);

    int64_t object_id = vpi_get64(vpiObjId, item);
    if (object_id <= 0) {
      s_vpi_value id_value = {};
      id_value.format = vpiObjTypeVal;
      vpi_get_value(item, &id_value);
      if (id_value.format == vpiObjTypeVal && id_value.value.misc)
        object_id = (int64_t)(uintptr_t)id_value.value.misc;
    }
    int pushed_id = 0;
    if (object_id > 0) {
      for (int i = 0; i < depth; i += 1) {
        if (active_ids[i] == object_id)
          return strdup("...");
      }
      if (!vpip_format_p_push_id((long long)object_id))
        return strdup("...");
      active_ids[depth] = object_id;
      pushed_id = 1;
    }

    vpiHandle iter = vpi_iterate(vpiMember, item);
    if (iter) {
      char *acc = strdup("'{");
      size_t used = strlen(acc);
      int first = 1;
      vpiHandle mem;
      while ((mem = vpi_scan(iter)) != 0) {
        /* vpi_get_str() returns a shared buffer that formatting the value
           (an associative array's keys, for one) overwrites; copy it. */
        char *nm = vpi_get_str(vpiName, mem);
        if (nm) nm = strdup(nm);
        char *ev = format_p_value_depth(mem, depth + 1, active_ids);
        size_t nlen = nm ? strlen(nm) + 1 /* ':' */ : 0;
        size_t elen = strlen(ev);
        acc = realloc(acc, used + (first ? 0 : 2) + nlen + elen + 2);
        if (!first) { strcpy(acc + used, ", "); used += 2; }
        if (nm) { used += (size_t)sprintf(acc + used, "%s:", nm); }
        strcpy(acc + used, ev); used += elen;
        free(ev);
        free(nm);
        first = 0;
      }
      acc = realloc(acc, used + 2);
      strcpy(acc + used, "}");
      active_ids[depth] = 0;
      if (pushed_id) vpip_format_p_pop_id();
      return acc;
    }
    active_ids[depth] = 0;
    if (pushed_id) vpip_format_p_pop_id();
    /* The object is live (the null test above already returned "null") but
       this handle does not support member iteration — e.g. a thread
       object-stack handle for a dynamic-array / queue element `da[i]`. Fall
       through to the leaf string path, whose vpiDecStrVal fetch returns the
       object's `'{...}` rendering from the shared renderer. */
  }

  /* Leaf value. Discover the natural element format, then render it the way
     SV %p does for that kind. */
  value.format = vpiObjTypeVal;
  vpi_get_value(item, &value);

  if (value.format == vpiRealVal) {
    char buf[64];
    snprintf(buf, sizeof buf, "%g", value.value.real);
    return strdup(buf);
  }

  if (value.format == vpiStringVal) {
    const char *sv = value.value.str ? value.value.str : "";
    return quote_p_string(sv);
  }

  /* Integral (or anything else): print in decimal. vpiDecStrVal is
     right-justified with leading spaces, so skip them for %p. */
  value.format = vpiDecStrVal;
  vpi_get_value(item, &value);
  const char *numeric = (value.format != vpiSuppressVal && value.value.str)
                      ? value.value.str : "?";
  while (*numeric == ' ') numeric += 1;
  return strdup(numeric);
}

/* Convert a one-dimensional array of 8-bit elements to its byte string in
   declared range order. Returns NULL when ARG is not such an array. */
static char *format_byte_array(vpiHandle arg)
{
  vpiHandle left = vpi_handle(vpiLeftRange, arg);
  vpiHandle right = vpi_handle(vpiRightRange, arg);
  if (!left || !right) {
    if (left) vpi_free_object(left);
    if (right) vpi_free_object(right);
    return 0;
  }
  int is_byte_array = 1;
  struct sys_flat_array flat;
  sys_flat_array_init(&flat, arg);
  if (flat.ndims) is_byte_array = 0;
  sys_flat_array_free(&flat);
  if (!is_byte_array) {
    vpi_free_object(left);
    vpi_free_object(right);
    return 0;
  }
  s_vpi_value bound;
  bound.format = vpiIntVal;
  vpi_get_value(left, &bound);
  PLI_INT32 left_index = bound.value.integer;
  bound.format = vpiIntVal;
  vpi_get_value(right, &bound);
  PLI_INT32 right_index = bound.value.integer;
  vpi_free_object(left);
  vpi_free_object(right);
  PLI_INT32 step = left_index <= right_index ? 1 : -1;
  PLI_INT32 count = vpi_get(vpiSize, arg);
  size_t used = 0;
  size_t capacity = 1;
  char *array_string = malloc(capacity);
  array_string[0] = '\0';
  for (PLI_INT32 offset = 0; offset < count; ++offset) {
    PLI_INT32 index = left_index + offset * step;
    vpiHandle word = vpi_handle_by_index(arg, index);
    if (!word || vpi_get(vpiSize, word) != 8) {
      free(array_string);
      return 0;
    }
    s_vpi_value value;
    value.format = vpiIntVal;
    vpi_get_value(word, &value);
    if (value.format != vpiIntVal) {
      free(array_string);
      return 0;
    }
    if (used + 2 > capacity) {
      capacity *= 2;
      array_string = realloc(array_string, capacity);
    }
    array_string[used++] = (char)value.value.integer;
    array_string[used] = '\0';
  }
  return array_string;
}

static unsigned int get_format_char(char **rtn, int ljust, int plus,
                                    int ld_zero, int width, int prec,
                                    char fmt, const struct strobe_cb_info *info,
                                    unsigned int *idx)
{
  s_vpi_value value;
  char *result, *fmtb;
  unsigned int size;
  unsigned int ini_size = 512;  /* The initial size of the buffer. */

  /* Make sure the width fits in the initial buffer. */
  assert(width >= -1);
  if ((unsigned int)(width+1) > ini_size) ini_size = width + 1;

  /* The default return value is the full format. */
  result = malloc(ini_size*sizeof(char));
  fmtb = format_as_string(ljust, plus, ld_zero, width, prec, fmt);
  strcpy(result, fmtb);
  size = strlen(result) + 1; /* fallback value if errors */
  switch (fmt) {

    case '\0':
      vpi_printf("WARNING: %s:%d: a single %% at the end of format string "
                 "%s%s will be displayed as '%%'.\n",
                 info->filename, info->lineno, info->name, fmtb);
      // fallthrough
    case '%':
      if (ljust != 0  || plus != 0 || ld_zero != 0 || width != -1 ||
          prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      strcpy(result, "%");
      size = strlen(result) + 1;
      break;

    case 'b':
    case 'B':
    case 'o':
    case 'O':
    case 'h':
    case 'H':
    case 'x':
    case 'X':
      *idx += 1;
      if (plus != 0 || prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        switch (fmt) {
          case 'b':
          case 'B':
            value.format = vpiBinStrVal;
            break;
          case 'o':
          case 'O':
            value.format = vpiOctStrVal;
            break;
          case 'h':
          case 'H':
          case 'x':
          case 'X':
            value.format = vpiHexStrVal;
            break;
        }
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
          result[0] = '\0';
          size = 1;
        } else {
          unsigned free_flag = 0;
          char *cp = value.value.str;
          if (vpip_is_system_verilog_mode()) {
            if (width != -1 || ld_zero == 1) {
              /* Keep auto-sized zeros for Icarus's existing %-width extension. */
              if (ljust == 0 || ld_zero == 1)
                while (*cp == '0' && *(cp+1) != '\0') cp++;
            }
            if (ljust == 0 && width > 0) {
              unsigned swidth = strlen(cp);
              if ((signed)swidth < width) {
                unsigned pad = (unsigned)width - swidth;
                char *padded = malloc((width+1)*sizeof(char));
                memset(padded, '0', pad);
                strcpy(padded+pad, cp);
                cp = padded;
                free_flag = 1;
              }
            }
          } else if (ld_zero == 1) {
            unsigned swidth = strlen(value.value.str);
            if (width == -1) while (*cp == '0' && *(cp+1) != '\0') cp++;
            else if (ljust == 0 && (signed)swidth < width) {
              unsigned pad = (unsigned)width - swidth;
              cp = malloc((width+1)*sizeof(char));
              memset(cp, '0', pad);
              strcpy(cp+pad, value.value.str);
              free_flag = 1;
            } else if (ljust != 0) {
              while (*cp == '0' && *(cp+1) != '\0') cp++;
            }
          }

          /* If a width was not given, use a width of zero. */
          if (width == -1) width = 0;

          /* If the default buffer is too small, make it big enough. */
          size = strlen(cp) + 1;
          if ((signed)size < (width+1)) size = width+1;
          if (size > ini_size) result = realloc(result, size*sizeof(char));

          if (ljust == 0) sprintf(result, "%*s", width, cp);
          else sprintf(result, "%-*s", width, cp);
          if (free_flag) free(cp);
          size = strlen(result) + 1;
        }
      }
      break;

    case 'c':
    case 'C':
      *idx += 1;
      if (plus != 0 || prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        value.format = vpiIntVal;
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          char ch = value.value.integer;

          /* If the width is less than one then use a width of one. */
          if (width < 1) width = 1;
          size = width + 1;
          assert(size <= ini_size);

          if (ljust == 0) {
            if (width > 1) {
              memset(result, (ld_zero == 1 ? '0': ' '), width-1);
            }
            result[width-1] = ch;
          } else {
            result[0] = ch;
            if (width > 1) {
              memset(result+1, ' ', width-1);
            }
          }
          result[width] = '\0';
        }
      }
      break;

    case 'd':
    case 'D':
      *idx += 1;
      if (prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        value.format = vpiDecStrVal;
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          unsigned pad = 0;
          unsigned swidth = strlen(value.value.str) +
                            (value.value.str[0] == '-' ? 0 : (unsigned)plus);
          char *tbuf, *cpb, *cp = value.value.str;

          /* Allocate storage and calculate the pad if needed. */
          if (ljust == 0 && ld_zero == 1 && (signed)swidth < width) {
            tbuf = malloc((width+1)*sizeof(char));
            pad = (unsigned)width - swidth;
          } else {
            tbuf = malloc((swidth+1)*sizeof(char));
          }
          cpb = tbuf;

          /* Insert the sign if needed. */
          if (plus == 1 && *cp != '-') {
            *cpb = '+';
            cpb += 1;
          } else if (*cp == '-') {
            *cpb = '-';
            cpb += 1;
            cp += 1;
          }

          /* Now add padding if it is needed and then add the value. */
          memset(cpb, '0', pad);
          strcpy(cpb+pad, cp);

          /* If a width was not given, use the default, unless we have a
           * leading zero (width of zero). Because the width of a real in
           * Icarus is 1 the string length will set the width of a real
           * displayed using %d. */
          if (width == -1) {
            width = (ld_zero == 1) ? 0 : vpi_get_dec_size(info->items[*idx]);
          }

          /* If the default buffer is too small make it big enough. */
          size = strlen(tbuf) + 1;
          if ((signed)size < (width+1)) size = width+1;
          if (size > ini_size) result = realloc(result, size*sizeof(char));

          if (ljust == 0) sprintf(result, "%*s", width, tbuf);
          else sprintf(result, "%-*s", width, tbuf);
          free(tbuf);
          size = strlen(result) + 1;
        }
      }
      break;

    case 'e':
    case 'E':
    case 'f':
    case 'F':
    case 'g':
    case 'G':
      *idx += 1;
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        value.format = vpiRealVal;
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          char *cp = fmtb;

          if (fmt == 'F') {
            while (*cp != 'F') cp++;
            *cp = 'f';
          }
          while (*cp != '>') cp++;
          *cp = '\0';

          /* If the default buffer is too small make it big enough.
           *
           * This should always give enough space. The maximum double
           * is approximately 1.8*10^308 this means we could need 310
           * characters plus the precision. We'll use 320 to give some
           * extra buffer space. The initial buffers size should work
           * for most cases, but to be safe we add the precision to
           * the maximum size (think %6.300f when passed 1.2*10^308). */
          size = width + 1;
          if (size < 320) size = 320;
          size += prec;
          if (size > ini_size) result = realloc(result, size*sizeof(char));
#if !defined(__GNUC__)
		  if (isnan(value.value.real))
			  sprintf(result, "%s", "nan");
		  else
			  sprintf(result, fmtb+1, value.value.real);
#else
          sprintf(result, fmtb+1, value.value.real);
#endif
          size = strlen(result) + 1;
        }
      }
      break;

    case 'l':
    case 'L':
      if (plus != 0 || prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (width == -1) width = 0;

      {
        vpiHandle module = info->scope;
        while (module) {
          const char *type = vpi_get_str(vpiType, module);
          if (type && !strcmp(type, "vpiModule")) break;
          module = vpi_handle(vpiScope, module);
        }
        const char *library = module ? vpi_get_str(vpiLibrary, module) : 0;
        // vpi_get_str uses a shared buffer for both properties.
        char *library_copy = library ? strdup(library) : 0;
        const char *cell = module ? vpi_get_str(vpiCell, module) : 0;
        char *binding;

        if (library_copy && cell) {
          size_t binding_size = strlen(library_copy) + strlen(cell) + 2;
          binding = malloc(binding_size);
          snprintf(binding, binding_size, "%s.%s", library_copy, cell);
        } else {
          binding = strdup("");
        }
        free(library_copy);

        size = strlen(binding) + 1;
        if ((signed)size < (width+1)) size = width+1;
        if (size > ini_size) result = realloc(result, size*sizeof(char));

        if (ljust == 0) sprintf(result, "%*s", width, binding);
        else sprintf(result, "%-*s", width, binding);
        free(binding);
      }
      size = strlen(result) + 1;
      break;

    case 'm':
    case 'M':
      if (plus != 0 || prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      /* If a width was not given, use a width of zero. */
      if (width == -1) width = 0;

      {
        const char *cp = vpi_get_str(vpiFullName, info->scope);
        /* If the default buffer is too small, make it big enough. */
        size = strlen(cp) + 1;
        if ((signed)size < (width+1)) size = width+1;
        if (size > ini_size) result = realloc(result, size*sizeof(char));

        if (ljust == 0) sprintf(result, "%*s", width, cp);
        else sprintf(result, "%-*s", width, cp);
      }
      size = strlen(result) + 1;
      break;

    case 's':
    case 'S':
      /* Strings are not numeric and are not zero filled, so %08s => %8s. */
      *idx += 1;
      if (plus != 0 || prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        vpiHandle arg = info->items[*idx];
        PLI_INT32 type = vpi_get(vpiType, arg);
        char *owned_string = 0;
        int use_min_width = 0;
        switch (type) {
          case vpiConstant:
          case vpiParameter: {
            PLI_INT32 const_type = vpi_get(vpiConstType, arg);
            use_min_width = const_type == vpiBinaryConst
                          || const_type == vpiOctConst
                          || const_type == vpiDecConst
                          || const_type == vpiHexConst
                          || const_type == vpiStringConst;
            break;
          }
          case vpiSysFuncCall: {
            PLI_INT32 func_type = vpi_get(vpiFuncType, arg);
            use_min_width = func_type == vpiIntFunc
                          || func_type == vpiTimeFunc
                          || func_type == vpiSizedFunc
                          || func_type == vpiSizedSignedFunc;
            break;
          }
          case vpiNet:
          case vpiNetBit:
          case vpiReg:
          case vpiRegBit:
          case vpiIntegerVar:
          case vpiBitVar:
          case vpiByteVar:
          case vpiShortIntVar:
          case vpiIntVar:
          case vpiLongIntVar:
          case vpiTimeVar:
          case vpiMemoryWord:
          case vpiBitSelect:
          case vpiPartSelect:
          case vpiIndexedPartSelect:
            use_min_width = 1;
            break;
          default:
            break;
        }
        if (type == vpiRegArray || type == vpiNetArray || type == vpiMemory) {
          char *array_string = format_byte_array(arg);
          if (array_string) {
            value.format = vpiStringVal;
            value.value.str = array_string;
            owned_string = array_string;
          } else {
            value.format = vpiSuppressVal;
          }
        } else {
          value.format = vpiStringVal;
          vpi_get_value(arg, &value);
        }
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          if (width == -1) {
            /* VPI string conversion strips leading NUL bytes from integral
               values and string constants. Use the converted text without
               implicit padding for integral values and string constants. */
            if (ld_zero == 1 || use_min_width) width = 0;
            else width = (vpi_get(vpiSize, info->items[*idx])+7) / 8;
          }
          /* If the default buffer is too small make it big enough. */
          size = strlen(value.value.str) + 1;
          if ((signed)size < (width+1)) size = width+1;
          if (size > ini_size) result = realloc(result, size*sizeof(char));
          if (ljust == 0) sprintf(result, "%*s", width, value.value.str);
          else sprintf(result, "%-*s", width, value.value.str);
          size = strlen(result) + 1;
        }
        free(owned_string);
      }
      break;

    case 't':
    case 'T':
      *idx += 1;
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        PLI_INT32 type;

        /* Get the argument type and value. */
        type = vpi_get(vpiType, info->items[*idx]);
        if (((type == vpiConstant || type == vpiParameter) &&
             vpi_get(vpiConstType, info->items[*idx]) == vpiRealConst) ||
            type == vpiRealVar || (type == vpiSysFuncCall &&
             vpi_get(vpiFuncType, info->items[*idx]) == vpiRealFunc)) {
          value.format = vpiRealVal;
        } else {
          value.format = vpiDecStrVal;
        }
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          char *tbuf, *prev_suff = 0;
          PLI_INT32 time_units = vpi_get(vpiTimeUnit, info->scope);

          if (plus != 0) {
              /* Icarus-specific extension to print out time units.
               * It is needed by vhdlpp to correctly implement time'image(). */
              PLI_INT32 time_prec = vpi_get(vpiTimePrecision, info->scope);

              /* We are about to override the suffix string set with $timeformat(),
               * therefore we need to restore it after the call. */
              prev_suff = timeformat_info.suff;

              if (time_units < -12)
                  timeformat_info.suff = strdup(" fs");
              else if (time_units < -9)
                  timeformat_info.suff = strdup(" ps");
              else if (time_units < -6)
                  timeformat_info.suff = strdup(" ns");
              else if (time_units < -3)
                  timeformat_info.suff = strdup(" us");
              else if (time_units < 0)
                  timeformat_info.suff = strdup(" ms");
              else
                  timeformat_info.suff = strdup(" s");

              /* Adjust shift for get_time(), so the number indeed matches the unit */
              time_units += (3 + (time_units % 3)) % 3 + (time_prec - time_units);
          }

          unsigned swidth, free_flag = 0;
          unsigned suff_len = strlen(timeformat_info.suff);
          char *cp;

          /* The 512 (513-1 for EOL) is more than enough for any double
           * value (309 digits plus a decimal point maximum). Because of
           * scaling this could be larger. For decimal values you can
           * have an arbitrary value so you can overflow the buffer, but
           * for now we will assume the user will use this as intended
           * (pass a time variable or the result of a time function). */
          tbuf = malloc((513+suff_len)*sizeof(char));
          if (prec == -1) prec = timeformat_info.prec;
          if (value.format == vpiRealVal) {
            get_time_real(tbuf, value.value.real, prec, time_units);
          } else {
            get_time(tbuf, value.value.str, prec, time_units);
          }
          cp = tbuf;
          swidth = strlen(tbuf);

          if (plus != 0) {
              /* Restore the previous suffix string, overridden by
               * a vhdlpp-specific $sformatf() call. */
              free(timeformat_info.suff);
              timeformat_info.suff = prev_suff;
          }

          if (ld_zero == 1) {
            /* No leading zeros are created by this conversion so just make
             * the width 0 for this case. */
            if (width == -1) width = 0;
            /* Pad with leading zeros. */
            else if (ljust == 0 && (signed)swidth < width) {
              unsigned pad = (unsigned)width - swidth;
              cp = malloc((width+1)*sizeof(char));
              memset(cp, '0', pad);
              strcpy(cp+pad, tbuf);
              free_flag = 1;
            }
          }
          if (width == -1) width = timeformat_info.width;

          /* If the default buffer is too small make it big enough. */
          size = strlen(tbuf) + 1;
          if ((signed)size < (width+1)) size = width+1;
          if (size > ini_size) result = realloc(result, size*sizeof(char));

          if (ljust == 0) sprintf(result, "%*s", width, cp);
          else sprintf(result, "%-*s", width, cp);
          if (free_flag) free(cp);
          free(tbuf);
          size = strlen(result) + 1;
        }
      }
      break;

    case 'u':
    case 'U':
      *idx += 1;
      if (ljust != 0  || plus != 0 || ld_zero != 0 || width != -1 ||
          prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        value.format = vpiVectorVal;
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          PLI_INT32 veclen, word, byte;
          char *cp;

          veclen = (vpi_get(vpiSize, info->items[*idx])+31)/32;
          size = veclen * 4 + 1;
          /* If the default buffer is too small, make it big enough. */
          if (size > ini_size) result = realloc(result, size*sizeof(char));
          cp = result;
          for (word = 0; word < veclen; word += 1) {
            PLI_INT32 bits = value.value.vector[word].aval &
                   ~value.value.vector[word].bval;
#ifdef WORDS_BIGENDIAN
            for (byte = 3; byte >= 0; byte -= 1) {
#else
            for (byte = 0; byte <= 3; byte += 1) {
#endif
              *cp = (bits >> byte*8) & 0xff;
              cp += 1;
            }
          }
          *cp = '\0';
        }
      }
      /* size is defined above! We can't use strlen here since this can
       * be a binary string (can contain NULLs). */
      break;

    case 'v':
    case 'V':
      *idx += 1;
      if (plus != 0 || prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        value.format = vpiStrengthVal;
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          char tbuf[4], *rbuf;
          PLI_INT32 nbits;
          int bit;

          /* If a width was not given use a width of zero. */
          if (width == -1) width = 0;
          nbits = vpi_get(vpiSize, info->items[*idx]);
          /* This is 4 chars for all but the last bit (strength + "_")
           * which only needs three chars (strength), but then you need
           * space for the EOS '\0', so it is just number of bits * 4. */
          size = nbits*4;
          rbuf = malloc(size*sizeof(char));
          if ((signed)size < (width+1)) size = width+1;
          if (size > ini_size) result = realloc(result, size*sizeof(char));
          strcpy(rbuf, "");
          for (bit = nbits-1; bit >= 0; bit -= 1) {
            vpip_format_strength(tbuf, &value, bit);
            strcat(rbuf, tbuf);
	    if (bit > 0) strcat(rbuf, "_");
          }
          if (ljust == 0) sprintf(result, "%*s", width, rbuf);
          else sprintf(result, "%-*s", width, rbuf);
          free(rbuf);
          size = strlen(result) + 1;
        }
      }
      break;

    case 'z':
    case 'Z':
      *idx += 1;
      size = strlen(result) + 1; /* fallback value if errors */
      if (ljust != 0  || plus != 0 || ld_zero != 0 || width != -1 ||
          prec != -1) {
        vpi_printf("WARNING: %s:%d: invalid format %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      }
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        value.format = vpiVectorVal;
        vpi_get_value(info->items[*idx], &value);
        if (value.format == vpiSuppressVal) {
          vpi_printf("WARNING: %s:%d: incompatible value for %s%s.\n",
                     info->filename, info->lineno, info->name, fmtb);
        } else {
          PLI_INT32 veclen, word, elem, bits, byte;
          char *cp;

          veclen = (vpi_get(vpiSize, info->items[*idx])+31)/32;
          size = 2 * veclen * 4 + 1;
          /* If the default buffer is too small, make it big enough. */
          if (size > ini_size) result = realloc(result, size*sizeof(char));
          cp = result;
          for (word = 0; word < veclen; word += 1) {
            /* Write the aval followed by the bval in endian order. */
            for (elem = 0; elem < 2; elem += 1) {
              bits = *(&value.value.vector[word].aval+elem);
#ifdef WORDS_BIGENDIAN
              for (byte = 3; byte >= 0; byte -= 1) {
#else
              for (byte = 0; byte <= 3; byte += 1) {
#endif
                *cp = (bits >> byte*8) & 0xff;
                cp += 1;
              }
            }
          }
          *cp = '\0';
        }
      }
      /* size is defined above! We can't use strlen here since this can
       * be a binary string (can contain NULLs). */
      break;

    case 'p':
    case 'P':
      /* SV %p: pretty-print. For arrays/queues iterate elements; for scalars
         fall through to string representation. */
      *idx += 1;
      if (*idx >= info->nitems) {
        vpi_printf("WARNING: %s:%d: missing argument for %s%s.\n",
                   info->filename, info->lineno, info->name, fmtb);
      } else {
        char *pv = format_p_value(info->items[*idx]);
        size = strlen(pv) + 1;
        if (size > ini_size) result = realloc(result, size * sizeof(char));
        strcpy(result, pv);
        free(pv);
        size = strlen(result) + 1;
      }
      break;

    default:
      vpi_printf("ERROR: %s:%d: unknown format %s%s.\n",
                 info->filename, info->lineno, info->name, fmtb);
      vpi_control(vpiFinish, 1);
      size = strlen(result) + 1;
      break;
  }
  free(fmtb);
  /* We can't use strdup here since %u and %z can insert NULL
   * characters into the stream. */
  *rtn = malloc(size*sizeof(char));
  memcpy(*rtn, result, size);
  free(result);
  return size - 1;
}

/* We can't use the normal str functions on the return value since
 * %u and %z can insert NULL characters into the stream. */
static unsigned int get_format(char **rtn, char *fmt,
                               const struct strobe_cb_info *info, unsigned int *idx)
{
  char *cp = fmt;
  unsigned int size;

  *rtn = strdup("");
  size = 1;
  while (*cp) {
    size_t cnt = strcspn(cp, "%");

    if (cnt > 0) {
      *rtn = realloc(*rtn, (size+cnt)*sizeof(char));
      memcpy(*rtn+size-1, cp, cnt);
      size += cnt;
      cp += cnt;
    } else {
      int ljust = 0, plus = 0, ld_zero = 0, width = -1, prec = -1;
      char *result;

      cp += 1;
      while ((*cp == '-') || (*cp == '+')) {
        if (*cp == '-') ljust = 1;
        else plus = 1;
        cp += 1;
      }
      if (*cp == '0') {
        ld_zero = 1;
        cp += 1;
      }
      if (isdigit((int)*cp)) width = strtoul(cp, &cp, 10);
      if (*cp == '.') {
        cp += 1;
        prec = strtoul(cp, &cp, 10);
      }
      cnt = get_format_char(&result, ljust, plus, ld_zero, width, prec, *cp,
                            info, idx);
      *rtn = realloc(*rtn, (size+cnt)*sizeof(char));
      memcpy(*rtn+size-1, result, cnt);
      free(result);
      size += cnt;
      if (*cp) cp += 1;
    }
  }
  *(*rtn+size-1) = '\0';
  return size - 1;
}

static unsigned int get_numeric(char **rtn, const struct strobe_cb_info *info,
                                vpiHandle item)
{
  int size, min;
  s_vpi_value val;

  val.format = info->default_format;
  vpi_get_value(item, &val);
  if (val.format == vpiSuppressVal) {
    vpi_printf("WARNING: %s:%d: incompatible value for %s.\n",
               info->filename, info->lineno, info->name);
    *rtn = strdup("");
    return 0;
  }

  switch(info->default_format){
    case vpiDecStrVal:
      size = vpi_get_dec_size(item);
	/* -1 can be represented as a one bit signed value. This returns
	 * a size of 1 which is too small for the -1 string value so make
	 * the string width the minimum display width. */
      min = strlen(val.value.str);
      if (size < min) size = min;
      *rtn = malloc((size+1)*sizeof(char));
      sprintf(*rtn, "%*s", size, val.value.str);
      break;
    default:
      *rtn = strdup(val.value.str);
  }

  return strlen(*rtn);
}

/* In many places we can't use the normal str functions since %u and %z
 * can insert NULL characters into the stream. */
static char *get_display(unsigned int *rtnsz, const struct strobe_cb_info *info)
{
  char *result, *fmt, *rtn, *func_name;
  const char *cresult;
  s_vpi_value value;
  unsigned int idx, size, width;
  char buf[256];

  rtn = strdup("");
  size = 1;
  for  (idx = 0; idx < info->nitems; idx += 1) {
    vpiHandle item = info->items[idx];

    char role = display_role_at(info, idx);

    switch (vpi_get(vpiType, item)) {

      case vpiConstant:
      case vpiParameter:
        if (vpi_get(vpiConstType, item) == vpiStringConst
            && (role == 'f' || role == 0)) {
          value.format = vpiStringVal;
          vpi_get_value(item, &value);
          fmt = strdup(value.value.str);
          width = get_format(&result, fmt, info, &idx);
          free(fmt);
        } else if (vpi_get(vpiConstType, item) == vpiStringConst
                   && role == 's') {
	      /* A string value is data, not a format string. */
          value.format = vpiStringVal;
          vpi_get_value(item, &value);
          result = strdup(value.value.str);
          width = strlen(result);
        } else if (vpi_get(vpiConstType, item) == vpiRealConst) {
          value.format = vpiRealVal;
          vpi_get_value(item, &value);
#if !defined(__GNUC__)
		  if (compatible_flag)
			  sprintf(buf, "%g", value.value.real);
		  else {
			  if (value.value.real == 0.0 || value.value.real == -0.0)
				  sprintf(buf, "%.05f", value.value.real);
			  else
				  sprintf(buf, "%#g", value.value.real);
		  }
#else
          sprintf(buf, compatible_flag ? "%g" : "%#g", value.value.real);
#endif
          result = strdup(buf);
          width = strlen(result);
        } else {
          width = get_numeric(&result, info, item);
        }
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, result, width);
        free(result);
        break;

      case vpiNet:
      case vpiReg:
      case vpiBitVar:
      case vpiByteVar:
      case vpiShortIntVar:
      case vpiIntVar:
      case vpiLongIntVar:
      case vpiIntegerVar:
      case vpiEnumVar:
      case vpiTimeVar:
      case vpiPackedArrayVar:
      case vpiBitSelect:
      case vpiPartSelect:
      case vpiIndexedPartSelect:
        width = get_numeric(&result, info, item);
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, result, width);
        free(result);
        break;

      case vpiMemory:
      case vpiRegArray:
      case vpiNetArray: {
        char *array_string = format_byte_array(item);
        if (array_string == 0) {
          vpi_printf("WARNING: %s:%d: unknown argument type (%s) given to %s!\n",
                     info->filename, info->lineno, vpi_get_str(vpiType, item),
                     info->name);
          cresult = "<?>";
          width = strlen(cresult);
          rtn = realloc(rtn, (size+width)*sizeof(char));
          memcpy(rtn+size-1, cresult, width);
          break;
        }
        width = strlen(array_string);
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, array_string, width);
        free(array_string);
        break;
      }

      case vpiMemoryWord:
	/* A fixed array of strings exposes its elements as vpiMemoryWord.
	   Print such a word as string data instead of sending it through the
	   numeric formatter, which requests a decimal value the string VPI
	   implementation cannot provide. */
        value.format = vpiObjTypeVal;
        vpi_get_value(item, &value);
        if (value.format == vpiStringVal) {
          cresult = value.value.str ? value.value.str : "";
          width = strlen(cresult);
          rtn = realloc(rtn, (size+width)*sizeof(char));
          memcpy(rtn+size-1, cresult, width);
          break;
        }
	/* A fixed array of real or shortreal elements also uses vpiMemoryWord.
	   The default display formats do not apply to a real value; print it
	   the same way as a real variable. */
        if (value.format == vpiRealVal) {
#if !defined(__GNUC__)
		if (compatible_flag)
			sprintf(buf, "%g", value.value.real);
		else {
			if (value.value.real == 0.0 || value.value.real == -0.0)
				sprintf(buf, "%.05f", value.value.real);
			else
				sprintf(buf, "%#g", value.value.real);
		}
#else
          sprintf(buf, compatible_flag ? "%g" : "%#g", value.value.real);
#endif
          width = strlen(buf);
          rtn = realloc(rtn, (size+width)*sizeof(char));
          memcpy(rtn+size-1, buf, width);
          break;
        }
        width = get_numeric(&result, info, item);
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, result, width);
        free(result);
        break;

      case vpiStructVar:
      case vpiUnionVar:
      case vpiStructNet:
      case vpiUnionNet:
        if (vpi_get(vpiPacked, item) == 0) {
          vpi_printf("WARNING: %s:%d: unknown argument type (%s) given to %s!\n",
                     info->filename, info->lineno, vpi_get_str(vpiType, item),
                     info->name);
          cresult = "<?>";
          width = strlen(cresult);
          rtn = realloc(rtn, (size+width)*sizeof(char));
          memcpy(rtn+size-1, cresult, width);
          break;
        }
        width = get_numeric(&result, info, item);
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, result, width);
        free(result);
        break;

      /* Realtime variables are also processed here. */
      case vpiRealVar:
        value.format = vpiRealVal;
        vpi_get_value(item, &value);
#if !defined(__GNUC__)
		if (compatible_flag)
			sprintf(buf, "%g", value.value.real);
		else {
			if (value.value.real == 0.0 || value.value.real == -0.0)
				sprintf(buf, "%.05f", value.value.real);
			else
				sprintf(buf, "%#g", value.value.real);
		}
#else
        sprintf(buf, compatible_flag ? "%g" : "%#g", value.value.real);
#endif
        width = strlen(buf);
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, buf, width);
        break;

       /* A string variable is a value, not a source format string
	  (IEEE 1800-2017/2023 21.2.1). Untagged VVP keeps the historical
	  format interpretation. */
      case vpiStringVar:
	value.format = vpiStringVal;
	vpi_get_value(item, &value);
	if (role == 0 || role == 'f') {
	  fmt = strdup(value.value.str);
	  width = get_format(&result, fmt, info, &idx);
	  free(fmt);
	} else {
	  result = strdup(value.value.str);
	  width = strlen(result);
	}
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, result, width);
        free(result);
	break;

      case vpiSysFuncCall:
        func_name = vpi_get_str(vpiName, item);
        if (strcmp(func_name, "$time") == 0) {
          value.format = vpiDecStrVal;
          vpi_get_value(item, &value);
          width = strlen(value.value.str);
          if (width  < 20) width = 20;
          rtn = realloc(rtn, (size+width)*sizeof(char));
          sprintf(rtn+size-1, "%*s", width, value.value.str);

        } else if (strcmp(func_name, "$stime") == 0) {
          value.format = vpiDecStrVal;
          vpi_get_value(item, &value);
          width = strlen(value.value.str);
          if (width  < 10) width = 10;
          rtn = realloc(rtn, (size+width)*sizeof(char));
          sprintf(rtn+size-1, "%*s", width, value.value.str);

        } else if (strcmp(func_name, "$simtime") == 0) {
          value.format = vpiDecStrVal;
          vpi_get_value(item, &value);
          width = strlen(value.value.str);
          if (width  < 20) width = 20;
          rtn = realloc(rtn, (size+width)*sizeof(char));
          sprintf(rtn+size-1, "%*s", width, value.value.str);

        } else if (strcmp(func_name, "$realtime") == 0) {
          /* Use the local scope precision. */
          int use_prec = vpi_get(vpiTimeUnit, info->scope) -
                         vpi_get(vpiTimePrecision, info->scope);
          assert(use_prec >= 0);
          value.format = vpiRealVal;
          vpi_get_value(item, &value);
          sprintf(buf, "%.*f", use_prec, value.value.real);
          width = strlen(buf);
          rtn = realloc(rtn, (size+width)*sizeof(char));
          sprintf(rtn+size-1, "%*s", width, buf);

        } else {
          vpi_printf("WARNING: %s:%d: %s does not support %s as an argument!\n",
                     info->filename, info->lineno, info->name, func_name);
          strcpy(buf, "<?>");
          width = strlen(buf);
          rtn = realloc(rtn, (size+width)*sizeof(char));
          memcpy(rtn+size-1, buf, width);
        }
        break;

      default:
        vpi_printf("WARNING: %s:%d: unknown argument type (%s) given to %s!\n",
                   info->filename, info->lineno, vpi_get_str(vpiType, item),
                   info->name);
        cresult = "<?>";
        width = strlen(cresult);
        rtn = realloc(rtn, (size+width)*sizeof(char));
        memcpy(rtn+size-1, cresult, width);
        break;
    }
    size += width;
  }
  rtn[size-1] = '\0';
  *rtnsz = size - 1;
  return rtn;
}

#ifdef BR916_STOPGAP_FIX
static char br916_hint_issued = 0;
#endif

static int sys_check_args(vpiHandle callh, vpiHandle argv, const PLI_BYTE8*name,
                          int no_auto, int is_monitor)
{
      vpiHandle arg;
      int ret = 0;

        /* If there are no arguments, just return. */
      if (argv == 0) return ret;

      for (arg = vpi_scan(argv); arg; arg = vpi_scan(argv)) {
            if (no_auto && vpi_get(vpiAutomatic, arg)) {
                  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
                             (int)vpi_get(vpiLineNo, callh));
                  vpi_printf("%s argument \"%s\" is an automatic variable.\n",
                             name, vpi_get_str(vpiName, arg));
                  ret = 1;
	    }

	    switch (vpi_get(vpiType, arg)) {
	      case vpiMemoryWord:
	      case vpiBitSelect:
	      case vpiPartSelect:
	      case vpiIndexedPartSelect:
		  if (is_monitor && vpi_get(vpiConstantSelect, arg) == 0) {
			vpi_printf("SORRY: %s:%d: ",
			           vpi_get_str(vpiFile, callh),
			           (int)vpi_get(vpiLineNo, callh));
			vpi_printf("%s must have a constant %s select.\n",
			           name, vpi_get_str(vpiType, arg));
			ret = 1;
		  }
		  // fallthrough
	      case vpiConstant:
	      case vpiParameter:
	      case vpiNet:
	      case vpiReg:
	      case vpiIntegerVar:
	      case vpiPackedArrayVar:
	      case vpiStructVar:
	      case vpiUnionVar:
	      case vpiStructNet:
	      case vpiUnionNet:
	      case vpiEnumVar:
	      case vpiBitVar:
	      case vpiByteVar:
	      case vpiShortIntVar:
	      case vpiIntVar:
	      case vpiLongIntVar:
	      case vpiTimeVar:
	      case vpiRealVar:
	      case vpiStringVar:
	      case vpiClassVar:
	      case vpiVirtualInterfaceVar:
#ifdef BR916_STOPGAP_FIX
		    // no_auto implies either $strobe or $monitor
	          if (no_auto) {
		    switch (vpi_get(_vpiFromThr, arg)) {
		      case _vpiVThr:
		      case _vpiWord:
		      case _vpiString:
		      case _vpiObj:
	                vpi_printf("SORRY: %s:%d: ",
				   vpi_get_str(vpiFile, callh),
	                           (int)vpi_get(vpiLineNo, callh));
	                vpi_printf("currently only simple signals or constant "
                                   "expressions may be passed to %s.\n", name);
			if (!br916_hint_issued) {
			      vpi_printf("NOTE: You can work around this by "
			                 "assigning the desired expression "
			                 "to an\n"
			                 "      intermediate net (using a "
			                 "continuous assignment) and passing "
			                 "that net\n"
			                 "      to %s.\n", name);
			      br916_hint_issued = 1;
			}
	                ret = 2;
		      default:
			break;
		    }
		  }
#endif
	      case vpiSysFuncCall:
	      case vpiRegArray:   /* e.g. string[$] queue — %p will format it */
	      case vpiNetArray:
	      case vpiMemory:
		  break;

	      default:
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s does not support argument type (%s).\n", name,
		             vpi_get_str(vpiType, arg));
		  ret = 1;
		  break;
	    }
      }

      return ret;
}

/* Common compiletf routine. */
static PLI_INT32 sys_common_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name, int no_auto,
                                      int is_monitor)
{
      vpiHandle callh, argv;

      callh = vpi_handle(vpiSysTfCall, 0);
      argv = vpi_iterate(vpiArgument, callh);

      if (name[1] == 'f') {
	      /* Check that there is a fd/mcd and that it is numeric. */
	    if (argv == 0) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s requires at least a file descriptor/MCD.\n",
		             name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
		  return 0;
	    }

	    if (! is_numeric_obj(vpi_scan(argv))) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s's file descriptor/MCD must be numeric.\n",
		             name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }
      }

      int rtn = sys_check_args(callh, argv, name, no_auto, is_monitor);
      if (rtn) {
	    if (rtn==1) vpip_set_return_value(1);
	    vpi_control(vpiFinish, 1);
      }
      return 0;
}

/* Check the $display, $write, $fdisplay and $fwrite based tasks. */
static PLI_INT32 sys_display_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
	/* These tasks can have automatic variables and are not monitor. */
      return sys_common_compiletf(name, 0, 0);
}

/* This implements the $sformatf, $display/$fdisplay
 * and the $write/$fwrite based tasks. */
static char *format_obj_to_string(vpiHandle obj);

static PLI_INT32 sys_display_calltf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
      vpiHandle callh, argv, scope;
      struct strobe_cb_info info;
      char* result;
      unsigned int size;
      PLI_UINT32 fd_mcd;
      s_vpi_value val;

      callh = vpi_handle(vpiSysTfCall, 0);
      argv = vpi_iterate(vpiArgument, callh);

	/* Get the file/MC descriptor and verify it is valid. */
      if (name[1] == 'f') {
	    vpiHandle fd = vpi_scan(argv);
	    if (get_fd_mcd_from_arg(&fd_mcd, fd, callh, name)) {
		  vpi_free_object(argv);
		  return 0;
	    }
      } else if (strncmp(name, "$sformatf", 9) == 0
		 || strncmp(name, "$psprintf", 9) == 0
		 || strcmp(name, "$ivl_psprintf_trailing_empty") == 0) {
	      /* return as a string */
	    fd_mcd = 0;
      } else {
	      /* stdout */
	    fd_mcd = 1;
      }

      scope = vpi_handle(vpiScope, callh);
      assert(scope);
	/* We could use vpi_get_str(vpiName, callh) to get the task name,
	 * but name is already defined. */
      info.name = name;
      info.filename = strdup(vpi_get_str(vpiFile, callh));
      info.lineno = (int)vpi_get(vpiLineNo, callh);
      info.default_format = get_default_format(name);
      info.scope = scope;
      {
	    const char*roles = vpi_get_str(_vpiDisplayRoles, callh);
	    info.roles = roles ? strdup(roles) : 0;
	    info.roles_base = name[1] == 'f' ? 1 : 0;
      }
      array_from_iterator(&info, argv);

	/* Because %u and %z may put embedded NULL characters into the
	 * returned string strlen() may not match the real size! */
      if (fd_mcd == 0) {
	    unsigned int idx = 0;
	    char *fmt;
	    fmt = format_obj_to_string(info.items[0]);
	    size = get_format(&result, fmt, &info, &idx);
	    free(fmt);
	    if (strcmp(name, "$ivl_psprintf_trailing_empty") == 0
	        && idx + 1 < info.nitems) {
		  /* The final argument is the empty slot, represented by the
		   * runtime as a space. Preserve it after unused real arguments. */
		  if (idx + 2 < info.nitems)
		        fprintf(stderr, "WARNING: %s:%d: $psprintf has %u extra argument(s).\n",
		                info.filename, info.lineno, info.nitems - idx - 2);
		  result = realloc(result, size + 2);
		  result[size++] = ' ';
		  result[size] = '\0';
	    } else if (idx + 1 < info.nitems)
		  fprintf(stderr, "WARNING: %s:%d: %s has %u extra argument(s).\n",
		          info.filename, info.lineno, name, info.nitems - idx - 1);
      } else {
	    result = get_display(&size, &info);
      }

      if (fd_mcd > 0) {
	     my_mcd_rawwrite(fd_mcd, result, size);
	     if ((strncmp(name,"$display",8) == 0) ||
	         (strncmp(name,"$fdisplay",9) == 0)) my_mcd_rawwrite(fd_mcd, "\n", 1);
      } else {
	       /* Return as a string ($sformatf) */
	     val.format = vpiStringVal;
	     val.value.str = result;
	     vpi_put_value(callh, &val, 0, vpiNoDelay);
      }

      free(result);
      free(info.filename);
      free(info.items);
      return 0;
}

/*
 * The strobe implementation takes the parameter handles that are
 * passed to the calltf and puts them in to an array for safe
 * keeping. That array (and other bookkeeping) is passed, via the
 * struct_cb_info object, to the REadOnlySych function strobe_cb,
 * where it is used to perform the actual formatting and printing.
 */
static PLI_INT32 strobe_cb(p_cb_data cb)
{
      struct strobe_cb_info*info = (struct strobe_cb_info*)cb->user_data;

	/* We really need to cancel any $fstrobe() calls for a file when it
	 * is closed, but for now we will just skip processing the result.
	 * Which has the same basic effect. */
      if (is_valid_fd_mcd(info->fd_mcd)) {
	    char* result;
	    unsigned int size;
	      /* Because %u and %z may put embedded NULL characters into the
	       * returned string strlen() may not match the real size! */
	    result = get_display(&size, info);
	    my_mcd_rawwrite(info->fd_mcd, result, size);
	    my_mcd_rawwrite(info->fd_mcd, "\n", 1);
	    free(result);
      }

      free(info->filename);
      free(info->items);
      free(info->roles);
      free(info);
      return 0;
}

/* Check both the $strobe and $fstrobe based tasks. */
static PLI_INT32 sys_strobe_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
	/* These tasks can not have automatic variables and are not monitor. */
      return sys_common_compiletf(name, 1, 0);
}

/* This implements both the $strobe and $fstrobe based tasks. */
static PLI_INT32 sys_strobe_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh, argv, scope;
      struct t_cb_data cb;
      struct t_vpi_time timerec;
      struct strobe_cb_info*info;
      PLI_UINT32 fd_mcd;

      callh = vpi_handle(vpiSysTfCall, 0);
      argv = vpi_iterate(vpiArgument, callh);

	/* Get the file/MC descriptor and verify it is valid. */
      if (name[1] == 'f') {
	    vpiHandle fd = vpi_scan(argv);
	    if (get_fd_mcd_from_arg(&fd_mcd, fd, callh, name)) {
		  vpi_free_object(argv);
                  return 0;
	    }

      } else {
	    fd_mcd = 1;
      }

      scope = vpi_handle(vpiScope, callh);
      assert(scope);

      info = calloc(1, sizeof(struct strobe_cb_info));
      info->fd_mcd = fd_mcd;
	/* We could use vpi_get_str(vpiName, callh) to get the task name,
	 * but name is already defined. */
      info->name = name;
      info->filename = strdup(vpi_get_str(vpiFile, callh));
      info->lineno = (int)vpi_get(vpiLineNo, callh);
      info->default_format = get_default_format(name);
      info->scope= scope;
      {
	    const char*roles = vpi_get_str(_vpiDisplayRoles, callh);
	    info->roles = roles ? strdup(roles) : 0;
	    info->roles_base = name[1] == 'f' ? 1 : 0;
      }
      array_from_iterator(info, argv);

      timerec.type = vpiSimTime;
      timerec.low = 0;
      timerec.high = 0;

      cb.reason = cbReadOnlySynch;
      cb.cb_rtn = strobe_cb;
      cb.time = &timerec;
      cb.obj = 0;
      cb.value = 0;
      cb.user_data = (char*)info;
      vpi_register_cb(&cb);

      return 0;
}

/*
 * The monitor_info array records info for all the active monitor tasks.
 * monitor_info[0] points to the info for the most recently called $monitor
 * task (any preceding call to $monitor gets cancelled by that call) and is
 * allocated before we register the VPI tasks. Further entries in monitor_info
 * are allocated on demand by calls to $fmonitor.
 */

struct monitor_cb_info {
      struct strobe_cb_info strobe;
      vpiHandle *callbacks;
      vpiHandle scheduled;
      int disabled;
};

static struct monitor_cb_info**monitor_info = 0;
static unsigned monitor_info_len = 0;

static struct monitor_cb_info*allocate_monitor_info(void)
{
      unsigned idx;
      for (idx = 0; idx < monitor_info_len; idx += 1) {
	    if (monitor_info[idx] == 0)
		  goto found_empty_slot;
      }
      monitor_info = realloc(monitor_info, ++monitor_info_len * sizeof(struct monitor_cb_info*));
found_empty_slot:
      monitor_info[idx] = calloc(1, sizeof(struct monitor_cb_info));
      return monitor_info[idx];
}

static void cancel_monitor(struct monitor_cb_info*monitor)
{
      unsigned idx;

      if (monitor == 0) return;

      if (monitor->scheduled) {
	    vpi_remove_cb(monitor->scheduled);
	    monitor->scheduled = 0;
      }
      for (idx = 0; idx < monitor->strobe.nitems; idx += 1) {
	    if (monitor->callbacks[idx])
		  vpi_remove_cb(monitor->callbacks[idx]);
      }
      free(monitor->callbacks);
      monitor->callbacks = 0;
      free(monitor->strobe.filename);
      free(monitor->strobe.items);
      monitor->strobe.items = 0;
      monitor->strobe.nitems = 0;
      monitor->strobe.name = 0;
}

static void cancel_fmonitor(unsigned idx)
{
      cancel_monitor(monitor_info[idx]);
      free(monitor_info[idx]);
      monitor_info[idx] = 0;
}

static PLI_INT32 monitor_cb_2(p_cb_data cb)
{
      struct monitor_cb_info*monitor = (struct monitor_cb_info*)cb->user_data;
      char* result;
      unsigned int size;
	/* Because %u and %z may put embedded NULL characters into the
	 * returned string strlen() may not match the real size! */
      result = get_display(&size, &(monitor->strobe));
      my_mcd_rawwrite(monitor->strobe.fd_mcd, result, size);
      my_mcd_rawwrite(monitor->strobe.fd_mcd, "\n", 1);
      monitor->scheduled = 0;
      free(result);
      return 0;
}

static void schedule_monitor_display(struct monitor_cb_info*monitor)
{
      struct t_cb_data cb;
      struct t_vpi_time timerec;

      timerec.type = vpiSimTime;
      timerec.low = 0;
      timerec.high = 0;

      cb.reason = cbReadOnlySynch;
      cb.cb_rtn = monitor_cb_2;
      cb.time = &timerec;
      cb.obj = 0;
      cb.value = 0;
      cb.user_data = (char*)monitor;
      monitor->scheduled = vpi_register_cb(&cb);
}

/*
 * The monitor_cb_1 callback is called when a monitored value changes.
 * All this function does is schedule the actual display to occur in a
 * ReadOnlySync callback. The scheduled event handle in the monitor info
 * is used to ensure only one display is scheduled in each time slot,
 * and can also be used to cancel the display event if the monitor gets
 * cancelled.
 */
static PLI_INT32 monitor_cb_1(p_cb_data cb)
{
      struct monitor_cb_info*monitor = (struct monitor_cb_info*)cb->user_data;

      if (monitor->disabled) return 0;
      if (monitor->scheduled) return 0;

      schedule_monitor_display(monitor);

      return 0;
}

/* Check both the $monitor and $fmonitor based tasks. */
static PLI_INT32 sys_monitor_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
	/* These tasks can not have automatic variables and are monitor. */
      return sys_common_compiletf(name, 1, 1);
}

/* This implements both the $monitor and $fmonitor based tasks. */
static PLI_INT32 sys_monitor_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh, argv, scope;
      struct monitor_cb_info*monitor;
      struct t_cb_data cb;
      struct t_vpi_time timerec;
      PLI_UINT32 fd_mcd;
      unsigned idx;

      callh = vpi_handle(vpiSysTfCall, 0);
      argv = vpi_iterate(vpiArgument, callh);

      if (name[1] == 'f') {
	    vpiHandle fd = vpi_scan(argv);
	    if (get_fd_mcd_from_arg(&fd_mcd, fd, callh, name)) {
		  vpi_free_object(argv);
		  return 0;
	    }
	    monitor = allocate_monitor_info();
      } else {
	    fd_mcd = 1;
	    assert(monitor_info);
	    monitor = monitor_info[0];
	      /* If there was a previous $monitor, cancel it. */
	    if (monitor->strobe.name)
		  cancel_monitor(monitor);
      }

      scope = vpi_handle(vpiScope, callh);
      assert(scope);
	/* Make an array of handles from the argument list. */
      array_from_iterator(&(monitor->strobe), argv);
      monitor->strobe.name = name;
      monitor->strobe.filename = strdup(vpi_get_str(vpiFile, callh));
      monitor->strobe.lineno = (int)vpi_get(vpiLineNo, callh);
      monitor->strobe.default_format = get_default_format(name);
      monitor->strobe.scope = scope;
      monitor->strobe.fd_mcd = fd_mcd;
      {
	    const char*roles = vpi_get_str(_vpiDisplayRoles, callh);
	    free(monitor->strobe.roles);
	    monitor->strobe.roles = roles ? strdup(roles) : 0;
	    monitor->strobe.roles_base = name[1] == 'f' ? 1 : 0;
      }

	/* Attach callbacks to all the parameters that might change. */
      monitor->callbacks = calloc(monitor->strobe.nitems, sizeof(vpiHandle));

      timerec.type = vpiSuppressTime;
      cb.reason = cbValueChange;
      cb.cb_rtn = monitor_cb_1;
      cb.time = &timerec;
      cb.value = NULL;
      cb.user_data = (char*)monitor;
      for (idx = 0 ;  idx < monitor->strobe.nitems ;  idx += 1) {

	    switch (vpi_get(vpiType, monitor->strobe.items[idx])) {
		case vpiMemoryWord:
		  /*
		   * We only support constant selections. Make this
		   * better when we add a real compiletf routine.
		   */
		  assert(vpi_get(vpiConstantSelect, monitor->strobe.items[idx]));
		case vpiNet:
		case vpiReg:
		case vpiIntegerVar:
		case vpiEnumVar:
		case vpiTimeVar:
		case vpiPackedArrayVar:
		case vpiBitVar:
		case vpiByteVar:
		case vpiShortIntVar:
		case vpiIntVar:
		case vpiLongIntVar:
		case vpiRealVar:
		case vpiStringVar:
		case vpiBitSelect:
		case vpiPartSelect:
		case vpiIndexedPartSelect:
		    /* Monitoring reg and net values involves setting
		       a callback for value changes. A string variable
		       changes value too (IEEE 1800 21.2.3). */
		  cb.obj = monitor->strobe.items[idx];
		  monitor->callbacks[idx] = vpi_register_cb(&cb);
		  break;

		case vpiStructVar:
		case vpiUnionVar:
		case vpiStructNet:
		case vpiUnionNet:
		    /* Whole packed and unpacked aggregates change on any member
		       or active-payload update (IEEE 1800 21.2.3). */
		  cb.obj = monitor->strobe.items[idx];
		  monitor->callbacks[idx] = vpi_register_cb(&cb);
		  break;

		case vpiMemory:
		case vpiNetArray:
		case vpiRegArray:
		case vpiClassVar:
		case vpiVirtualInterfaceVar:
		    /* Fixed unpacked arrays, unpacked net arrays, dynamic
		       containers, and class handles change when an element/size or
		       handle changes (IEEE 1800 21.2.3). */
		  cb.obj = monitor->strobe.items[idx];
		  monitor->callbacks[idx] = vpi_register_cb(&cb);
		  break;

		case vpiConstant:
		case vpiParameter:
		case vpiSysFuncCall:
		  /* Constants and function calls have no signal to watch. */
		  break;

		default:
		  vpi_printf("ERROR: %s:%d: %s cannot watch argument type (%s).\n",
		             monitor->strobe.filename, monitor->strobe.lineno,
		             name, vpi_get_str(vpiType, monitor->strobe.items[idx]));
		  break;

	    }
      }

	/* When the monitor task is called, it schedules a first display
	   for the end of the current time, like a $strobe. */
      schedule_monitor_display(monitor);

      return 0;
}

static PLI_INT32 sys_monitoron_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      (void)name; /* Parameter is not used. */
      assert(monitor_info);
      monitor_info[0]->disabled = 0;
      schedule_monitor_display(monitor_info[0]);
      return 0;
}

static PLI_INT32 sys_monitoroff_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      (void)name; /* Parameter is not used. */
      assert(monitor_info);
      monitor_info[0]->disabled = 1;
      return 0;
}

void sys_monitor_fclose(PLI_UINT32 fd_mcd)
{
      unsigned idx;

      if (IS_MCD(fd_mcd)) {
	      // The LRM doesn't specify the exact behaviour in this case,
	      // but we want to cancel any active fmonitors where there is
	      // an intersection between the MCD being closed and the MCD
	      // being monitored. Otherwise a subsequent call to $fopen could
	      // reuse the bit(s) in the MCD and cause the monitor output to
	      // be written to the newly opened file(s).
	    for (idx = 1; idx < monitor_info_len; idx += 1) {
		  if (monitor_info[idx] && (monitor_info[idx]->strobe.fd_mcd & fd_mcd))
			cancel_fmonitor(idx);
	    }
      } else {
	      // Cancel any active fmonitors with a matching FD.
	    for (idx = 1; idx < monitor_info_len; idx += 1) {
		  if (monitor_info[idx] && (monitor_info[idx]->strobe.fd_mcd == fd_mcd))
			cancel_fmonitor(idx);
	    }
      }
}

/*
 * IEEE 1800-2023 21.3.3: the output variable of $swrite/$sformat may be an
 * unpacked array of byte. A string is laid into it by the string literal
 * rules of 5.9, as the compiler does for `arr = "..."`: from the left bound
 * to the right bound, zero filled, cut at the right bound. This helper
 * handles one-dimensional fixed arrays. Resizable destinations use the
 * counted formatter result and the compiler's assignment path.
 * Returns the element count, or 0 if ARG is not such an array.
 */
static int byte_array_words(vpiHandle arg, PLI_INT32 *left, PLI_INT32 *step)
{
  s_vpi_value val;
  vpiHandle lh, rh, word;
  PLI_INT32 right, count;

  if (vpi_get(vpiType, arg) != vpiMemory
      || vpi_get(vpiArrayType, arg) != vpiStaticArray) return 0;
  lh = vpi_handle(vpiLeftRange, arg);
  rh = vpi_handle(vpiRightRange, arg);
  if (lh == 0 || rh == 0) return 0;
  val.format = vpiIntVal;
  vpi_get_value(lh, &val);
  *left = val.value.integer;
  val.format = vpiIntVal;
  vpi_get_value(rh, &val);
  right = val.value.integer;
  *step = *left <= right ? 1 : -1;
  count = (right - *left) * *step + 1;
  /* More words than the first dimension holds: a multi-dimensional array. */
  if (vpi_get(vpiSize, arg) != count) return 0;
  word = vpi_handle_by_index(arg, *left);
  if (word == 0 || vpi_get(vpiSize, word) != 8 || !vpi_get(vpiSigned, word))
    return 0;
  return count;
}

/* Is ARG a legal $swrite/$sformat output variable? */
static int is_string_output_var(vpiHandle arg)
{
  PLI_INT32 type = vpi_get(vpiType, arg), left, step;
  /* vpiConstant is a function return value stack reference
   * (e.g. $swrite(func_name, ...) inside a function body). These are
   * semantically writable even though VPI sees them as constants. */
  return type == vpiReg || type == vpiStringVar || type == vpiConstant
         || (vpi_get(_vpiFromThr, arg) == _vpi_at_PE
             && type != vpiRealVar && is_numeric_obj(arg))
         || byte_array_words(arg, &left, &step) != 0;
}

/* Assign the SIZE characters of STR to the output variable REG. */
static void put_string_output(vpiHandle reg, char *str, unsigned int size)
{
  s_vpi_value val;
  PLI_INT32 left, step, count = byte_array_words(reg, &left, &step), idx;

  if (count == 0) {
    val.format = vpiStringVal;
    val.value.str = str;
    vpi_put_value(reg, &val, 0, vpiNoDelay);
    return;
  }
  val.format = vpiIntVal;
  for (idx = 0; idx < count; idx += 1) {
    val.value.integer = (unsigned)idx < size ? (signed char)str[idx] : 0;
    vpi_put_value(vpi_handle_by_index(reg, left + idx*step), &val, 0,
                  vpiNoDelay);
  }
}

static void put_formatted_output(vpiHandle callh, vpiHandle reg, char *result,
                                 unsigned int size, const struct strobe_cb_info *info)
{
  if (vpi_get(vpiType, callh) == vpiSysFuncCall) {
    vpip_set_counted_string_result(callh, result, size);
    return;
  }

  put_string_output(reg, result, size);
  if (size != strlen(result)) {
    vpi_printf("WARNING: %s:%d: %s returned a value with an embedded NULL "
               "(see %%u/%%z).\n", info->filename, info->lineno, info->name);
  }
}

static PLI_INT32 sys_swrite_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
  vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
  vpiHandle argv = vpi_iterate(vpiArgument, callh);
  int counted = vpi_get(vpiType, callh) == vpiSysFuncCall;

  /* Check that there are arguments. */
  if (argv == 0 && !counted) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s requires at least one argument.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  /* The first argument must be a register, a SV string or an unpacked
   * array of byte. */
  if (!counted && !is_string_output_var(vpi_scan(argv))) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s's first argument must be a register, SV string or "
               "unpacked array of byte.\n", name);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  int rtn = sys_check_args(callh, argv, name, 0, 0);
  if (rtn) {
    if (rtn == 1) vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
  }
  return 0;
}

static PLI_INT32 sys_swrite_calltf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
  vpiHandle callh, argv, reg, scope;
  struct strobe_cb_info info;
  char *result;
  unsigned int size;

  callh = vpi_handle(vpiSysTfCall, 0);
  argv = vpi_iterate(vpiArgument, callh);
  reg = vpi_get(vpiType, callh) == vpiSysFuncCall ? 0 : vpi_scan(argv);

  scope = vpi_handle(vpiScope, callh);
  assert(scope);
  /* We could use vpi_get_str(vpiName, callh) to get the task name, but
   * name is already defined. */
  info.name = name;
  info.filename = strdup(vpi_get_str(vpiFile, callh));
  info.lineno = (int)vpi_get(vpiLineNo, callh);
  info.default_format = get_default_format(name);
  info.scope = scope;
  /* IEEE 1800-2017/2023 21.3.3: the display-list roles follow the
   * destination, which vpi_scan removed above. The compiler tags the
   * destination too, so the runtime starts one role later. */
  {
    const char*roles = vpi_get_str(_vpiDisplayRoles, callh);
    info.roles = roles ? strdup(roles) : 0;
    info.roles_base = reg ? 1 : 0;
  }
  array_from_iterator(&info, argv);

  /* Because %u and %z may put embedded NULL characters into the returned
   * string strlen() may not match the real size! */
  result = get_display(&size, &info);
  put_formatted_output(callh, reg, result, size, &info);

  free(result);
  free(info.filename);
  free(info.items);
  free(info.roles);
  return 0;
}

static PLI_INT32 sys_sformat_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
  vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
  vpiHandle argv = vpi_iterate(vpiArgument, callh);
  vpiHandle arg;
  PLI_INT32 type;

  /* Check that there are arguments. */
  if (argv == 0) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s requires at least two arguments.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  /* The first argument must be a register, a SV string or an unpacked
   * array of byte. */
  if (vpi_get(vpiType, callh) != vpiSysFuncCall &&
      !is_string_output_var(vpi_scan(argv))) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s's first argument must be a register, SV string or "
               "unpacked array of byte.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  /* The second argument must be a string, a register or a SV string. */
  arg = vpi_scan(argv);
  if (arg == 0) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s requires at least two arguments.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }
  type = vpi_get(vpiType, arg);
  if (!is_string_obj(arg) &&
      !((type == vpiConstant || type == vpiParameter) &&
        vpi_get(vpiConstType, arg) == vpiStringConst)) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s's second argument must be a string or a register.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  int rtn = sys_check_args(callh, argv, name, 0, 0);
  if (rtn) {
    if (rtn == 1) vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
  }
  return 0;
}

/* Convert a VPI object that represents a format string into a newly
 * allocated C string. Handles ordinary string variables/registers and
 * unpacked byte arrays (IEEE 1800-2017/2023 21.3.3), whose words are
 * read as byte values. */
static char *format_obj_to_string(vpiHandle obj)
{
  PLI_INT32 type = vpi_get(vpiType, obj);
  if (type == vpiMemory || type == vpiRegArray || type == vpiNetArray
      || type == vpiArray) {
    /* Determine iteration bounds. */
    int left = 0, right = 0, have_bounds = 0;
    vpiHandle lb = vpi_handle(vpiLeftRange, obj);
    vpiHandle rb = vpi_handle(vpiRightRange, obj);
    if (lb && rb) {
      s_vpi_value b;
      b.format = vpiIntVal;
      vpi_get_value(lb, &b);
      left = b.value.integer;
      b.format = vpiIntVal;
      vpi_get_value(rb, &b);
      right = b.value.integer;
      have_bounds = 1;
    }
    size_t cap = 64, len = 0;
    char *buf = malloc(cap);
    if (!buf) return strdup("");
    buf[0] = '\0';
    int step = (left <= right) ? 1 : -1;
    if (have_bounds) {
      for (int idx = left; ; idx += step) {
        vpiHandle word = vpi_handle_by_index(obj, idx);
        if (!word) break;
        s_vpi_value v;
        v.format = vpiIntVal;
        vpi_get_value(word, &v);
        char c = (char)v.value.integer;
        if (len + 2 > cap) {
          cap *= 2;
          char *nb = realloc(buf, cap);
          if (!nb) break;
          buf = nb;
        }
        buf[len++] = c;
        buf[len] = '\0';
        if (c == '\0') break;
        if (idx == right) break;
      }
    } else {
      vpiHandle iter = vpi_iterate(vpiMemoryWord, obj);
      if (!iter) iter = vpi_iterate(vpiElement, obj);
      if (iter) {
        vpiHandle word;
        word = vpi_scan(iter);
        while (word) {
          s_vpi_value v;
          v.format = vpiIntVal;
          vpi_get_value(word, &v);
          char c = (char)v.value.integer;
          if (len + 2 > cap) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) break;
            buf = nb;
          }
          buf[len++] = c;
          buf[len] = '\0';
          if (c == '\0') break;
          word = vpi_scan(iter);
        }
        vpi_free_object(iter);
      }
    }
    if (len == 0) {
      /* Fallback: try vpiStringVal. */
      s_vpi_value val;
      val.format = vpiStringVal;
      vpi_get_value(obj, &val);
      if (val.value.str) {
        free(buf);
        return strdup(val.value.str);
      }
    }
    return buf;
  }

  s_vpi_value val;
  val.format = vpiStringVal;
  vpi_get_value(obj, &val);
  if (val.value.str) return strdup(val.value.str);
  return strdup("");
}

static PLI_INT32 sys_sformat_calltf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
  vpiHandle callh, argv, reg, scope;
  struct strobe_cb_info info;
  char *result, *fmt;
  unsigned int idx, size;

  callh = vpi_handle(vpiSysTfCall, 0);
  argv = vpi_iterate(vpiArgument, callh);
  reg = vpi_get(vpiType, callh) == vpiSysFuncCall ? 0 : vpi_scan(argv);
  fmt = format_obj_to_string(vpi_scan(argv));

  scope = vpi_handle(vpiScope, callh);
  assert(scope);
  /* We could use vpi_get_str(vpiName, callh) to get the task name, but
   * name is already defined. */
  info.name = name;
  info.filename = strdup(vpi_get_str(vpiFile, callh));
  info.lineno = (int)vpi_get(vpiLineNo, callh);
  info.default_format = get_default_format(name);
  info.scope = scope;
  info.roles = 0;
  info.roles_base = 0;
  array_from_iterator(&info, argv);
  idx = -1;
  size = get_format(&result, fmt, &info, &idx);
  free(fmt);

  if (idx+1< info.nitems) {
    vpi_printf("WARNING: %s:%d: %s has %d extra argument(s).\n",
               info.filename, info.lineno,  name,
               info.nitems-idx-1);
  }

  put_formatted_output(callh, reg, result, size, &info);

  free(result);
  free(info.filename);
  free(info.items);
  return 0;
}

static PLI_INT32 sys_sformatf_compiletf(ICARUS_VPI_CONST PLI_BYTE8 *name)
{
  vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
  vpiHandle argv = vpi_iterate(vpiArgument, callh);
  vpiHandle arg;
  PLI_INT32 type;

  /* Check that there are arguments. */
  if (argv == 0) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s requires at least one argument.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  /* The first argument must be a string, a register or a SV string. */
  arg = vpi_scan(argv);
  if (arg == 0) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s requires at least one argument.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }
  type = vpi_get(vpiType, arg);
  /* 21.3.3: the format may be any integral or string expression, whose
   * content is the format string. A real constant or variable is not. */
  if (!is_string_obj(arg) &&
      !((type == vpiConstant || type == vpiParameter) &&
        vpi_get(vpiConstType, arg) != vpiRealConst) &&
      !(type == vpiOperation && vpi_get(vpiOpType, arg) == vpiConcatOp)) {
    vpi_printf("ERROR:%s:%d: ", vpi_get_str(vpiFile, callh),
               (int)vpi_get(vpiLineNo, callh));
    vpi_printf("%s's first argument must be a string or a register.\n", name);
    vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
    return 0;
  }

  int rtn = sys_check_args(callh, argv, name, 0, 0);
  if (rtn) {
    if (rtn == 1) vpip_set_return_value(1);
    vpi_control(vpiFinish, 1);
  }
  return 0;
}

static PLI_INT32 sys_end_of_compile(p_cb_data cb_data)
{
      (void)cb_data; /* Parameter is not used. */
	/* The default timeformat prints times in unit of simulation
	   precision. */

        // Allocate the first entry in monitor_info for use by $monitor
        // based tasks.
      (void)allocate_monitor_info();

      free(timeformat_info.suff);
      timeformat_info.suff  = strdup("");
      timeformat_info.units = vpi_get(vpiTimePrecision, 0);
      timeformat_info.prec  = 0;
      timeformat_info.width = 20;
      return 0;
}

static PLI_INT32 sys_timeformat_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh   = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, callh);

      if (argv) {
	    vpiHandle arg;

	      /* Check that the unit argument is numeric. */
	    if (! is_numeric_obj(vpi_scan(argv))) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s's units argument must be numeric.\n", name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }

	      /* Check that the precision argument is given and is numeric. */
	    arg = vpi_scan(argv);
	    if (! arg) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s requires zero or four arguments.\n", name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
		  return 0;
	    }

	    if (! is_numeric_obj(arg)) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s's precision argument must be numeric.\n",
		             name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }

	      /* Check that the suffix argument is given and is a string. */
	    arg = vpi_scan(argv);
	    if (! arg) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s requires zero or four arguments.\n", name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
		  return 0;
	    }

	    if (! is_string_obj(arg)) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s's suffix argument must be a string.\n", name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }

	      /* Check that the min. width argument is given and is numeric. */
	    arg = vpi_scan(argv);
	    if (! arg) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s requires zero or four arguments.\n", name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
		  return 0;
	    }

	    if (! is_numeric_obj(arg)) {
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s's minimum width argument must be numeric.\n",
		             name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }

	      /* Make sure there are no extra arguments. */
	    check_for_extra_args(argv, callh, name, "four arguments", 0);
      }

      return 0;
}

static PLI_INT32 sys_timeformat_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      s_vpi_value value;
      vpiHandle sys   = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, sys);

      (void)name; /* Parameter is not used. */

      vpip_set_active_timeformat(sys);
      if (argv) {
            vpiHandle units = vpi_scan(argv);
            vpiHandle prec  = vpi_scan(argv);
            vpiHandle suff  = vpi_scan(argv);
            vpiHandle wid   = vpi_scan(argv);

            vpi_free_object(argv);

            value.format = vpiIntVal;
            vpi_get_value(units, &value);
            timeformat_info.units = value.value.integer;

            value.format = vpiIntVal;
            vpi_get_value(prec, &value);
            timeformat_info.prec = value.value.integer;

            value.format = vpiStringVal;
            vpi_get_value(suff, &value);
            free(timeformat_info.suff);
            timeformat_info.suff = strdup(value.value.str);

            value.format = vpiIntVal;
            vpi_get_value(wid, &value);
            timeformat_info.width = value.value.integer;
      } else {
            /* If no arguments are given then use the default values. */
            sys_end_of_compile(NULL);
      }

      return 0;
}

static const char *pts_convert(int value)
{
      const char *string;
      switch (value) {
            case   2: string = "100s";  break;
            case   1: string = "10s";   break;
            case   0: string = "1s";    break;
            case  -1: string = "100ms"; break;
            case  -2: string = "10ms";  break;
            case  -3: string = "1ms";   break;
            case  -4: string = "100us"; break;
            case  -5: string = "10us";  break;
            case  -6: string = "1us";   break;
            case  -7: string = "100ns"; break;
            case  -8: string = "10ns";  break;
            case  -9: string = "1ns";   break;
            case -10: string = "100ps"; break;
            case -11: string = "10ps";  break;
            case -12: string = "1ps";   break;
            case -13: string = "100fs"; break;
            case -14: string = "10fs";  break;
            case -15: string = "1fs";   break;
            default: string = "invalid"; assert(0);
      }
      return string;
}

static PLI_INT32 sys_printtimescale_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh   = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, callh);

      if (argv) {
	    vpiHandle arg = vpi_scan(argv);
	    switch (vpi_get(vpiType, arg)) {
		case vpiFunction:
		case vpiGenScope:
		case vpiIntegerVar:
		case vpiBitVar:
		case vpiByteVar:
		case vpiShortIntVar:
		case vpiIntVar:
		case vpiLongIntVar:
		case vpiMemory:
		case vpiMemoryWord:
		case vpiModule:
		case vpiNamedBegin:
		case vpiNamedEvent:
		case vpiNamedFork:
		case vpiNet:
		case vpiNetArray:
//		case vpiNetBit: // Unused and unavailable in Icarus
		case vpiParameter:
		case vpiBitSelect:
		case vpiPartSelect:
		case vpiIndexedPartSelect:
		case vpiRealVar:
		case vpiReg:
//		case vpiRegBit: // Unused and unavailable in Icarus
		case vpiTask:
		case vpiTimeVar: // Unused in Icarus
		case vpiPackage:
		  break;

		default:
		  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
		             (int)vpi_get(vpiLineNo, callh));
		  vpi_printf("%s's argument must have a module, given a %s.\n",
		             name, vpi_get_str(vpiType, arg));
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }

	      /* Make sure there are no extra arguments. */
	    check_for_extra_args(argv, callh, name, "one argument", 1);
      }

      return 0;
}

static PLI_INT32 sys_printtimescale_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh   = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv  = vpi_iterate(vpiArgument, callh);
      vpiHandle item, scope;

      if (strcmp(name, "$root") == 0) {
	    int precision = vpi_get(vpiTimePrecision, 0);
	    vpi_printf("Time scale of ($root) is %s / %s\n",
		       pts_convert(precision), pts_convert(precision));
	    return 0;
      }

      if (!argv) {
            item = sys_func_module(callh);
      } else {
            item = vpi_scan(argv);
            vpi_free_object(argv);
      }
      scope = sys_func_module(item);

      const char*item_name = strcmp(name, "$unit") == 0
	    ? "$unit" : vpi_get_str(vpiFullName, item);
      vpi_printf("Time scale of (%s) is ", item_name);
      vpi_printf("%s / ", pts_convert(vpi_get(vpiTimeUnit, scope)));
      vpi_printf("%s\n", pts_convert(vpi_get(vpiTimePrecision, scope)));

      return 0;
}

static PLI_INT32 sys_fatal_compiletf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);

      if (argv) {
            vpiHandle arg = vpi_scan(argv);

            /* Check that finish_number (1st argument) is numeric */
            if (! is_numeric_obj(arg)) {
                  vpi_printf("ERROR: %s:%d: ", vpi_get_str(vpiFile, callh),
                             (int)vpi_get(vpiLineNo, callh));
                  vpi_printf("%s's finish number must be numeric.\n", name);
		  vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
            }

	    int rtn = sys_check_args(callh, argv, name, 0, 0);
	    if (rtn) {
		  if (rtn == 1) vpip_set_return_value(1);
		  vpi_control(vpiFinish, 1);
	    }
      }

      return 0;
}

static PLI_INT32 sys_severity_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      vpiHandle scope;
      struct strobe_cb_info info;
      struct t_vpi_time now;
      PLI_UINT64 now64;
      char *sstr, *t, *dstr;
      unsigned int size, location=0;
      s_vpi_value finish_number;
      const int is_fatal = strcmp(name, "$fatal") == 0;

      /* Set the default finish number for $fatal. */
      finish_number.value.integer = 1;

      /* Check that the finish number is in range. */
      if (is_fatal && argv) {
            vpiHandle arg = vpi_scan(argv);
            finish_number.format = vpiIntVal;
            vpi_get_value(arg, &finish_number);
            if ((finish_number.value.integer < 0) ||
		(finish_number.value.integer > 2)) {
                  vpi_printf("WARNING: %s:%d: ", vpi_get_str(vpiFile, callh),
                             (int)vpi_get(vpiLineNo, callh));
                  vpi_printf("$fatal called with finish_number of %d, "
			     "but it must be 0, 1, or 2.\n",
			     (int)finish_number.value.integer);
		  finish_number.value.integer = 1;
            }
      }

      /* convert name to upper and drop $ to get severity string */
      sstr = strdup(name) + 1;
      for (t=sstr; *t; t+=1) *t = toupper((int)*t);

      scope = vpi_handle(vpiScope, callh);
      assert(scope);
      info.name = name;
      info.filename = strdup(vpi_get_str(vpiFile, callh));
      info.lineno = (int)vpi_get(vpiLineNo, callh);
      info.default_format = vpiDecStrVal;
      info.scope = scope;
      {
	/* IEEE 1800-2017/2023 20.10: the message arguments follow the display
	 * rules. $fatal spends its first argument on the finish number, which
	 * is removed from the item list below, so its roles start one later. */
	const char*roles = vpi_get_str(_vpiDisplayRoles, callh);
	info.roles = roles ? strdup(roles) : 0;
	info.roles_base = is_fatal ? 1 : 0;
      }
      array_from_iterator(&info, argv);

      vpi_printf("%s: %s:%d: ", sstr, info.filename, info.lineno);

      dstr = get_display(&size, &info);
      while (location < size) {
	    if (dstr[location] == '\0') {
		  my_mcd_printf(1, "%c", '\0');
		  location += 1;
	    } else {
		  my_mcd_printf(1, "%s", &dstr[location]);
		  location += strlen(&dstr[location]);
	    }
      }

      now.type = vpiSimTime;
      vpi_get_time(0, &now);
      now64 = timerec_to_time64(&now);

      vpi_printf("\n%*s  Time: %" PLI_UINT64_FMT "  Scope: %s\n",
                 (int)strlen(sstr), " ", now64,
                 vpi_get_str(vpiFullName, scope));

      if (is_fatal || strcmp(name, "$error") == 0)
            vpip_report_runtime_error(dstr, info.filename, info.lineno);

      free(--sstr);  /* Get the $ back. */
      free(info.filename);
      free(info.items);
      free(info.roles);
      free(dstr);

      if (is_fatal) {
	      /* Set the exit code from vvp as an error code. */
	    vpip_set_return_value(1);
	      /* Now tell the simulator to finish. */
            vpi_control(vpiFinish, finish_number.value.integer);
      }

      return 0;
}

/*
 * R21: $stacktrace.
 *
 * NOTE: the roadmap item that motivated this cites IEEE 1800-2017 20.3.3,
 * but that subclause is actually $realtime; $stacktrace does not appear
 * anywhere in clause 20 of the 2017 LRM. IEEE 1800-2023 20.17.2
 * standardizes both a task and a string-returning function; the returned
 * stack representation is implementation-defined.
 *
 * The actual stack walk needs access to vvp's vthread call-frame chain,
 * which is core-side state; vpip_get_stacktrace() (vvp/vthread.cc) does
 * that walk, the same way $urandom reaches back into vthread.cc via
 * vpip_object_urandom() for process RNG state.
 */
static PLI_INT32 sys_stacktrace_calltf(ICARUS_VPI_CONST PLI_BYTE8*name)
{
      vpiHandle callh = vpi_handle(vpiSysTfCall, 0);
      s_vpi_value value;
      const char*trace;

      (void)name; /* Parameter is not used. */

      trace = vpip_get_stacktrace(vpi_get_str(vpiFile, callh),
                                  (long)vpi_get(vpiLineNo, callh));
      if (vpip_systf_call_returns_string()) {
	    value.format = vpiStringVal;
	    value.value.str = (PLI_BYTE8*)trace;
	    vpi_put_value(callh, &value, 0, vpiNoDelay);
      } else {
	    vpi_printf("%s", trace);
      }

      return 0;
}


static PLI_INT32 sys_end_of_simulation(p_cb_data cb_data)
{
      unsigned idx;

      (void)cb_data; /* Parameter is not used. */

      assert(monitor_info);
      for (idx = 0; idx < monitor_info_len; idx +=1) {
	    cancel_monitor(monitor_info[idx]);
	    free(monitor_info[idx]);
      }
      free(monitor_info);
      monitor_info_len = 0;
      monitor_info = 0;

      free(timeformat_info.suff);
      timeformat_info.suff = 0;
      return 0;
}

void sys_display_register(void)
{
      s_cb_data cb_data;
      s_vpi_systf_data tf_data;
      vpiHandle res;

      check_command_line_args();

      /*============================== display */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$display";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$display";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$displayh";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$displayh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$displayo";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$displayo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$displayb";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$displayb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== write */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$write";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$write";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$writeh";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$writeh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$writeo";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$writeo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$writeb";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$writeb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== strobe */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$strobe";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$strobe";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$strobeh";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$strobeh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$strobeo";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$strobeo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$strobeb";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$strobeb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== fstrobe */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fstrobe";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fstrobe";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fstrobeh";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fstrobeh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fstrobeo";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fstrobeo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fstrobeb";
      tf_data.calltf    = sys_strobe_calltf;
      tf_data.compiletf = sys_strobe_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fstrobeb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== monitor */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$monitor";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$monitor";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$monitorh";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$monitorh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$monitoro";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$monitoro";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$monitorb";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$monitorb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$monitoron";
      tf_data.calltf    = sys_monitoron_calltf;
      tf_data.compiletf = sys_no_arg_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$monitoron";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$monitoroff";
      tf_data.calltf    = sys_monitoroff_calltf;
      tf_data.compiletf = sys_no_arg_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$monitoroff";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== fmonitor */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fmonitor";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fmonitor";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fmonitorh";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fmonitorh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fmonitoro";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fmonitoro";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fmonitorb";
      tf_data.calltf    = sys_monitor_calltf;
      tf_data.compiletf = sys_monitor_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fmonitorb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== fdisplay */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fdisplay";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fdisplay";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fdisplayh";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fdisplayh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fdisplayo";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fdisplayo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fdisplayb";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fdisplayb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== fwrite */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fwrite";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fwrite";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fwriteh";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fwriteh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fwriteo";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fwriteo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fwriteb";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fwriteb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================== swrite */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$swrite";
      tf_data.calltf    = sys_swrite_calltf;
      tf_data.compiletf = sys_swrite_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$swrite";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$swriteh";
      tf_data.calltf    = sys_swrite_calltf;
      tf_data.compiletf = sys_swrite_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$swriteh";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$swriteo";
      tf_data.calltf    = sys_swrite_calltf;
      tf_data.compiletf = sys_swrite_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$swriteo";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$swriteb";
      tf_data.calltf    = sys_swrite_calltf;
      tf_data.compiletf = sys_swrite_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$swriteb";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$sformat";
      tf_data.calltf    = sys_sformat_calltf;
      tf_data.compiletf = sys_sformat_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$sformat";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /* Private counted returns for assignment into resizable byte arrays. */
      static const char *const counted_names[] = {
            "$swrite", "$swriteb", "$swriteh", "$swriteo", "$sformat"
      };
      tf_data.type = vpiSysFunc;
      tf_data.sysfunctype = vpiStringFunc;
      for (unsigned idx = 0; idx < sizeof(counted_names)/sizeof(counted_names[0]); ++idx) {
            const char *name = counted_names[idx];
            int is_sformat = strcmp(name, "$sformat") == 0;
            char private_name[sizeof("$ivl_format_bytes$sformat")];
            snprintf(private_name, sizeof private_name, "$ivl_format_bytes%s", name);
            tf_data.tfname = private_name;
            tf_data.calltf = is_sformat ? sys_sformat_calltf : sys_swrite_calltf;
            tf_data.compiletf = is_sformat ? sys_sformat_compiletf : sys_swrite_compiletf;
            tf_data.user_data = name;
            res = vpi_register_systf(&tf_data);
            vpip_make_systf_system_defined(res);
      }

      tf_data.type      = vpiSysFunc;
      tf_data.sysfunctype = vpiStringFunc;
      tf_data.tfname    = "$sformatf";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_sformatf_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$sformatf";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /* Historical PLI/SystemVerilog formatting alias retained by UVM
       * environments and supported by commercial simulators. It has the
       * same string return type and formatting semantics as $sformatf. */
      tf_data.type      = vpiSysFunc;
      tf_data.sysfunctype = vpiStringFunc;
      tf_data.tfname    = "$psprintf";
      tf_data.calltf    = sys_display_calltf;
      tf_data.compiletf = sys_sformatf_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$psprintf";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.tfname    = "$ivl_psprintf_trailing_empty";
      tf_data.user_data = "$ivl_psprintf_trailing_empty";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================ timeformat */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$timeformat";
      tf_data.calltf    = sys_timeformat_calltf;
      tf_data.compiletf = sys_timeformat_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$timeformat";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$printtimescale";
      tf_data.calltf    = sys_printtimescale_calltf;
      tf_data.compiletf = sys_printtimescale_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$printtimescale";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

	  /* $root has no design-scope handle. The parser lowers only the
	     $printtimescale($root) task form to this private alias. */
      tf_data.tfname    = "$ivl_printtimescale_root";
      tf_data.user_data = "$root";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

	  /* The compilation-unit package's VPI full name has a trailing ::;
	     print the standard-mandated $unit label for this explicit form. */
      tf_data.tfname    = "$ivl_printtimescale_unit";
      tf_data.user_data = "$unit";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /*============================ severity tasks */
      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$fatal";
      tf_data.calltf    = sys_severity_calltf;
      tf_data.compiletf = sys_fatal_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$fatal";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$error";
      tf_data.calltf    = sys_severity_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$error";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$warning";
      tf_data.calltf    = sys_severity_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$warning";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      tf_data.type      = vpiSysTask;
      tf_data.tfname    = "$info";
      tf_data.calltf    = sys_severity_calltf;
      tf_data.compiletf = sys_display_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$info";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      /* R21: $stacktrace -- see the note on sys_stacktrace_calltf. */
      tf_data.type      = vpiSysFunc;
      tf_data.sysfunctype = vpiStringFunc;
      tf_data.tfname    = "$stacktrace";
      tf_data.calltf    = sys_stacktrace_calltf;
      tf_data.compiletf = sys_no_arg_compiletf;
      tf_data.sizetf    = 0;
      tf_data.user_data = "$stacktrace";
      res = vpi_register_systf(&tf_data);
      vpip_make_systf_system_defined(res);

      cb_data.reason = cbEndOfCompile;
      cb_data.time = 0;
      cb_data.cb_rtn = sys_end_of_compile;
      cb_data.user_data = "system";
      vpi_register_cb(&cb_data);

      cb_data.reason = cbEndOfSimulation;
      cb_data.cb_rtn = sys_end_of_simulation;
      cb_data.user_data = "system";
      vpi_register_cb(&cb_data);
}
