/*
 * Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)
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
 * vpiReg handles are handled here. These objects represent vectors of
 * .var objects that can be manipulated by the VPI module.
 */

# include  "compile.h"
# include  "vpi_priv.h"
# include  "vvp_net_sig.h"
# include  "vvp_island.h"
# include  "schedule.h"
# include  "statistics.h"
# include  "config.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  <cmath>
# include  <iostream>
# include  <cstdio>
# include  <cstdlib>
# include  <climits>
# include  <cstring>
# include  <string>
# include  <algorithm>
# include  <cassert>
#ifdef CHECK_WITH_VALGRIND
# include  <valgrind/memcheck.h>
#endif
# include  "ivl_alloc.h"

/*
 * Hex digits that represent 4-value bits of Verilog are not as
 * trivially obvious to display as if the bits were the usual 2-value
 * bits. So, although it is possible to write a function that
 * generates a correct character for 4*4-value bits, it is easier to
 * just perform the lookup in a table. This only takes 256 bytes,
 * which is not many executable instructions:-)
 *
 * The table is calculated at compile time, therefore, by the
 * draw_tt.c program.
 */
extern const char hex_digits[256];
extern const char oct_digits[64];

/*
 * The string values need a result buf to hold the results. This
 * buffer can be reused for that purpose. Whenever I have a need, the
 * need_result_buf function makes sure that need can be met.
 */
void *need_result_buf(unsigned cnt, vpi_rbuf_t type)
{
      static void*result_buf[2] = {0, 0};
      static size_t result_buf_size[2] = {0, 0};

      if (type == RBUF_DEL) {
	    free(result_buf[RBUF_VAL]);
	    result_buf[RBUF_VAL] = 0;
	    result_buf_size[RBUF_VAL] = 0;

	    free(result_buf[RBUF_STR]);
	    result_buf[RBUF_STR] = 0;
	    result_buf_size[RBUF_STR] = 0;

	    return 0;
      }

      cnt = (cnt + 0x0fff) & ~0x0fff;

      if (result_buf_size[type] == 0) {
	    result_buf[type] = malloc(cnt);
	    result_buf_size[type] = cnt;
      } else if (result_buf_size[type] < cnt) {
	    result_buf[type] = realloc(result_buf[type], cnt);
	    result_buf_size[type] = cnt;
      }

      return result_buf[type];
}

char *simple_set_rbuf_str(const char *s1)
{
      char *res = static_cast<char *>(need_result_buf(strlen(s1)+1, RBUF_STR));
      if (res) strcpy(res,s1);
      return res;
}

char *generic_get_str(int code, vpiHandle ref, const char *name, const char *index)
{
      size_t len = strlen(name) + 1;  /* include space for null termination */
      char *bn = NULL;
      bool is_bn_a_pkg = false;
      if (code == vpiFullName) {
	    bn = strdup(vpi_get_str(code,ref));
	    size_t bn_len = strlen(bn);
	    /* A one-character package has a three-character "p::" prefix. */
	    is_bn_a_pkg = (bn_len >= 3) && (bn[bn_len-1] == ':') && (bn[bn_len-2] == ':');
	    len += bn_len;
	    if (! is_bn_a_pkg) len += 1; // include space for "." separator
      }
      if (index != NULL) len += strlen(index) + 2;  /* include space for brackets */

      char *res = static_cast<char *>(need_result_buf(len, RBUF_STR));
      if (!res) {
	    free(bn);
	    return NULL;
      }
      *res=0;  /* start with nothing */

	/* if this works, I can make it more efficient later */
      if (bn != NULL) {
	    strcat(res, bn);
	      // A package already has the "::" separator in the name
	    if (! is_bn_a_pkg) strcat(res, ".");
	    free(bn);
      }
      strcat(res, name);
      if (index != NULL) {
	    strcat(res, "[");
	    strcat(res, index);
	    strcat(res, "]");
      }
      return res;
}

static vpiHandle fill_in_net4(struct __vpiSignal*obj, __vpiScope*scope,
                              const char*name, int msb, int lsb,
                              bool signed_flag, vvp_net_t*node);
static bool packed_struct_members_(__vpiSignal*rfp);
static __vpiSignal*make_packed_signal_view_(__vpiSignal*parent, int index,
                                            unsigned base, unsigned width);

static vpiHandle fill_in_var4(struct __vpiSignal*obj,
                              const char*name, int msb, int lsb,
                              bool signed_flag, vvp_net_t*node,
                              bool automatic_storage)
{
	// Variable declarations are always resolved immediately,
	// so we can assume they belong in the current scope.
      vpiHandle res = fill_in_net4(obj, vpip_peek_current_scope(),
                                  name, msb, lsb, signed_flag, node);
      obj->automatic_storage = automatic_storage ? 1 : 0;
      return res;
}

/*
 * The standard formatting/conversion routines.
 * They work with full or partial signals.
 */

static void format_vpiBinStrVal(const vvp_signal_value*sig, int base, unsigned wid,
                                s_vpi_value*vp)
{
      char *rbuf = static_cast<char *>(need_result_buf(wid+1, RBUF_VAL));
      long end = base + (signed)wid;
      long offset = end - 1;
      long ssize = (signed)sig->value_size();

      for (long idx = base ;  idx < end ;  idx += 1) {
	    if (idx < 0 || idx >= ssize) {
                  rbuf[offset-idx] = 'x';
	    } else {
                  rbuf[offset-idx] = vvp_bit4_to_ascii(sig->value(idx));
	    }
      }
      rbuf[wid] = 0;

      vp->value.str = rbuf;
}

static void format_vpiOctStrVal(const vvp_signal_value*sig, int base, unsigned wid,
                                s_vpi_value*vp)
{
      unsigned dwid = (wid + 2) / 3;
      char *rbuf = static_cast<char *>(need_result_buf(dwid+1, RBUF_VAL));
      long end = base + (signed)wid;
      long ssize = (signed)sig->value_size();
      unsigned val = 0;

      rbuf[dwid] = 0;
      for (long idx = base ;  idx < end ;  idx += 1) {
	    unsigned bit = 0;
	    if (idx < 0 || idx >= ssize) {
                  bit = 2; // BIT4_X
	    } else {
                  switch (sig->value(idx)) {
		      case BIT4_0:
			bit = 0;
			break;
		      case BIT4_1:
			bit = 1;
			break;
		      case BIT4_X:
			bit = 2;
			break;
		      case BIT4_Z:
			bit = 3;
			break;
                  }
	    }
	    val |= bit << 2*((idx-base) % 3);

	    if ((idx-base) % 3 == 2) {
		dwid -= 1;
		rbuf[dwid] = oct_digits[val];
		val = 0;
	    }
      }

	/* Fill in X or Z if they are the only thing in the value. */
      switch (wid % 3) {
	  case 1:
	    if (val == 2) val = 42;
	    else if (val == 3) val = 63;
	    break;
	  case 2:
	    if (val == 10) val = 42;
	    else if (val == 15) val = 63;
	    break;
      }

      if (dwid > 0) rbuf[0] = oct_digits[val];

      vp->value.str = rbuf;
}

static void format_vpiHexStrVal(const vvp_signal_value*sig, int base, unsigned wid,
                                s_vpi_value*vp)
{
      unsigned dwid = (wid + 3) / 4;
      char *rbuf = static_cast<char *>(need_result_buf(dwid+1, RBUF_VAL));
      long end = base + (signed)wid;
      long ssize = (signed)sig->value_size();
      unsigned val = 0;

      rbuf[dwid] = 0;
      for (long idx = base ;  idx < end ;  idx += 1) {
	    unsigned bit = 0;
	    if (idx < 0 || idx >= ssize) {
                  bit = 2; // BIT4_X
	    } else {
                  switch (sig->value(idx)) {
		      case BIT4_0:
			bit = 0;
			break;
		      case BIT4_1:
			bit = 1;
			break;
		      case BIT4_X:
			bit = 2;
			break;
		      case BIT4_Z:
			bit = 3;
			break;
                  }
	    }
	    val |= bit << 2*((idx-base) % 4);

	    if ((idx-base) % 4 == 3) {
		dwid -= 1;
		rbuf[dwid] = hex_digits[val];
		val = 0;
	    }
      }

	/* Fill in X or Z if they are the only thing in the value. */
      switch (wid % 4) {
	  case 1:
	    if (val == 2) val = 170;
	    else if (val == 3) val = 255;
	    break;
	  case 2:
	    if (val == 10) val = 170;
	    else if (val == 15) val = 255;
	    break;
	  case 3:
	    if (val == 42) val = 170;
	    else if (val == 63) val = 255;
	    break;
      }

      if (dwid > 0) rbuf[0] = hex_digits[val];

      vp->value.str = rbuf;
}

static void format_vpiDecStrVal(const vvp_signal_value*sig, int base, unsigned wid,
                                int signed_flag, s_vpi_value*vp)
{
      unsigned hwid = wid * 30103ULL / 100000 + 3;
      char *rbuf = static_cast<char *>(need_result_buf(hwid, RBUF_VAL));
      long ssize = (signed)sig->value_size();
      long end = base + (signed)wid;

	/* Do we have an end outside of the real signal vector. */
      if (base < 0 || end > ssize) {
	    bool all_x = true;
	    if (end > ssize) end = ssize;
	    if (base < 0) base = 0;
	    for (long idx = base ;  idx < end ;  idx += 1) {
		  if (sig->value(idx) != BIT4_X) {
			all_x = false;
			break;
		  }
	    }

	    if (all_x) {
		  rbuf[0] = 'x';
	    } else {
		  rbuf[0] = 'X';
	    }
	    rbuf[1] = 0;

	    vp->value.str = rbuf;
	    return;
      }

      vvp_vector4_t vec4;
      if (base == 0 && end == ssize) {
	    sig->vec4_value(vec4);
      } else {
	    vvp_vector4_t tmp;
	    sig->vec4_value(tmp);
	    vec4 = tmp.subvalue(base, wid);
      }

      vpip_vec4_to_dec_str(vec4, rbuf, hwid, signed_flag);

      vp->value.str = rbuf;
}

static void format_vpiIntVal(const vvp_signal_value*sig, int base, unsigned wid,
                             int signed_flag, s_vpi_value*vp)
{
      vvp_vector4_t tmp;
      sig->vec4_value(tmp);
      vvp_vector4_t sub = tmp.subvalue(base, wid);

	// Normally, we'd be OK with just using long in the call to
	// vector4_to_value, but some compilers seem to take long as
	// distinct from int32_t AND int64_t. Since the condition is
	// constant, the compiler should eliminate the dead code.
      if (sizeof(vp->value.integer) == sizeof(int32_t)) {
	    int32_t val = 0;
	    vector4_to_value(sub, val, signed_flag, false);
	    vp->value.integer = val;
      } else {
	    assert(sizeof(vp->value.integer) == sizeof(int64_t));
	    int64_t val = 0;
	    vector4_to_value(sub, val, signed_flag, false);
	    vp->value.integer = val;
      }
}

static void format_vpiRealVal(const vvp_signal_value*sig, int base, unsigned wid,
                              int signed_flag, s_vpi_value*vp)
{
      vvp_vector4_t vec4(wid);
      long ssize = (signed)sig->value_size();
      long end = base + (signed)wid;
      if (end > ssize) end = ssize;

      for (long idx = (base < 0) ? 0 : base ;  idx < end ;  idx += 1) {
	    vec4.set_bit(idx-base, sig->value(idx));
      }

      vp->value.real = 0.0;
      vector4_to_value(vec4, vp->value.real, signed_flag);
}

static void format_vpiStringVal(const vvp_signal_value*sig, int base, unsigned wid,
                                s_vpi_value*vp)
{
      /* The result will use a character for each 8 bits of the
	 vector. Add one extra character for the highest bits that
	 don't form an 8 bit group. */
      char *rbuf = static_cast<char *>(need_result_buf(wid/8 + ((wid&7)!=0) + 1, RBUF_VAL));
      char *cp = rbuf;

      char tmp = 0;
      for (long idx = base+(signed)wid-1; idx >= base; idx -= 1) {
	    tmp <<= 1;

	    if (idx >=0 && idx < (signed)sig->value_size() &&
	        sig->value(idx) == BIT4_1) {
		   tmp |= 1;
	    }

	    if (((idx-base)&7)==0){
		  /* Skip leading nulls. */
		  if (tmp == 0 && cp == rbuf)
			continue;

		  /* Nulls in the middle get turned into spaces. */
		  *cp++ = tmp ? tmp : ' ';
		  tmp = 0;
	    }
      }
      *cp++ = 0;

      vp->value.str = rbuf;
}

static void format_vpiScalarVal(const vvp_signal_value*sig, int base,
                                s_vpi_value*vp)
{
      if (base >= 0 && base < (signed)sig->value_size()) {
	    switch (sig->value(base)) {
		case BIT4_0:
		  vp->value.scalar = vpi0;
		  break;
		case BIT4_1:
		  vp->value.scalar = vpi1;
		  break;
		case BIT4_X: {
		  vvp_scalar_t strn = sig->scalar_value(base);
		  if (strn.strength0() == 1) vp->value.scalar = vpiH;
		  else if (strn.strength1() == 1) vp->value.scalar = vpiL;
		  else vp->value.scalar = vpiX;
		  break;
		}
		case BIT4_Z:
		  vp->value.scalar = vpiZ;
		  break;
	    }
      } else {
	    vp->value.scalar = vpiX;
      }
}

static void format_vpiStrengthVal(const vvp_signal_value*sig, int base,
                                  unsigned wid, s_vpi_value*vp)
{
      long end = base + (signed)wid;
      s_vpi_strengthval*op;

      op = static_cast<s_vpi_strengthval*>
           (need_result_buf(wid * sizeof(s_vpi_strengthval), RBUF_VAL));

      for (long idx = base ;  idx < end ;  idx += 1) {
	    if (idx >=0 && idx < (signed)sig->value_size()) {
		  vvp_scalar_t val = sig->scalar_value(idx);

		  /* vvp_scalar_t strengths are 0-7, but the vpi strength
		     is bit0-bit7. This gets the vpi form of the strengths
		     from the vvp_scalar_t strengths. */
		  unsigned s0 = 1 << val.strength0();
		  unsigned s1 = 1 << val.strength1();

		  switch (val.value()) {
		      case BIT4_0:
			op[idx-base].logic = vpi0;
			op[idx-base].s0 = s0|s1;
			op[idx-base].s1 = 0;
			break;

		      case BIT4_1:
			op[idx-base].logic = vpi1;
			op[idx-base].s0 = 0;
			op[idx-base].s1 = s0|s1;
			break;

		      case BIT4_X:
			op[idx-base].logic = vpiX;
			op[idx-base].s0 = s0;
			op[idx-base].s1 = s1;
			break;

		      case BIT4_Z:
			op[idx-base].logic = vpiZ;
			op[idx-base].s0 = vpiHiZ;
			op[idx-base].s1 = vpiHiZ;
			break;
		  }
	    } else {
		  op[idx-base].logic = vpiX;
		  op[idx-base].s0 = vpiStrongDrive;
		  op[idx-base].s1 = vpiStrongDrive;
	    }
      }

      vp->value.strength = op;
}

static void format_vpiVectorVal(const vvp_signal_value*sig, int base, unsigned wid,
                                s_vpi_value*vp)
{
      long end = base + (signed)wid;
      unsigned int obit = 0;
      unsigned hwid = (wid + 31)/32;

      s_vpi_vecval *op = static_cast<p_vpi_vecval>
                         (need_result_buf(hwid * sizeof(s_vpi_vecval), RBUF_VAL));
      vp->value.vector = op;

      op->aval = op->bval = 0;
      for (long idx = base ;  idx < end ;  idx += 1) {
	    if (base >= 0 && base < (signed)sig->value_size()) {
		switch (sig->value(idx)) {
		case BIT4_0:
		  op->aval &= ~(1 << obit);
		  op->bval &= ~(1 << obit);
		  break;
		case BIT4_1:
		  op->aval |= (1 << obit);
		  op->bval &= ~(1 << obit);
		  break;
		case BIT4_X:
		  op->aval |= (1 << obit);
		  op->bval |= (1 << obit);
		  break;
		case BIT4_Z:
		  op->aval &= ~(1 << obit);
		  op->bval |= (1 << obit);
		  break;
		}
	    } else {  /* BIT4_X */
		  op->aval |= (1 << obit);
		  op->bval |= (1 << obit);
	    }

	    obit++;
	    if (!(obit % 32)) {
		  op += 1;
		  if ((op - vp->value.vector) < (ptrdiff_t)hwid)
			op->aval = op->bval = 0;
		  obit = 0;
	    }
      }
}

/*
 * implement vpi_get for vpiReg objects.
 */
static int signal_get(int code, vpiHandle ref)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);

      switch (code) {
	  case vpiLineNo:
	    return rfp->get_source_lineno();

	  case vpiSigned:
	    return rfp->signed_flag != 0;

	  case vpiTagged:
	    /* A packed tagged union reports its declared tag; an untagged union
	       is not tagged. A whole unpacked union is an object-backed variable
	       that reports its tag through __vpiCobjectVar::vpi_get. */
	    if (rfp->typespec &&
	        rfp->typespec->get_type_code() == vpiUnionTypespec)
		  return vpi_get(vpiTagged, rfp->typespec);
	    return 0;

	  case vpiSoft:
	    if (rfp->typespec &&
	        rfp->typespec->get_type_code() == vpiUnionTypespec)
		  return vpi_get(vpiSoft, rfp->typespec);
	    return 0;

	  case vpiArray:
	    return rfp->is_netarray != 0;

	  case vpiArrayMember:
	    return rfp->is_netarray != 0;

	  case vpiStructUnionMember:
	    if (rfp->aggregate_parent) return 1;
	    if (rfp->get_type_code() == vpiNetBit) return vpiUndefined;
	    return rfp->packed_parent &&
	           (rfp->packed_parent->get_vpi_type_code() == vpiStructVar ||
	            rfp->packed_parent->get_vpi_type_code() == vpiUnionVar ||
	            rfp->packed_parent->get_vpi_type_code() == vpiStructNet ||
	            rfp->packed_parent->get_vpi_type_code() == vpiUnionNet);

	  case vpiPackedArrayMember:
	    if (rfp->packed_parent &&
	        rfp->packed_parent->get_vpi_type_code() == vpiPackedArrayVar &&
	        (rfp->get_vpi_type_code() == vpiPackedArrayVar ||
	         rfp->get_vpi_type_code() == vpiStructVar ||
	         rfp->get_vpi_type_code() == vpiUnionVar ||
	         rfp->get_vpi_type_code() == vpiStructNet ||
	         rfp->get_vpi_type_code() == vpiUnionNet ||
	         rfp->get_vpi_type_code() == vpiEnumVar))
	      return 1;
	    if (rfp->get_type_code() != vpiNet &&
		rfp->get_type_code() != vpiNetBit)
		  return 0;
	    if (rfp->packed_depth > 0 &&
		rfp->packed_depth < rfp->packed_ranges.size())
		  return 1;
	    if (rfp->typespec) {
		  int type = vpi_get(vpiType, rfp->typespec);
		  return type == vpiStructTypespec || type == vpiUnionTypespec ||
		         type == vpiEnumTypespec;
	    }
	    return 0;

	  case vpiPacked:
	    if (rfp->interconnect_vpi_type() == vpiInterconnectArray) return 1;
	    if (rfp->aggregate_struct_net) return 0;
	    if (rfp->get_vpi_type_code() == vpiStructVar ||
	        rfp->get_vpi_type_code() == vpiUnionVar ||
	        rfp->get_vpi_type_code() == vpiStructNet ||
	        rfp->get_vpi_type_code() == vpiUnionNet)
	      return vpi_get(vpiPacked, rfp->typespec);
	    return rfp->get_vpi_type_code() == vpiPackedArrayVar;

	  case vpiIndex: // The rightmost index of a multidimensional array.
	    if (rfp->has_packed_index)
		  return rfp->packed_index.get_value();
	    if (rfp->is_netarray) {
		  s_vpi_value vp;
		  vp.format = vpiIntVal;
		  vpi_get_value(vpip_net_word_index(rfp->within.parent,
						    rfp->id.index), &vp);
		  return vp.value.integer;
	    } else {
		  return vpiUndefined;
	    }

	  case vpiSize:
	    if (rfp->aggregate_struct_net) return 0;
	    if (rfp->interconnect_vpi_type() == vpiInterconnectArray)
		  return rfp->packed_ranges[rfp->packed_depth].width();
	    return rfp->width();

	  case vpiNetType:
	    if (rfp->aggregate_struct_net) return rfp->declared_net_type;
	    if (rfp->is_interconnect) return vpiInterconnect;
	    if (rfp->packed_view_parent)
		  return vpi_get(code, rfp->packed_view_parent);
	    if (rfp->is_netarray)
		  return vpi_get(code, rfp->within.parent);
	    if (ref->get_type_code()==vpiNet)
		  return rfp->declared_net_type;
	    else
		  return vpiUndefined;

	  case vpiChargeStrength:
	    if (rfp->packed_view_parent)
		  return vpi_get(code, rfp->packed_view_parent);
	    if (rfp->is_netarray)
		  return vpi_get(code, rfp->within.parent);
	    return rfp->charge_strength;

	  case vpiExpanded:
	    /* VVP exposes individual bits of vector nets, including nets
	       declared vectored (the declaration keywords are advisory). */
	    if (ref->get_type_code() == vpiNet ||
	        ref->get_type_code() == vpiNetBit)
		  return 1;
	    return vpiUndefined;

	  case vpiLeftRange:
            return rfp->msb.get_value();

	  case vpiRightRange:
            return rfp->lsb.get_value();

	  case vpiScalar:
	    if (rfp->get_vpi_type_code() == vpiPackedArrayVar ||
	        rfp->get_vpi_type_code() == vpiStructVar ||
	        rfp->get_vpi_type_code() == vpiUnionVar ||
	        rfp->get_vpi_type_code() == vpiStructNet ||
	        rfp->get_vpi_type_code() == vpiUnionNet ||
	        rfp->get_vpi_type_code() == vpiEnumVar)
	      return 0;
	    return (rfp->msb.get_value() == 0 && rfp->lsb.get_value() == 0);
	  case vpiVector:
	    if (rfp->get_vpi_type_code() == vpiPackedArrayVar ||
	        rfp->get_vpi_type_code() == vpiStructVar ||
	        rfp->get_vpi_type_code() == vpiUnionVar ||
	        rfp->get_vpi_type_code() == vpiStructNet ||
	        rfp->get_vpi_type_code() == vpiUnionNet ||
	        rfp->get_vpi_type_code() == vpiEnumVar)
	      return 1;
	    return (rfp->msb.get_value() != rfp->lsb.get_value());

          case vpiAutomatic:
            if (rfp->is_netarray)
                  return vpi_get(vpiAutomatic, rfp->within.parent);
            return rfp->automatic_storage ? 1 : 0;

          case vpiCovered:
          case vpiCoveredMax:
          case vpiCoveredCount:
            return vpip_toggle_signal_property(rfp, code);

          case vpiConstantSelect:
            return !rfp->automatic_storage && !rfp->is_netarray &&
                   !rfp->packed_parent;

          case vpiAllocScheme:
            return rfp->automatic_storage ? vpiAutomaticScheme
                                          : vpiOtherScheme;

#ifdef BR916_STOPGAP_FIX
          case _vpiFromThr:
            return _vpiNoThr;
#endif

	  default: {
	    char message[64];
	    snprintf(message, sizeof message,
		     "unknown signal_get property %d", code);
	    fprintf(stderr, "VPI error: %s.\n", message);
	    vpip_set_error(vpiError, message);
	    return vpiUndefined;
	  }
      }
}

/*
 * implement vpi_get64 for vpiReg objects.
 */
static int64_t signal_get64(int code, vpiHandle ref)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);

      switch (code) {
	    // This private property must return zero when undefined.
	  case _vpiNexusId:
	    if (rfp->msb.get_value() == rfp->lsb.get_value())
		  return reinterpret_cast<int64_t>(rfp->node);
	    return 0;

	  default:
	    fprintf(stderr, "VPI error: unknown signal_get64 property %d.\n",
	            code);
	    return vpiUndefined;
      }
}

static char* signal_get_str(int code, vpiHandle ref)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);

	if (code == vpiFile) {
	    if (rfp->has_source_loc()
		&& rfp->get_source_file_idx() < file_names.size())
		  return simple_set_rbuf_str(file_names[rfp->get_source_file_idx()]);
	    return NULL;
      }

      if ((code != vpiName) && (code != vpiFullName)) return NULL;

      if (rfp->aggregate_name && rfp->aggregate_parent) {
	    if (code == vpiName)
		  return simple_set_rbuf_str(rfp->aggregate_name);
	    const char*base = vpi_get_str(vpiFullName, rfp->aggregate_parent);
	    std::string full = base ? base : "";
	    if (!full.empty()) full += ".";
	    full += rfp->aggregate_name;
	    return simple_set_rbuf_str(full.c_str());
      }

      char *nm;
      const char *ixs;
      std::string index_text;
      if (rfp->is_netarray) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(rfp->within.parent);
	    vpip_net_word_index(rfp->within.parent, rfp->id.index, 0,
				&index_text);
	    if (arr && arr->aggregate_name && arr->aggregate_parent) {
		  std::string local = arr->aggregate_name;
		  local += "[";
		  local += index_text;
		  local += "]";
		  if (code == vpiName) return simple_set_rbuf_str(local.c_str());
		  const char*base = ::vpi_get_str(vpiFullName,
						  arr->aggregate_parent);
		  std::string full = base ? base : "";
		  if (!full.empty()) full += ".";
		  full += local;
		  return simple_set_rbuf_str(full.c_str());
	    }
	    nm = strdup(vpi_get_str(vpiName, rfp->within.parent));
	    ixs = index_text.c_str();
      } else {
	    nm = strdup(rfp->id.name);
	    ixs = NULL;
      }

	/* The scope information is added here for vpiFullName. */
      char *rbuf = generic_get_str(code, vpip_scope(rfp), nm, ixs);
      free(nm);
      return rbuf;
}

static vpiHandle signal_get_handle(int code, vpiHandle ref)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);

      switch (code) {

	  case vpiParent:
	    if (rfp->aggregate_parent) return rfp->aggregate_parent;
	    if (rfp->is_interconnect) {
		  if (rfp->packed_view_parent) return rfp->packed_view_parent;
		  if (rfp->is_netarray)
			return static_cast<__vpiArray*>(rfp->within.parent)
			      ->interconnect_word_parent(rfp->array_word_addr);
	    }
	    if (rfp->packed_parent) return rfp->packed_parent;
	    return rfp->is_netarray? rfp->within.parent : NULL;

	  case vpiIndex:
	    if (rfp->has_packed_index) return &rfp->packed_index;
	    return rfp->is_netarray
		  ? vpip_net_word_index(rfp->within.parent, rfp->id.index)
		  : NULL;

	  case vpiLeftRange:
	    return &rfp->msb;
	  case vpiRightRange:
	    return &rfp->lsb;

	  case vpiScope:
	    return vpip_scope(rfp);

	  case vpiModule:
	    return vpip_module(vpip_scope(rfp));

	  case vpiTypespec:
	    if (rfp->interconnect_vpi_type() == vpiInterconnectArray)
		  return nullptr;
	    if (!rfp->typespec) {
		  int type_code = rfp->get_type_code();
		  if (type_code == vpiReg || type_code == vpiBitVar) {
			int type = type_code == vpiReg ? vpiLogicTypespec
			                               : vpiBitTypespec;
			rfp->typespec = vpip_make_vector_typespec(
			      type, rfp->msb.get_value(), rfp->lsb.get_value(),
			      rfp->signed_flag != 0);
		  } else if (type_code == vpiIntVar) {
			rfp->typespec = vpip_make_builtin_typespec(vpiIntTypespec);
		  }
	    }
	    return rfp->typespec;
      }

      return 0;
}

static vpiHandle signal_iterate(int code, vpiHandle ref)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);

      if (vpiHandle conn = vpip_conn_iterate(code, ref)) return conn;

      if (code == vpiElement) {
	    if (rfp->interconnect_vpi_type() != vpiInterconnectArray &&
	        rfp->get_vpi_type_code() != vpiPackedArrayVar)
	      return 0;
	    if (rfp->packed_depth >= rfp->packed_ranges.size())
	      return 0;
	    const __vpiSignal::packed_range_t&range =
		  rfp->packed_ranges[rfp->packed_depth];
	    int64_t left = range.left;
	    int64_t right = range.right;
	    uint64_t count = static_cast<uint64_t>(
		  left >= right ? left - right : right - left) + 1;
	    if (count > UINT_MAX) return 0;
	    vpiHandle*args = new vpiHandle[static_cast<size_t>(count)];
	    int64_t step = left <= right ? 1 : -1;
	    for (uint64_t idx = 0; idx < count; idx += 1)
		  args[idx] = rfp->get_index(static_cast<int>(left + step * idx));
	    return vpip_make_iterator(static_cast<unsigned>(count), args, true);
      }

      if (code == vpiMember) {
	    if (rfp->aggregate_struct_net) {
		  std::vector<vpiHandle> members;
		  for (vpiHandle child : rfp->aggregate_children)
			if (child) members.push_back(child);
		  if (members.empty()) return 0;
		  vpiHandle*args = static_cast<vpiHandle*>(
			malloc(members.size() * sizeof(vpiHandle)));
		  copy(members.begin(), members.end(), args);
		  return vpip_make_iterator(members.size(), args, true);
	    }
	    if (!packed_struct_members_(rfp)) return 0;
	    size_t count = rfp->packed_children.size();
	    vpiHandle*args = new vpiHandle[count];
	    for (size_t idx = 0; idx < count; idx += 1)
		  args[idx] = rfp->packed_children[idx];
	    return vpip_make_iterator(count, args, true);
      }

      if (code == vpiRange) {
	    const std::vector<__vpiSignal::packed_range_t>&ranges =
		  rfp->declared_packed_ranges.empty()
		  ? rfp->packed_ranges : rfp->declared_packed_ranges;
	    unsigned depth = rfp->declared_packed_ranges.empty()
		  ? rfp->packed_depth : 0;
	    unsigned count = ranges.size() - depth;
	    if (count == 0) return 0;
	    vpiHandle*args = new vpiHandle[count];
	    for (unsigned idx = 0; idx < count; idx += 1) {
		  const __vpiSignal::packed_range_t&range =
			  ranges[depth + idx];
		  args[idx] = vpip_make_range(range.left, range.right);
	    }
	    return vpip_make_iterator(count, args, true);
      }

      if (code == vpiIndex) {
	    if (rfp->is_interconnect)
		  return vpip_iterate_interconnect_indices(rfp);
	    unsigned count = 0;
	    __vpiSignal*root = rfp;
	    for (__vpiSignal*cur = rfp; cur && cur->has_packed_index;
	         cur = cur->packed_view_parent) {
		  count += 1;
		  root = cur->packed_view_parent;
	    }
	    std::vector<vpiHandle> unpacked;
	    if (root->is_netarray)
		  vpip_net_word_index(root->within.parent, root->id.index,
				      &unpacked);
	    count += unpacked.size();
	    if (count == 0) return NULL;

	    vpiHandle*args = (vpiHandle*)malloc(count * sizeof(vpiHandle));
	    unsigned idx = 0;
	    for (__vpiSignal*cur = rfp; cur && cur->has_packed_index;
	         cur = cur->packed_view_parent)
		  args[idx++] = &cur->packed_index;
	    for (vpiHandle index : unpacked) args[idx++] = index;
	    return vpip_make_iterator(count, args, true);
      }

      return 0;
}

void __vpiSignal::make_bits()
{
      assert(bits == NULL);
      bits = new struct __vpiBit[width() + 1];

	// Make word[-1] point to the parent.
      bits->parent = this;
	// Now point to word[0].
      bits += 1;

	// Update each bit to point to the base
      struct __vpiBit*base = bits;
      for (unsigned idx = 0; idx < width(); idx += 1) {
	    base[idx].bit0 = base;
	    int real_idx;
	    if (msb.get_value() >= lsb.get_value()) {
		  real_idx = idx + lsb.get_value();
	    } else {
		  real_idx = lsb.get_value() - idx;
	    }
	    base[idx].index = new __vpiDecConst(real_idx);
      }
}

vpiHandle __vpiSignal::get_index(int idx)
{
      if (is_interconnect && is_netarray && declared_packed_ranges.empty())
            return nullptr;

	/* Check to see if the index is in range. */
      if (msb.get_value() >= lsb.get_value()) {
	    if ((idx > msb.get_value()) || (idx < lsb.get_value())) return 0;
      } else {
	    if ((idx < msb.get_value()) || (idx > lsb.get_value())) return 0;
      }

	/* Normalize the index */
      unsigned norm_idx;
      if (msb.get_value() >= lsb.get_value()) {
	    norm_idx = idx - lsb.get_value();
      } else {
	    norm_idx = lsb.get_value() - idx;
      }

      if (!packed_ranges.empty() && packed_depth < packed_ranges.size()) {
            if (packed_children.empty()) {
                  int64_t left = msb.get_value();
                  int64_t right = lsb.get_value();
                  uint64_t count = static_cast<uint64_t>(
                        left >= right ? left - right : right - left) + 1;
                  assert(count <= UINT_MAX);
                  packed_children.resize(static_cast<size_t>(count), nullptr);
            }
            if (!packed_children[norm_idx]) {
                  unsigned remaining = packed_base_width
			? packed_base_width : 1;
                  for (size_t dim = packed_depth + 1;
                       dim < packed_ranges.size(); dim += 1) {
                        const packed_range_t&range = packed_ranges[dim];
                        int64_t left = range.left;
                        int64_t right = range.right;
                        uint64_t count = static_cast<uint64_t>(
                              left >= right ? left - right : right - left) + 1;
                        assert(count <= UINT_MAX &&
                               remaining <= UINT_MAX / count);
                        remaining *= static_cast<unsigned>(count);
                  }
                  packed_children[norm_idx] = make_packed_signal_view_(
                        this, idx, value_base + norm_idx * remaining,
                        remaining);
            }
            return packed_children[norm_idx];
      }

      /* A scalar is the final selected packed element. It has no further
         indexable packed dimension even though its declared index is kept
         in msb/lsb for VPI range properties. */
      if (!packed_ranges.empty() && packed_depth >= packed_ranges.size())
            return 0;

      if (bits == NULL) make_bits();

      return &(bits[norm_idx].as_bit);
}

void __vpiSignal::get_bit_value(const struct __vpiBit*bit, p_vpi_value vp)
{
      unsigned index = value_base + bit->get_norm_index();

      vvp_signal_value*vsig = vvp_fil_signal_value(node->fil);
      assert(vsig);

      if (vp->format == vpiObjTypeVal) {
	    vp->format = vpiIntVal;
      }

      switch (vp->format) {
	case vpiBinStrVal:
            format_vpiBinStrVal(vsig, index, 1, vp);
	    break;

	case vpiOctStrVal:
            format_vpiOctStrVal(vsig, index, 1, vp);
	    break;

	case vpiDecStrVal:
            format_vpiDecStrVal(vsig, index, 1, false, vp);
	    break;

	case vpiHexStrVal:
            format_vpiHexStrVal(vsig, index, 1, vp);
	    break;

	case vpiStringVal:
            format_vpiStringVal(vsig, index, 1, vp);
	    break;

	case vpiIntVal:
            format_vpiIntVal(vsig, index, 1, false, vp);
	    break;

	case vpiRealVal:
            format_vpiRealVal(vsig, index, 1, false, vp);
	    break;

	case vpiScalarVal:
            format_vpiScalarVal(vsig, index, vp);
	    break;

        case vpiStrengthVal:
            format_vpiStrengthVal(vsig, index, 1, vp);
            break;

	case vpiVectorVal:
            format_vpiVectorVal(vsig, index, 1, vp);
	    break;

	default:
	    fprintf(stderr, "internal error: get_value() "
		    "type %d is not implemented for bit "
		    "select %s[%d] in scope %s.\n",
		    (int)vp->format, vpi_get_str(vpiName),
		    bit->get_index(),
	            vpip_scope(this)->scope_name());
	    assert(0);
      };
}

vpiHandle __vpiSignal::put_bit_value(struct __vpiBit*bit, p_vpi_value vp, int flags)
{
      vvp_force_statement_context stmt_context(0);
      unsigned index = value_base + bit->get_norm_index();
      vvp_net_ptr_t dest(node, 0);
      vvp_vector4_t val = vec4_from_vpi_value(vp, 1);

      if ((flags == vpiForceFlag) || (flags == vpiReleaseFlag)) {
	      // M12-3: force/release a single bit-select (sig[i]) — a
	      // width-1 case of the part-select force path.
	    vvp_signal_value*sig = node->fil
		  ? vvp_fil_signal_value(node->fil) : 0;
	    if (!sig) {
		  fprintf(stderr, "vpi error: vpi_put_value() force/release "
			  "on %s: object cannot carry a force.\n",
			  bit->as_bit.vpi_get_str(vpiFullName));
		  return NULL;
	    }
	    unsigned sig_size = sig->value_size();
	    if (index >= sig_size)
		  return NULL;
	    bool net_flag = (get_type_code() == vpiNet);
	    bool full_sig = (sig_size == 1);

	    if (flags == vpiReleaseFlag) {
		  node->fil->force_unlink();
		  if (full_sig)
			node->fil->release(dest, net_flag);
		  else
			node->fil->release_pv(dest, index, 1, net_flag);
		  node->fil->run_force_callbacks(cbRelease, index, 1);
		  node->fun->force_flag(true);
		  return &bit->as_bit;
	    }

	      // vpiForceFlag: force this one bit, leaving the others.
	    if (full_sig) {
		  vvp_vector2_t mask (vvp_vector2_t::FILL1, sig_size);
		  node->force_vec4(val, mask);
	    } else {
		  vvp_vector2_t mask (vvp_vector2_t::FILL0, sig_size);
		  mask.set_bit(index, 1);
		    // force_vec4 propagates every bit, so seed the
		    // unforced bits with the signal's current value.
		  vvp_vector4_t tmp (sig_size, BIT4_Z);
		  sig->vec4_value(tmp);
		  tmp.set_vec(index, val);
		  node->force_vec4(tmp, mask);
	    }
	    return &bit->as_bit;
      }

      if ((get_type_code() == vpiNet) &&
          !dynamic_cast<vvp_island_port*>(node->fun)) {
	    node->send_vec4_pv(val, index, width(),
	                            vthread_get_wt_context());
      } else {
	    vvp_send_vec4_pv(dest, val, index, width(),
	                     vthread_get_wt_context());
      }

	// This is not a scheduled event so there is no event to return
      return NULL;
}

static vpiHandle signal_index(int idx, vpiHandle ref)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);
      return rfp->get_index(idx);
}

unsigned __vpiSignal::width(void) const
{
      if (value_width) return value_width;
      unsigned wid = (msb.get_value() >= lsb.get_value())
	    ? (msb.get_value() - lsb.get_value() + 1)
	    : (lsb.get_value() - msb.get_value() + 1);

      return wid;
}

void vpip_trim_packed_base_dimension(__vpiSignal*sig)
{
      if (!sig || !sig->typespec || sig->declared_packed_ranges.empty())
	    return;

      vpiHandle spec = sig->typespec;
      int type = spec ? spec->get_type_code() : 0;
      while (spec && type == vpiPackedArrayTypespec) {
	    spec = spec->vpi_handle(vpiElemTypespec);
	    type = spec ? spec->get_type_code() : 0;
      }
      if (type != vpiStructTypespec && type != vpiUnionTypespec &&
	  type != vpiEnumTypespec)
	    return;

      const __vpiSignal::packed_range_t&last =
	    sig->declared_packed_ranges.back();
      unsigned last_width = static_cast<unsigned>(
	    labs(static_cast<long>(last.left) - last.right) + 1);
      if (!sig->packed_base_width) {
	    if (sig->declared_packed_ranges.size() <= 1)
		  return;
	    int leaf_width = spec ? vpi_get(vpiSize, spec) : 0;
	    if (leaf_width <= 0
		|| last_width != static_cast<unsigned>(leaf_width))
		  return;
	    sig->packed_base_width = static_cast<unsigned>(leaf_width);
      }
      if (last_width != sig->packed_base_width) return;

      sig->declared_packed_ranges.pop_back();
      sig->packed_ranges = sig->declared_packed_ranges;
      sig->packed_depth = 0;
}

/* Return true when a tagged-union member's declared alternative is the
   active one. A frontier tag with X/Z bits or a different member index is
   inactive. */
static bool tagged_member_active_(const __vpiSignal*rfp)
{
      const __vpiSignal*parent = rfp->tagged_parent;
      if (!parent) return true;
      if (rfp->tagged_tag_width == 0) return true;
      if (rfp->tagged_tag_width > 32) return false;
      vvp_signal_value*vsig = vvp_fil_signal_value(parent->node->fil);
      assert(vsig);
      unsigned long long tag = 0;
      unsigned base = parent->value_base + rfp->tagged_payload_width;
      for (unsigned idx = 0; idx < rfp->tagged_tag_width; idx += 1) {
	    vvp_bit4_t bit = vsig->value(base + idx);
	    if (bit == BIT4_1) tag |= 1ULL << idx;
	    else if (bit != BIT4_0) return false;
      }
      return tag == rfp->tagged_member_index;
}

/*
 * The get_value method reads the values of the functors and returns
 * the vector to the caller. This causes no side-effect, and reads the
 * variables like a %load would.
 */
static void signal_get_value(vpiHandle ref, s_vpi_value*vp)
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);

      unsigned wid = rfp->width();
      if (rfp->tagged_parent && !tagged_member_active_(rfp)) {
	    vpip_set_error(vpiError,
			   "tagged union member is inactive");
	    vvp_vector4_t unknown(wid, BIT4_X);
	    if (vp->format == vpiObjTypeVal)
		  vp->format = wid == 1 ? vpiScalarVal : vpiVectorVal;
	    vpip_vec4_get_value(unknown, wid, rfp->signed_flag, vp);
	    return;
      }
      unsigned base = rfp->value_base;

      vvp_signal_value*vsig = vvp_fil_signal_value(rfp->node->fil);
      assert(vsig);

      switch (vp->format) {

	  case vpiIntVal:
	    format_vpiIntVal(vsig, base, wid, rfp->signed_flag, vp);
	    break;

	  case vpiTimeVal: {
		  vvp_vector4_t vec4;
		  vsig->vec4_value(vec4);
		  vpip_vec4_get_value(vec4.subvalue(base, wid), wid,
				      rfp->signed_flag, vp);
		  break;
	  }

	  case vpiScalarVal:
	    format_vpiScalarVal(vsig, base, vp);
	    break;

	  case vpiStrengthVal:
	    format_vpiStrengthVal(vsig, base, wid, vp);
	    break;

	  case vpiBinStrVal:
	    format_vpiBinStrVal(vsig, base, wid, vp);
	    break;

	  case vpiHexStrVal:
	    format_vpiHexStrVal(vsig, base, wid, vp);
	    break;

	  case vpiOctStrVal:
	    format_vpiOctStrVal(vsig, base, wid, vp);
	    break;

	  case vpiDecStrVal:
	    format_vpiDecStrVal(vsig, base, wid, rfp->signed_flag, vp);
	    break;

	  case vpiStringVal:
	    format_vpiStringVal(vsig, base, wid, vp);
	    break;

	  case vpiVectorVal:
	    format_vpiVectorVal(vsig, base, wid, vp);
	    break;

	  case vpiRealVal:
	    format_vpiRealVal(vsig, base, wid, rfp->signed_flag, vp);
	    break;

	  case vpiObjTypeVal:
	    if (rfp->get_type_code() == vpiIntegerVar) {
		  vp->format = vpiIntVal;
		  format_vpiIntVal(vsig, base, wid, rfp->signed_flag, vp);
	    } else if (rfp->get_type_code() == vpiTimeVar) {
		  static struct t_vpi_time time_value;
		  vvp_vector4_t vec4;
		  vvp_time64_t time_bits = 0;
		  vsig->vec4_value(vec4);
		  vvp_vector4_t sub = vec4.subvalue(base, wid);
		  vector4_to_value(sub, time_bits, false, false);
		  vp->format = vpiTimeVal;
		  vp->value.time = &time_value;
		  vp->value.time->type = vpiSimTime;
		  vpip_time_to_timestruct(vp->value.time, time_bits);
	    } else if (wid == 1) {
		  vp->format = vpiScalarVal;
		  format_vpiScalarVal(vsig, base, vp);
	    } else {
		  vp->format = vpiVectorVal;
		  format_vpiVectorVal(vsig, base, wid, vp);
	    }
	    break;

	  default: {
	    char message[80];
	    snprintf(message, sizeof message, "vpi_get_value: unsupported value format %d",
		     (int)vp->format);
	    vpip_set_error(vpiError, message);
	    break;
	  }
      }
}

/*
 * The put_value method writes the value into the vector, and returns
 * the affected ref. This operation works much like the %set or
 * %assign instructions and causes all the side-effects that the
 * equivalent instruction would cause.
 */

static vvp_vector4_t from_stringval(const char*str, unsigned wid)
{
      unsigned idx;
      const char*cp;

      cp = str + strlen(str);
      idx = 0;

      vvp_vector4_t val(wid, BIT4_0);

      while ((idx < wid) && (cp > str)) {
	    unsigned byte = *--cp;
	    int bit;

	    for (bit = 0 ;  (bit < 8) && (idx < wid) ;  bit += 1) {
		  if (byte & 1)
			val.set_bit(idx, BIT4_1);

		  byte >>= 1;
		  idx += 1;
	    }
      }

      return val;
}

static vpiHandle signal_put_value(vpiHandle ref, s_vpi_value*vp, int flags)
{
      vvp_force_statement_context stmt_context(0);
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);
      if (rfp->tagged_parent && !tagged_member_active_(rfp)) {
	    vpip_set_error(vpiError,
			   "tagged union member is inactive");
	    return 0;
      }
      vvp_net_ptr_t dest(rfp->node, 0);
      int storage_type = ref->get_type_code();
      bool net_flag = storage_type == vpiNet || storage_type == vpiNetBit;
      unsigned wid = rfp->width();
      unsigned base = rfp->value_base;
      vvp_signal_value*sig = vvp_fil_signal_value(rfp->node->fil);
      assert(sig);
      unsigned full_width = sig->value_size();
      bool full_sig = base == 0 && wid == full_width;

	/* If this is a release, then we are not really putting a
	   value. Instead, issue a release "command" to the signal
	   node to cause it to release a forced value. Note that
	   if this net is attached to an island, we need to rerun
	   the calculations immediately so we can return the
	   released value. */
      if (flags == vpiReleaseFlag) {
	    assert(rfp->node->fil);
	    rfp->node->fil->force_unlink();
	    if (full_sig) rfp->node->fil->release(dest, net_flag);
	    else rfp->node->fil->release_pv(dest, base, wid, net_flag);
	    rfp->node->fil->run_force_callbacks(cbRelease, base, wid);
	    rfp->node->fun->force_flag(true);
	    signal_get_value(ref, vp);
	    return ref;
      }

	/* Make a vvp_vector4_t vector to receive the translated value
	   that we are going to poke. This will get populated
	   differently depending on the format. */
      vvp_vector4_t val = vec4_from_vpi_value(vp, wid);

      /* The struct handle masks the underlying two-state variable type. */
      if ((storage_type == vpiBitVar || storage_type == vpiByteVar ||
           storage_type == vpiShortIntVar || storage_type == vpiIntVar ||
           storage_type == vpiLongIntVar) &&
          (rfp->get_vpi_type_code() == vpiStructVar ||
           rfp->get_vpi_type_code() == vpiStructNet))
            val.cast2();

      if (flags == vpiForceFlag) {
	    if (full_sig) {
	          vvp_vector2_t mask(vvp_vector2_t::FILL1, full_width);
	          rfp->node->force_vec4(val, mask);
	    } else {
	          vvp_vector2_t mask(vvp_vector2_t::FILL0, full_width);
	          for (unsigned idx = 0; idx < wid; idx += 1)
	                mask.set_bit(base + idx, 1);
	          vvp_vector4_t tmp(full_width, BIT4_Z);
	          sig->vec4_value(tmp);
	          tmp.set_vec(base, val);
	          rfp->node->force_vec4(tmp, mask);
	    }
      } else if (net_flag && !dynamic_cast<vvp_island_port*>(rfp->node->fun)) {
	    if (full_sig) rfp->node->send_vec4(val, vthread_get_wt_context());
	    else rfp->node->send_vec4_pv(val, base, full_width,
	                                vthread_get_wt_context());
      } else {
	    if (full_sig) vvp_send_vec4(dest, val, vthread_get_wt_context());
	    else vvp_send_vec4_pv(dest, val, base, full_width,
	                         vthread_get_wt_context());
      }
      return ref;
}

vvp_vector4_t vec4_from_vpi_value(s_vpi_value*vp, unsigned wid)
{
      vvp_vector4_t val (wid, BIT4_0);

      switch (vp->format) {

	  case vpiIntVal: {
		long vpi_val = vp->value.integer;
		for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
		      vvp_bit4_t bit = (vpi_val & 1) ? BIT4_1 : BIT4_0;
		      val.set_bit(idx, bit);
		      vpi_val >>= 1;
		}
		break;
	  }

	  case vpiVectorVal:
	    for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
		  unsigned long aval = vp->value.vector[idx/32].aval;
		  unsigned long bval = vp->value.vector[idx/32].bval;
		  aval >>= idx%32;
		  bval >>= idx%32;
		  int bitmask = (aval&1) | ((bval<<1)&2);
		  vvp_bit4_t bit = scalar_to_bit4(bitmask);
		  val.set_bit(idx, bit);
	    }
	    break;
	  case vpiBinStrVal:
	    vpip_bin_str_to_vec4(val, vp->value.str);
	    break;
	  case vpiOctStrVal:
	    vpip_oct_str_to_vec4(val, vp->value.str);
	    break;
	  case vpiDecStrVal:
	    vpip_dec_str_to_vec4(val, vp->value.str);
	    break;
	  case vpiHexStrVal:
	    vpip_hex_str_to_vec4(val, vp->value.str);
	    break;
	  case vpiScalarVal:
	    val.set_bit(0, scalar_to_bit4(vp->value.scalar));
	    break;
	  case vpiStringVal:
	    val = from_stringval(vp->value.str, wid);
	    break;
	  case vpiRealVal:
	    val = vvp_vector4_t(wid, vp->value.real);
	    break;

	  default:
	    fprintf(stderr, "vvp internal error: put_value: "
		    "value type %d not implemented here.\n",
		    (int)vp->format);
	    assert(0);

      }

      return val;
}

int __vpiSignal::vpi_get(int code)
{ return signal_get(code, this); }

int64_t __vpiSignal::vpi_get64(int code)
{ return signal_get64(code, this); }

char* __vpiSignal::vpi_get_str(int code)
{ return signal_get_str(code, this); }

void __vpiSignal::vpi_get_value(p_vpi_value val)
{
      if (interconnect_vpi_type() == vpiInterconnectArray)
	    __vpiHandle::vpi_get_value(val);
      else
	    signal_get_value(this, val);
}

int __vpiSignal::get_vpi_type_code(void) const
{
      if (!typespec) return get_type_code();
      int type = typespec->get_type_code();
      bool net = get_type_code() == vpiNet || get_type_code() == vpiNetBit;
      int object_type;
      switch (type) {
	  case vpiStructTypespec:
	    object_type = net ? vpiStructNet : vpiStructVar;
	    break;
	  case vpiUnionTypespec:
	    object_type = net ? vpiUnionNet : vpiUnionVar;
	    break;
	  case vpiEnumTypespec: object_type = vpiEnumVar; break;
	  case vpiPackedArrayTypespec:
	    if (packed_depth < packed_ranges.size()) return vpiPackedArrayVar;
	    return get_type_code();
	  default: return get_type_code();
      }
      if (packed_depth < packed_ranges.size()) return vpiPackedArrayVar;
      return object_type;
}

int __vpiSignal::interconnect_vpi_type(void) const
{
      if (!is_interconnect) return 0;
      return packed_depth < interconnect_packed_rank
            ? vpiInterconnectArray : vpiInterconnectNet;
}

vpiHandle __vpiSignal::vpi_put_value(p_vpi_value val, int flags)
{ return signal_put_value(this, val, flags); }

vpiHandle __vpiSignal::vpi_handle(int code)
{ return signal_get_handle(code, this); }

vpiHandle __vpiSignal::vpi_iterate(int code)
{ return signal_iterate(code, this); }

vpiHandle __vpiSignal::vpi_index(int idx)
{ return signal_index(idx, this); }

/* A task/function ref formal is a reference object in the VPI object model,
   even though its signal handle remains the simulator's access path for
   reads and writes. Keep that signal handle behind this VPI facade and
   resolve vpiActual from the currently executing activation. */
class __vpiRefObj : public __vpiHandle {
    public:
      explicit __vpiRefObj(vpiHandle formal) : formal_(formal) { }
      int get_type_code(void) const override { return VPI_REF_OBJ_TYPE; }
      vvp_net_t*backing_net(void) override
      { return formal_ ? formal_->backing_net() : 0; }
      int vpi_get(int code) override
      {
	    return formal_ ? formal_->vpi_get(code) : vpiUndefined;
      }
      int64_t vpi_get64(int code) override
      { return formal_ ? formal_->vpi_get64(code) : vpiUndefined; }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiDefName) {
		  vpiHandle actual = actual_();
		  return actual ? actual->vpi_get_str(code) : 0;
	    }
	    return formal_ ? formal_->vpi_get_str(code) : 0;
      }
      void vpi_get_value(p_vpi_value val) override
      { if (formal_) formal_->vpi_get_value(val); }
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override
      { return formal_ ? formal_->vpi_put_value(val, flags) : 0; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == VPI_ACTUAL_RELATION) return actual_();
	    if (code == vpiParent && formal_)
		  return formal_->vpi_handle(vpiScope);
	    return formal_ ? formal_->vpi_handle(code) : 0;
      }
      vpiHandle vpi_iterate(int code) override
      { return formal_ ? formal_->vpi_iterate(code) : 0; }
      vpiHandle vpi_index(int idx) override
      { return formal_ ? formal_->vpi_index(idx) : 0; }

    private:
      vpiHandle actual_()
      {
	    vvp_net_t*net = formal_ ? formal_->backing_net() : 0;
	    vvp_ref_signal_aa*ref = net
		  ? dynamic_cast<vvp_ref_signal_aa*>(net->fil) : 0;
	    return ref ? vpip_find_signal_by_net(ref->target()) : 0;
      }
      vpiHandle formal_;
};

vpiHandle vpip_wrap_refobj(vpiHandle formal)
{
      static std::map<vpiHandle, vpiHandle> refobjs;
      if (!formal) return 0;
      if (formal->get_type_code() == VPI_REF_OBJ_TYPE) return formal;
      vvp_net_t*net = formal->backing_net();
      if (!net || !dynamic_cast<vvp_ref_signal_aa*>(net->fil)) return formal;
      std::map<vpiHandle, vpiHandle>::iterator found = refobjs.find(formal);
      if (found != refobjs.end()) return found->second;
      vpiHandle refobj = new __vpiRefObj(formal);
      refobjs[formal] = refobj;
      return refobj;
}

/* The 1800-2005 and 1800-2009 compatibility modes report a class
   virtual-interface declaration as a reference object (Table 36-10 rows
   8-9). The declaration stays behind this view. */
class __vpiDeclRefObj : public __vpiHandle {
    public:
      explicit __vpiDeclRefObj(vpiHandle decl) : decl_(decl) { }
      int get_type_code(void) const override { return VPI_REF_OBJ_TYPE; }
      int vpi_get(int code) override { return decl_->vpi_get(code); }
      int64_t vpi_get64(int code) override { return decl_->vpi_get64(code); }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiType)
		  return simple_set_rbuf_str("vpiRefObj");
	    return decl_->vpi_get_str(code);
      }
      void vpi_get_value(p_vpi_value val) override
      { val->format = vpiSuppressVal; }
      vpiHandle vpi_put_value(p_vpi_value, int) override { return 0; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent || code == vpiScope)
		  return decl_->vpi_handle(vpiScope);
	    return decl_->vpi_handle(code);
      }
      vpiHandle vpi_iterate(int code) override
      { return decl_->vpi_iterate(code); }

    private:
      vpiHandle decl_;
};

vpiHandle vpip_wrap_decl_refobj(vpiHandle decl)
{
      static std::map<vpiHandle, vpiHandle> refobjs;
      if (!decl) return 0;
      std::map<vpiHandle, vpiHandle>::iterator found = refobjs.find(decl);
      if (found != refobjs.end()) return found->second;
      vpiHandle refobj = new __vpiDeclRefObj(decl);
      refobjs[decl] = refobj;
      return refobj;
}

struct signal_reg : public __vpiSignal {
      inline signal_reg() { }
      int get_type_code(void) const override { return vpiReg; }
};

struct signal_time : public __vpiSignal {
      inline signal_time() { }
      int get_type_code(void) const override { return vpiTimeVar; }
};

struct signal_integer : public __vpiSignal {
      inline signal_integer() { }
      int get_type_code(void) const override { return vpiIntegerVar; }
};

struct signal_net : public __vpiSignal {
      inline signal_net() { }
      int get_type_code(void) const override { return vpiNet; }
};

struct signal_struct_net : public __vpiSignal {
      inline signal_struct_net() { }
      int get_type_code(void) const override { return vpiStructNet; }
};

struct signal_byte : public __vpiSignal {
      inline signal_byte() { }
      int get_type_code(void) const override { return vpiByteVar; }
};

struct signal_bitvar : public __vpiSignal {
      inline signal_bitvar() { }
      int get_type_code(void) const override { return vpiBitVar; }
};


struct signal_shortint : public __vpiSignal {
      inline signal_shortint() { }
      int get_type_code(void) const override { return vpiShortIntVar; }
};

struct signal_int : public __vpiSignal {
      inline signal_int() { }
      int get_type_code(void) const override { return vpiIntVar; }
};

struct signal_longint : public __vpiSignal {
      inline signal_longint() { }
      int get_type_code(void) const override { return vpiLongIntVar; }
};

struct signal_packed_net_bit : public __vpiSignal {
      int get_type_code(void) const override { return vpiNetBit; }
};

struct signal_packed_reg_bit : public __vpiSignal {
      int get_type_code(void) const override { return vpiRegBit; }
};


static __vpiSignal*make_packed_signal_view_(__vpiSignal*parent, int index,
                                            unsigned base, unsigned width)
{
      __vpiSignal*obj = 0;
      unsigned next_depth = parent->packed_depth + 1;
      if (next_depth == parent->packed_ranges.size()) {
	    if (parent->packed_base_width && parent->typespec &&
		(parent->typespec->get_type_code() == vpiStructTypespec ||
		 parent->typespec->get_type_code() == vpiUnionTypespec ||
		 parent->typespec->get_type_code() == vpiEnumTypespec)) {
		  int type = parent->get_type_code();
		  bool net = type == vpiNet || type == vpiNetBit;
		  obj = net ? static_cast<__vpiSignal*>(new signal_net)
			    : static_cast<__vpiSignal*>(new signal_reg);
	    } else {
		  int type = parent->get_type_code();
		  bool net = type == vpiNet || type == vpiNetBit;
		  obj = net ? static_cast<__vpiSignal*>(new signal_packed_net_bit)
			    : static_cast<__vpiSignal*>(new signal_packed_reg_bit);
	    }
      } else switch (parent->get_type_code()) {
          case vpiNet: obj = new signal_net; break;
          case vpiBitVar: obj = new signal_bitvar; break;
          case vpiByteVar: obj = new signal_byte; break;
          case vpiShortIntVar: obj = new signal_shortint; break;
          case vpiIntVar: obj = new signal_int; break;
          case vpiLongIntVar: obj = new signal_longint; break;
          default: obj = new signal_reg; break;
      }

      std::string name = vpi_get_str(vpiName, parent);
      name += "[" + std::to_string(index) + "]";
      int left = index, right = index;
      if (next_depth < parent->packed_ranges.size()) {
            left = parent->packed_ranges[next_depth].left;
            right = parent->packed_ranges[next_depth].right;
      }
      fill_in_net4(obj, vpip_scope(parent), name.c_str(), left, right,
                   false, parent->node);
      obj->automatic_storage = parent->automatic_storage;
      obj->packed_ranges = parent->packed_ranges;
      obj->packed_depth = next_depth;
      obj->packed_base_width = parent->packed_base_width;
      obj->is_interconnect = parent->interconnect_vpi_type() == vpiInterconnectArray;
      if (obj->is_interconnect) {
            obj->interconnect_packed_rank = parent->interconnect_packed_rank;
            obj->interconnect_leaf_types_owner =
                  parent->interconnect_leaf_types_owner
                  ? parent->interconnect_leaf_types_owner
                  : &parent->interconnect_leaf_types;
      }
      obj->value_base = base;
      obj->value_width = width;
      obj->packed_view_parent = parent;
      if (obj->is_interconnect && next_depth == parent->packed_ranges.size()) {
            std::map<unsigned,vpiHandle>::const_iterator leaf =
                  obj->interconnect_leaf_types_owner->find(base);
            if (leaf != obj->interconnect_leaf_types_owner->end())
                  obj->typespec = leaf->second;
      } else if (parent->typespec
                 && parent->typespec->get_type_code()
                      == vpiPackedArrayTypespec
                 && parent->typespec->vpi_handle(vpiElemTypespec)) {
            obj->typespec = parent->typespec->vpi_handle(vpiElemTypespec);
      } else {
            obj->typespec = parent->typespec;
      }
      obj->packed_index = __vpiDecConst(index);
      obj->has_packed_index = true;
      obj->packed_parent = parent->packed_parent
            ? parent->packed_parent : static_cast<vpiHandle>(parent);
      return obj;
}


/*
 * IEEE 1800-2023 37.26: a packed struct/union variable has a vpiMember
 * iteration to its member variables. A member is a view of the parent's
 * bits (value_base/value_width), so value read, write and the parent's
 * typespec machinery work unchanged. Its vpiName is the member name and
 * its vpiFullName continues the parent's ("top.ps.hi").
 */
template <int CODE> struct signal_packed_member : public __vpiSignal {
      int get_type_code(void) const override { return CODE; }
      char* vpi_get_str(int str_code) override
      {
	    if (str_code != vpiFullName)
		  return __vpiSignal::vpi_get_str(str_code);
	    std::string full = ::vpi_get_str(vpiFullName, packed_view_parent);
	    full += ".";
	    full += id.name;
	    return simple_set_rbuf_str(full.c_str());
      }
};

static bool packed_struct_members_(__vpiSignal*rfp)
{
      if (rfp->aggregate_struct_net) return false;
      int type = rfp->get_vpi_type_code();
      if (type != vpiStructVar && type != vpiUnionVar
	  && type != vpiStructNet && type != vpiUnionNet) return false;
      if (!rfp->packed_children.empty()) return true;

      bool is_union = type == vpiUnionVar || type == vpiUnionNet;
      bool tagged_union = is_union && rfp->typespec &&
          rfp->typespec->get_type_code() == vpiUnionTypespec &&
          vpi_get(vpiTagged, rfp->typespec);
      vpiHandle it = vpi_iterate(vpiTypespecMember, rfp->typespec);
      std::vector<vpiHandle> members;
      while (vpiHandle m = it ? vpi_scan(it) : 0)
	    members.push_back(m);
      if (members.empty()) return false;

	// Only lay members out over a value whose width the typespec covers.
	// A tagged union also stores its discriminant above the widest payload.
      unsigned payload_width = 0;
      for (vpiHandle m : members) {
	    unsigned wid = vpi_get(vpiSize, m);
	    if (is_union) {
		  if (wid > payload_width) payload_width = wid;
	    } else {
		  if (wid > UINT_MAX - payload_width) return false;
		  payload_width += wid;
	    }
      }
      unsigned tag_width = 0;
      if (tagged_union) {
	    if (rfp->width() < payload_width) return false;
	    tag_width = rfp->width() - payload_width;
      } else if (payload_width != rfp->width()) {
	    return false;
      }
      bool net = rfp->get_type_code() == vpiNet
	    || rfp->get_type_code() == vpiNetBit;
	// Struct members are laid out MSB first; every union member starts
	// at the least significant bit (IEEE 1800-2023 7.2.1, 7.3.1).
      unsigned offset = rfp->width();
      size_t member_index = 0;
      for (vpiHandle m : members) {
	    unsigned wid = vpi_get(vpiSize, m);
	    vpiHandle mtype = vpi_handle(vpiTypespec, m);
	    if (!is_union) offset -= wid;
	    int mcode = mtype ? mtype->get_type_code() : 0;
	    const size_t tag_index = member_index++;
	    if (mcode == vpiVoidTypespec) continue;
	      // Objects share one allocator size (vpiSignal_plug), so the
	      // type code is a template argument, not a field.
	    __vpiSignal*obj;
	    if (net) obj = new signal_packed_member<vpiNet>;
	    else if (mcode == vpiBitTypespec) obj = new signal_packed_member<vpiBitVar>;
	    else obj = new signal_packed_member<vpiReg>;
	    int left = wid - 1, right = 0;
	    bool signed_flag = false;
	    if (mcode == vpiLogicTypespec || mcode == vpiBitTypespec) {
		  left = vpi_get(vpiLeftRange, mtype);
		  right = vpi_get(vpiRightRange, mtype);
		  signed_flag = vpi_get(vpiSigned, mtype) != 0;
	    }
	    fill_in_net4(obj, vpip_scope(rfp), vpi_get_str(vpiName, m),
			 left, right, signed_flag, rfp->node);
	    obj->automatic_storage = rfp->automatic_storage;
	    obj->value_base = rfp->value_base + (is_union ? 0 : offset);
	    obj->value_width = wid;
	    obj->packed_view_parent = rfp;
	    obj->packed_parent = rfp;
	    if (tagged_union) {
		  obj->tagged_parent = rfp;
		  obj->tagged_member_index = static_cast<unsigned>(tag_index);
		  obj->tagged_payload_width = payload_width;
		  obj->tagged_tag_width = tag_width;
	    }
	    if (mcode == vpiStructTypespec || mcode == vpiUnionTypespec
		|| mcode == vpiEnumTypespec) {
		  obj->typespec = mtype;
		  obj->packed_base_width = wid;
	    }
	    rfp->packed_children.push_back(obj);
      }
      return true;
}

vpiHandle vpip_packed_member_by_name(vpiHandle base, const char*name)
{
      __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(base);
      if (!rfp || !packed_struct_members_(rfp)) return 0;
      for (vpiHandle m : rfp->packed_children)
	    if (strcmp(vpi_get_str(vpiName, m), name) == 0)
		  return m;
      return 0;
}

/*
 * Construct a vpiIntegerVar object. Indicate the type using a flag
 * to minimize the code modifications. Icarus implements integers
 * as 'reg signed [31:0]'.
 */
vpiHandle vpip_make_int4(const char*name, int msb, int lsb, vvp_net_t*vec,
                         bool automatic_storage)
{
      __vpiSignal*obj = new signal_integer;
      return fill_in_var4(obj, name, msb, lsb, true, vec,
                          automatic_storage);
}

/*
 * Construct the two-state SystemVerilog variables.
 */
vpiHandle vpip_make_int2(const char*name, int msb, int lsb, bool signed_flag,
                         vvp_net_t*vec, bool automatic_storage)
{
      __vpiSignal*obj;

	// All unsigned 2-state variables are a vpiBitVar. All 2-state
	// variables with a non-zero lsb are also a vpiBitVar.
      if ((! signed_flag) || (lsb != 0) ) {
	    obj = new signal_bitvar;
      } else {
	      // These could also be bit declarations with matching
	      // information, but for now they get the apparent type.
	    switch (msb) {
		case 7:
		  obj = new signal_byte;
		  break;
		case 15:
		  obj = new signal_shortint;
		  break;
		case 31:
		  obj = new signal_int;
		  break;
		case 63:
		  obj = new signal_longint;
		  break;
		default:
		    // Every other type of bit vector is a vpiBitVar with
		    // array dimensions.
		  obj = new signal_bitvar;
		  break;
	    }
      }

      return fill_in_var4(obj, name, msb, lsb, signed_flag, vec,
                          automatic_storage);
}

/*
 * Construct a vpiReg/vpiLogicVar object. It's like a net, except for the type.
 */
vpiHandle vpip_make_var4(const char*name, int msb, int lsb,
			bool signed_flag, vvp_net_t*vec,
                        bool automatic_storage)
{
      __vpiSignal*obj = new signal_reg;
      return fill_in_var4(obj, name, msb, lsb, signed_flag, vec,
                          automatic_storage);
}

vpiHandle vpip_make_time_var(const char*name, int msb, int lsb,
			     vvp_net_t*vec, bool automatic_storage)
{
      __vpiSignal*obj = new signal_time;
      return fill_in_var4(obj, name, msb, lsb, false, vec,
                          automatic_storage);
}

#ifdef CHECK_WITH_VALGRIND
static struct vpiSignal_plug **signal_pool = 0;
static unsigned signal_pool_count = 0;
static unsigned long signal_count = 0;
static unsigned long signal_dels = 0;
#endif

struct vpiSignal_plug {
      unsigned char space[sizeof (struct __vpiSignal)];
#ifdef CHECK_WITH_VALGRIND
      struct vpiSignal_plug *pool;
#endif
};

void* __vpiSignal::operator new(size_t siz)
{
#ifdef CHECK_WITH_VALGRIND
      assert(siz == sizeof(struct vpiSignal_plug) - sizeof(struct vpiSignal_plug *));
#else
      assert(siz == sizeof(struct vpiSignal_plug));
#endif
      static struct vpiSignal_plug*alloc_array = 0;
      static unsigned alloc_index = 0;
      const unsigned alloc_count = 512;

      if ((alloc_array == 0) || (alloc_index == alloc_count)) {
	    alloc_array = static_cast<struct vpiSignal_plug*>
	                  (calloc(alloc_count, sizeof(struct vpiSignal_plug)));
	    alloc_index = 0;
#ifdef CHECK_WITH_VALGRIND
	    VALGRIND_MAKE_MEM_NOACCESS(alloc_array, alloc_count *
	                                            sizeof(struct vpiSignal_plug));
	    VALGRIND_CREATE_MEMPOOL(alloc_array, 0, 1);
	    signal_pool_count += 1;
	    signal_pool = static_cast<vpiSignal_plug **>
	                  (realloc(signal_pool,
	                   signal_pool_count*sizeof(vpiSignal_plug **)));
	    signal_pool[signal_pool_count-1] = alloc_array;
#endif
      }

      struct vpiSignal_plug*cur = alloc_array + alloc_index;
#ifdef CHECK_WITH_VALGRIND
      VALGRIND_MEMPOOL_ALLOC(alloc_array, cur, sizeof(struct vpiSignal_plug));
      cur->pool = alloc_array;
      signal_count += 1;
#endif
      alloc_index += 1;
      return cur;
}

void __vpiSignal::operator delete(void*)
{
      assert(0);
}

#ifdef CHECK_WITH_VALGRIND
void signal_handle_delete(vpiHandle item);

static void packed_signal_children_delete_(__vpiSignal*obj)
{
      for (vpiHandle child : obj->packed_children)
            if (child) signal_handle_delete(child);
      std::vector<vpiHandle>().swap(obj->packed_children);
      std::vector<__vpiSignal::packed_range_t>().swap(obj->packed_ranges);
}

void signal_delete(vpiHandle item)
{
      struct __vpiSignal *obj = static_cast<__vpiSignal *> (item);
      assert(obj->node->fil);
      obj->node->fil->clear_all_callbacks();
      vvp_net_delete(obj->node);
      if (obj->bits) {
	    for (unsigned idx=0; idx<obj->width(); idx+=1) {
		  delete obj->bits[idx].index;
	    }
	    obj->bits -= 1;
	    delete [] obj->bits;
      }
      packed_signal_children_delete_(obj);
      signal_dels += 1;
      VALGRIND_MEMPOOL_FREE(reinterpret_cast<vpiSignal_plug *>(obj)->pool, obj);
}

void signal_handle_delete(vpiHandle item)
{
      struct __vpiSignal *obj = static_cast<__vpiSignal *> (item);

      /* This handle is only a private VPI view of a resolver node owned by
       * another signal. Do not clear that node's callbacks or delete it. */
      if (obj->bits) {
            for (unsigned idx = 0; idx < obj->width(); idx += 1)
                  delete obj->bits[idx].index;
            obj->bits -= 1;
            delete [] obj->bits;
      }
      packed_signal_children_delete_(obj);
      signal_dels += 1;
      VALGRIND_MEMPOOL_FREE(reinterpret_cast<vpiSignal_plug *>(obj)->pool, obj);
}

void signal_pool_delete()
{
      if (RUNNING_ON_VALGRIND && (signal_count != signal_dels)) {
	    fflush(NULL);
	    VALGRIND_PRINTF("Error: vvp missed deleting %ld of %lu signal(s).",
	                    (long) signal_count - signal_dels, signal_count);
      }

      for (unsigned idx = 0; idx < signal_pool_count; idx += 1) {
	    VALGRIND_DESTROY_MEMPOOL(signal_pool[idx]);
	    free(signal_pool[idx]);
      }

      free(signal_pool);
      signal_pool = 0;
      signal_pool_count = 0;
}
#endif

/*
 * Construct a vpiNet object. Give the object specified dimensions,
 * and point to the specified functor for the lsb.
 *
 * The name is the PLI name for the object. If it is an array it is
 * <name>[<index>].
 */
static vpiHandle fill_in_net4(struct __vpiSignal*obj, __vpiScope*scope,
			      const char*name, int msb, int lsb,
			      bool signed_flag, vvp_net_t*node)
{
      obj->id.name = name? vpip_name_string(name) : NULL;
      obj->msb = __vpiDecConst(msb);
      obj->lsb = __vpiDecConst(lsb);
      obj->signed_flag = signed_flag? 1 : 0;
      obj->is_netarray = 0;
      obj->automatic_storage = 0;
      obj->node = node;
      obj->value_base = 0;
      obj->value_width = ((msb > lsb)? msb-lsb : lsb-msb) + 1;

	// Place this object within a scope. If this object is
	// attached to an array, then this value will be replaced with
	// the handle to the parent.
      obj->within.scope = scope;

      count_vpi_nets += 1;

      return obj;
}

vpiHandle vpip_make_net4(__vpiScope*scope,
			 const char*name, int msb, int lsb,
			 bool signed_flag, vvp_net_t*node)
{
      struct __vpiSignal*obj = new signal_net;
      return fill_in_net4(obj, scope, name, msb, lsb, signed_flag, node);
}

vpiHandle vpip_make_unpacked_struct_net(__vpiScope*scope,
                                        const char*name, unsigned count)
{
      struct __vpiSignal*obj = new signal_struct_net;
      fill_in_net4(obj, scope, name, 0, 0, false, nullptr);
      obj->aggregate_struct_net = true;
      obj->aggregate_children.assign(count, nullptr);
      obj->aggregate_member_names.assign(count, nullptr);
      return obj;
}

vpiHandle vpip_unpacked_struct_member_by_name(vpiHandle base,
                                              const char*name)
{
      __vpiSignal*agg = dynamic_cast<__vpiSignal*>(base);
      if (!agg || !agg->aggregate_struct_net || !name) return 0;
      for (size_t idx = 0; idx < agg->aggregate_children.size(); idx += 1) {
            vpiHandle child = agg->aggregate_children[idx];
            const char*member_name = agg->aggregate_member_names[idx];
            if (!child || !member_name) continue;
            if (strcmp(member_name, name) == 0) return child;
      }
      return 0;
}

class unpacked_struct_member_resolv : public resolv_list_s {
    public:
      unpacked_struct_member_resolv(vpiHandle parent, unsigned idx,
                                    char*name, char*child_label)
      : resolv_list_s(child_label), parent_(parent), idx_(idx), name_(name) { }
      ~unpacked_struct_member_resolv() override { free(name_); }

      bool resolve(bool message_flag) override
      {
	    __vpiSignal*agg = dynamic_cast<__vpiSignal*>(parent_);
	    if (!agg || !agg->aggregate_struct_net)
		  return true;
	    if (idx_ >= agg->aggregate_children.size()) {
		  if (!message_flag) return true;
		  fprintf(stderr, "vvp: unpacked struct member index %u out of range\n",
			  idx_);
		  compile_errors += 1;
		  return true;
	    }
	    vpiHandle child = vvp_lookup_handle(label());
	    if (!child) {
		  if (!message_flag) return false;
		  fprintf(stderr, "vvp: unresolved unpacked struct member label %s\n",
			  label());
		  compile_errors += 1;
		  return true;
	    }
	    if (agg->aggregate_children[idx_] || agg->aggregate_member_names[idx_]) {
		  fprintf(stderr, "vvp: duplicate unpacked struct member %u for %s\n",
			  idx_, label());
		  compile_errors += 1;
		  return true;
	    }
	    __vpiSignal*child_sig = dynamic_cast<__vpiSignal*>(child);
	    __vpiArray*child_arr = dynamic_cast<__vpiArray*>(child);
	    if (!child_sig && !child_arr) {
		  fprintf(stderr, "vvp: wrong kind for unpacked struct member %s\n",
			  label());
		  compile_errors += 1;
		  return true;
	    }
	    if ((child_sig && child_sig->aggregate_parent)
		|| (child_arr && child_arr->aggregate_parent)) {
		  fprintf(stderr, "vvp: duplicate unpacked struct parent for %s\n",
			  label());
		  compile_errors += 1;
		  return true;
	    }
	    const char*stored_name = vpip_name_string(name_);
	    agg->aggregate_children[idx_] = child;
	    agg->aggregate_member_names[idx_] = stored_name;
	    if (child_sig) {
		  child_sig->aggregate_parent = agg;
		  child_sig->aggregate_name = stored_name;
	    } else {
		  child_arr->aggregate_parent = agg;
		  child_arr->aggregate_name = stored_name;
	    }
	    __vpiScope*scope = child_sig ? vpip_scope(child_sig)
					 : child_arr->get_scope();
	    if (scope) {
		  std::vector<vpiHandle>&items = scope->intern;
		  items.erase(std::remove(items.begin(), items.end(), child),
			      items.end());
	    }
	    return true;
      }

    private:
      vpiHandle parent_;
      unsigned idx_;
      char*name_;
};

void compile_unpacked_struct_net(char*label, char*name, uint64_t count)
{
      if (count > UINT_MAX) {
	    fprintf(stderr, "vvp: invalid unpacked struct member count %llu\n",
		    (unsigned long long)count);
	    compile_errors += 1;
	    free(label);
	    free(name);
	    return;
      }
      if (vvp_lookup_handle(label)) {
	    fprintf(stderr, "vvp: duplicate unpacked struct net label %s\n", label);
	    compile_errors += 1;
	    free(label);
	    free(name);
	    return;
      }
      __vpiScope*scope = vpip_peek_current_scope();
      vpiHandle obj = vpip_make_unpacked_struct_net(scope, name,
                                                    static_cast<unsigned>(count));
      compile_vpi_symbol(label, obj);
      if (scope) vpip_attach_to_scope(scope, obj);
      free(label);
      free(name);
}

void compile_unpacked_struct_net_member(char*label, uint64_t idx,
                                        char*name, char*child_label)
{
      vpiHandle parent = compile_vpi_symbol_lookup(label);
      if (!parent) {
	    fprintf(stderr, "vvp: unknown unpacked struct net label %s\n", label);
	    compile_errors += 1;
	    free(label);
	    free(name);
	    free(child_label);
	    return;
      }
      if (idx > UINT_MAX) {
	    fprintf(stderr, "vvp: invalid unpacked struct member index %llu\n",
		    (unsigned long long)idx);
	    compile_errors += 1;
	    free(label);
	    free(name);
	    free(child_label);
	    return;
      }
      resolv_submit(new unpacked_struct_member_resolv(parent,
                                                      static_cast<unsigned>(idx),
                                                      name, child_label));
      free(label);
}

static int64_t PV_get_base(struct __vpiPV*rfp)
{
	/* We return from the symbol base if it is defined. */
      if (rfp->sbase != 0) {
	    s_vpi_value val;
	      /* Check to see if the value is defined. */
	    val.format = vpiVectorVal;
	    vpi_get_value(rfp->sbase, &val);
	    int words = (vpi_get(vpiSize, rfp->sbase)-1)/32 + 1;
	    for(int idx = 0; idx < words; idx += 1) {
		    /* Return INT_MIN to indicate an X base. */
		  if (val.value.vector[idx].bval != 0) return INT_MIN;
	    }
	      /* Preserve the complete signed or unsigned index width. */
	    vvp_vector4_t vec = vec4_from_vpi_value(
		  &val, vpi_get(vpiSize, rfp->sbase));
	    int64_t base = 0;
	    if (!vpip_vec4_to_int64_saturated(
		  vec, vpi_get(vpiSigned, rfp->sbase), base))
		  return LLONG_MIN;
	    return base;
      }

	/* If the width is zero then tbase is the constant. */
      return rfp->tbase;
}

static int PV_get(int code, vpiHandle ref)
{
      struct __vpiPV*rfp = dynamic_cast<__vpiPV*>(ref);
      assert(rfp);

      switch (code) {
	case vpiLineNo:
	    return vpi_get(vpiLineNo, rfp->parent);

	case vpiSigned:
	    return 0;  // A part/bit select is always unsigned!

	case vpiSize:
	    return rfp->width;

	  /* This is like the &A<> in array.cc. */
	case vpiConstantSelect:
	    return rfp->sbase == 0;

	case vpiLeftRange:
	case vpiRightRange: {
	    int64_t msb = vpi_get(vpiLeftRange, rfp->parent);
	    int64_t lsb = vpi_get(vpiRightRange, rfp->parent);
	    int64_t base = PV_get_base(rfp);
	    int64_t value;
	    if (msb >= lsb) {
		  value = lsb + base;
		  if (code == vpiLeftRange) value += int64_t(rfp->width) - 1;
	    } else {
		  value = lsb - base;
		  if (code == vpiLeftRange) value -= int64_t(rfp->width) - 1;
	    }
	    if (value > INT_MAX) return INT_MAX;
	    if (value < INT_MIN) return INT_MIN;
	    return static_cast<int>(value);
	}
	case vpiIndex:
	    if (rfp->width != 1 || rfp->indexed) return 0;
	    return PV_get(vpiRightRange, ref);

        case vpiAutomatic:
            return vpi_get(vpiAutomatic, rfp->parent);

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
        case _vpiFromThr:
            return _vpi_at_PV;
#endif

	default:
	    fprintf(stderr, "PV_get: property %d is unknown\n", code);
      }

      return 0;
}

static char* PV_get_str(int code, vpiHandle ref)
{
      struct __vpiPV*rfp = dynamic_cast<__vpiPV*>(ref);
      assert(rfp);

      switch (code) {
	case vpiFile:
	    return vpi_get_str(vpiFile, rfp->parent);

	case vpiName:
	case vpiFullName: {
	    const char*nm = vpi_get_str(code, rfp->parent);
	    size_t len = 256+strlen(nm);
	    char *full = static_cast<char *>(malloc(len));
	    snprintf(full, len, "%s[%d:%d]", nm,
	                                     (int)vpi_get(vpiLeftRange, ref),
	                                     (int)vpi_get(vpiRightRange, ref));
	    full[len-1] = 0;
	    char *res = simple_set_rbuf_str(full);
	    free(full);
	    return res;
	}

	default:
	    fprintf(stderr, "PV_get_str: property %d is unknown.\n", code);
      }

      return 0;
}

static void PV_get_value(vpiHandle ref, p_vpi_value vp)
{
      struct __vpiPV*rfp = dynamic_cast<__vpiPV*>(ref);
      assert(rfp);

      vvp_signal_value*sig = vvp_fil_signal_value(rfp->net->fil);
      assert(sig);

      int64_t wide_base = PV_get_base(rfp);
      if (wide_base >= static_cast<int64_t>(sig->value_size())
	  || wide_base <= -static_cast<int64_t>(rfp->width)) {
	    vpip_vec4_get_value(vvp_vector4_t(rfp->width, BIT4_X),
				rfp->width, false, vp);
	    return;
      }
      int base = static_cast<int>(wide_base);

      switch (vp->format) {

	  case vpiIntVal:
	    format_vpiIntVal(sig, base, rfp->width, 0, vp);
	    break;

	  case vpiBinStrVal:
	    format_vpiBinStrVal(sig, base, rfp->width, vp);
	    break;

	  case vpiOctStrVal:
	    format_vpiOctStrVal(sig, base, rfp->width, vp);
	    break;

	  case vpiHexStrVal:
	    format_vpiHexStrVal(sig, base, rfp->width, vp);
	    break;

	  case vpiDecStrVal:
	    format_vpiDecStrVal(sig, base, rfp->width, 0, vp);
	    break;

	  case vpiStringVal:
	    format_vpiStringVal(sig, base, rfp->width, vp);
	    break;

	  case vpiScalarVal:
	    format_vpiScalarVal(sig, base, vp);
	    break;

	  case vpiStrengthVal:
	    format_vpiStrengthVal(sig, base, rfp->width, vp);
	    break;

	  case vpiVectorVal:
	    format_vpiVectorVal(sig, base, rfp->width, vp);
	    break;

	  case vpiRealVal:
	    format_vpiRealVal(sig, base, rfp->width, 0, vp);
	    break;

	  case vpiObjTypeVal:
	    if (rfp->width == 1) {
		  vp->format = vpiScalarVal;
		  format_vpiScalarVal(sig, base, vp);
	    } else {
		  vp->format = vpiVectorVal;
		  format_vpiVectorVal(sig, base, rfp->width, vp);
	    }
	    break;

	  default:
	    fprintf(stderr, "vvp internal error: PV_get_value: "
		    "value type %d not implemented. Signal is %s.\n",
		    (int)vp->format, vpi_get_str(vpiFullName, rfp->parent));
	    assert(0);
      }
}

static vpiHandle PV_put_value(vpiHandle ref, p_vpi_value vp, int flags)
{
      vvp_force_statement_context stmt_context(0);
      struct __vpiPV*rfp = dynamic_cast<__vpiPV*>(ref);
      assert(rfp);
      vvp_signal_value*sig = vvp_fil_signal_value(rfp->net->fil);
      assert(sig);

      unsigned sig_size = sig->value_size();
      unsigned width = rfp->width;
      int64_t wide_base = PV_get_base(rfp);
      if (wide_base >= static_cast<int64_t>(sig_size)
	  || wide_base <= -static_cast<int64_t>(width)) return 0;
      int base = static_cast<int>(wide_base);
      if (base >= (signed) sig_size) return 0;
      if (base + (signed) width < 0) return 0;

      vvp_vector4_t val;
      if (flags != vpiReleaseFlag) {
	    val = vec4_from_vpi_value(vp, width);
      }

	/*
	 * If the base is less than zero then trim off any unneeded
	 * lower bits.
	 */
      if (base < 0) {
	    width += base;
	    if (flags != vpiReleaseFlag) {
		  val = val.subvalue(-base, width);
	    }
	    base = 0;
      }

	/*
	 * If the value is wider than the signal then trim off any
	 * unneeded upper bits.
	 */
      if (base+width > sig_size) {
	    width = sig_size - base;
	    if (flags != vpiReleaseFlag) {
		  val = val.subvalue(0, width);
	    }
      }

      assert(rfp->parent);
      bool net_flag = rfp->parent->get_type_code()==vpiNet;
      bool full_sig = base == 0 && width == sig_size;

      vvp_net_ptr_t dest(rfp->net, 0);

	/* If this is a release, then we are not really putting a
	   value. Instead, issue a release "command" to the signal
	   node to cause it to release a forced value.  Note that
	   if this net is attached to an island, we need to rerun
	   the calculations immediately so we can return the
	   released value.*/
      if (flags == vpiReleaseFlag) {
	    assert(rfp->net->fil);
	      // XXXX Can't really do this if this is a partial release?
	    rfp->net->fil->force_unlink();
	    if (full_sig) {
		  rfp->net->fil->release(dest, net_flag);
	    } else {
		  rfp->net->fil->release_pv(dest, base, width, net_flag);
	    }
	    rfp->net->fil->run_force_callbacks(cbRelease);
	    rfp->net->fun->force_flag(true);
	    PV_get_value(ref, vp);
	    return ref;
      }

      if (flags == vpiForceFlag) {
	    if (full_sig) {
		  vvp_vector2_t mask (vvp_vector2_t::FILL1, sig_size);
		  rfp->net->force_vec4(val, mask);
	    } else {
		  vvp_vector2_t mask (vvp_vector2_t::FILL0, sig_size);
		  for (unsigned idx = 0 ; idx < width ; idx += 1)
		        mask.set_bit(base+idx, 1);

		  vvp_vector4_t tmp (sig_size, BIT4_Z);

		    // vvp_net_t::force_vec4 propagates all the bits of the
		    // forced vector value, regardless of the mask. This
		    // ensures the unforced bits retain their current value.
		  sig->vec4_value(tmp);

		  tmp.set_vec(base, val);
		  rfp->net->force_vec4(tmp, mask);
	    }
      } else if (net_flag && !dynamic_cast<vvp_island_port*>(rfp->net->fun)) {
	    if (full_sig) {
		  rfp->net->send_vec4(val, vthread_get_wt_context());
	    } else {
		  rfp->net->send_vec4_pv(val, base, sig_size,
		                         vthread_get_wt_context());
	    }
      } else {
	    if (full_sig) {
		  vvp_send_vec4(dest, val, vthread_get_wt_context());
	    } else {
		  vvp_send_vec4_pv(dest, val, base, sig_size,
	                           vthread_get_wt_context());
	    }
      }
      return 0;
}

static vpiHandle PV_get_handle(int code, vpiHandle ref)
{
      struct __vpiPV*rfp = dynamic_cast<__vpiPV*>(ref);
      assert(rfp);

      switch (code) {
	  case vpiBaseExpr:
	    return rfp->indexed ? rfp->base_expr : 0;

	  case vpiWidthExpr:
	    return rfp->indexed ? rfp->width_expr : 0;

	  case vpiParent:
	    return rfp->parent;

	  case vpiScope:
	    return vpi_handle(vpiScope, rfp->parent);

	  case vpiModule:
	    return vpi_handle(vpiModule, rfp->parent);
      }

      return 0;
}

inline __vpiPV::__vpiPV()
{ }

int __vpiPV::get_type_code(void) const
{
      if (indexed) return vpiIndexedPartSelect;
      return width == 1 ? vpiBitSelect : vpiPartSelect;
}

int __vpiPV::vpi_get(int code)
{ return PV_get(code, this); }

char* __vpiPV::vpi_get_str(int code)
{ return PV_get_str(code, this); }

void __vpiPV::vpi_get_value(p_vpi_value val)
{ PV_get_value(this, val); }

vpiHandle __vpiPV::vpi_put_value(p_vpi_value val, int flags)
{ return PV_put_value(this, val, flags); }

vpiHandle __vpiPV::vpi_handle(int code)
{ return code == vpiTypespec ? typespec : PV_get_handle(code, this); }

static vpiHandle make_PV_index_const(int64_t value)
{
      const unsigned width = (value < INT32_MIN || value > INT32_MAX) ? 64 : 32;
      char bits[66];
      uint64_t value_bits = (uint64_t)value;
      bits[0] = 's';
      for (unsigned idx = 0; idx < width; idx += 1)
	    bits[idx + 1] = (value_bits >> (width - idx - 1)) & 1 ? '1' : '0';
      bits[width + 1] = 0;
      return vpip_make_binary_const(width, bits);
}

static void init_PV_index_exprs(struct __vpiPV*obj)
{
      if (!obj->indexed)
	    return;

      if (obj->sbase) {
	    obj->base_expr = obj->sbase;
	    obj->own_base_expr = false;
      } else {
	    obj->base_expr = make_PV_index_const(obj->tbase);
	    obj->own_base_expr = true;
      }
      obj->width_expr = make_PV_index_const(obj->width);
}

vpiHandle vpip_make_PV(char*var, int64_t base, int width, bool indexed)
{
      struct __vpiPV*obj = new __vpiPV;
      compile_vpi_lookup(&obj->parent, strdup(var));
      obj->sbase = 0;
      obj->tbase = base;
      obj->width = (unsigned) width;
      obj->base_expr = 0;
      obj->width_expr = 0;
      obj->indexed = indexed;
      obj->own_base_expr = false;
      obj->net = 0;
      functor_ref_lookup(&obj->net, var);
      init_PV_index_exprs(obj);

      return obj;
}

vpiHandle vpip_make_PV(char*var, char*symbol, int width, bool indexed)
{
      struct __vpiPV*obj = new __vpiPV;
      compile_vpi_lookup(&obj->parent, strdup(var));
      compile_vpi_lookup(&obj->sbase, symbol);
      obj->tbase = 0;
      obj->width = (unsigned) width;
      obj->base_expr = 0;
      obj->width_expr = 0;
      obj->indexed = indexed;
      obj->own_base_expr = false;
      obj->net = 0;
      functor_ref_lookup(&obj->net, var);
      init_PV_index_exprs(obj);

      return obj;
}

vpiHandle vpip_make_PV(char*var, vpiHandle handle, int width, bool indexed)
{
      struct __vpiPV*obj = new __vpiPV;
      compile_vpi_lookup(&obj->parent, strdup(var));
      obj->sbase = handle;
      obj->tbase = 0;
      obj->width = (unsigned) width;
      obj->base_expr = 0;
      obj->width_expr = 0;
      obj->indexed = indexed;
      obj->own_base_expr = false;
      obj->net = 0;
      functor_ref_lookup(&obj->net, var);
      init_PV_index_exprs(obj);

      return obj;
}

vpiHandle vpip_make_PV(char*var, int64_t base, int width)
{ return vpip_make_PV(var, base, width, false); }

vpiHandle vpip_make_PV(char*var, char*symbol, int width)
{ return vpip_make_PV(var, symbol, width, false); }

vpiHandle vpip_make_PV(char*var, vpiHandle handle, int width)
{ return vpip_make_PV(var, handle, width, false); }

#ifdef CHECK_WITH_VALGRIND
void PV_delete(vpiHandle item)
{
      struct __vpiPV *obj = dynamic_cast<__vpiPV*>(item);
      if (obj->sbase) {
	    switch (obj->sbase->get_type_code()) {
		case vpiMemoryWord:
		  if (vpi_get(_vpiFromThr, obj->sbase) == _vpi_at_A) {
			A_delete(obj->sbase);
		  }
		  break;
		case vpiBitSelect:
		case vpiPartSelect:
		case vpiIndexedPartSelect:
		  assert(vpi_get(_vpiFromThr, obj->sbase) == _vpi_at_PV);
		  PV_delete(obj->sbase);
		  break;
	    }
      }
      if (obj->own_base_expr)
	    constant_delete(obj->base_expr);
      if (obj->width_expr)
	    constant_delete(obj->width_expr);
      assert(obj->net->fil);
      obj->net->fil->clear_all_callbacks();
      delete obj;
}
#endif
