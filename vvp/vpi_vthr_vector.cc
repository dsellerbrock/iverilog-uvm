/*
 * Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)
 * Copyright (c) 2001 Stephan Boettcher <stephan@nevis.columbia.edu>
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

# include  "vpi_priv.h"
# include  "compile.h"
# include  "class_type.h"
# include  "vvp_cobject.h"
# include  "vvp_assoc.h"
# include  "vthread.h"
# include  "vvp_darray.h"
# include  "config.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
# include <map>
#endif
# include  <cstdio>
# include  <cstring>
# include  <cstdlib>
# include  <cassert>
# include  <climits>
# include  <cerrno>
# include  "ivl_alloc.h"

using namespace std;

namespace {

static std::string describe_thread_object_(const vvp_object_t&obj,
                                          bool element_signed,
                                          vpiHandle packed_leaf)
{
      if (obj.test_nil())
            return std::string("null");

	// An object-backed struct/class instance renders as `'{name:value,
	// ...}` for %p (via the shared renderer), so a dynamic-array or queue
	// element `da[i]` printed with %p reads the same as a static-array
	// element. Non-cobject objects (a nested darray/queue/string handle)
	// have no property list to walk.
      if (obj.peek<vvp_cobject>())
            return vvp_format_cobject_p(obj);

      if (obj.peek<vvp_assoc_base>()) {
            // A string-keyed map has no integral index width, so the
            // earlier test skipped it and `%p' reported `<object>'. Pass
            // the declared layout for every map; the renderer walks the
            // value kinds itself (IEEE 1800-2017/2023 21.2.1.6).
            const auto*layout = obj.peek<vvp_assoc_base>()
                  ->declared_container_layout().get();
            return vvp_format_cobject_p(obj, 0, element_signed,
                                       layout, packed_leaf);
      }

	// A container value (queue/darray — e.g. a queue-slice
	// expression q[1:2] passed to %p): the shared renderer walks
	// its elements too and keeps the declared leaf metadata.
      if (vvp_darray*da = obj.peek<vvp_darray>()) {
            const auto*layout = da->declared_container_layout().get();
            return vvp_format_cobject_p(obj, 0, element_signed,
                                       layout, packed_leaf);
      }

      return std::string("<object>");
}

}

/*
 * Hex digits that represent 4-value bits of Verilog are not as
 * trivially obvious to display as if the bits were the usual 2-value
 * bits. So, although it is possible to write a function that
 * generates a correct character for 4*4-value bits, it is easier to
 * just perform the lookup in a table. This only takes 256 bytes,
 * which is not many executable instructions:-)
 *
 * The table is calculated as compile time, therefore, by the
 * draw_tt.c program.
 */
extern const char hex_digits[256];
extern const char oct_digits[64];


class __vpiVThrWord : public __vpiHandle {
    public:
      explicit __vpiVThrWord(unsigned base);
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;

      int get_subtype() const { return subtype; };
      unsigned get_index() const { return index; };

    private:
      const char* name;
      int subtype;
      unsigned index;
};

static int vthr_word_get(int code, vpiHandle ref)
{
      const __vpiVThrWord*rfp = dynamic_cast<__vpiVThrWord*>(ref);

      switch (code) {

	  case vpiConstType:
	    return rfp->get_subtype();

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpiWord;
#endif

	  default:
	    return 0;
      }
}

static void vthr_real_get_value(vpiHandle ref, s_vpi_value*vp)
{
      const __vpiVThrWord*obj = dynamic_cast<__vpiVThrWord*>(ref);
      static const size_t RBUF_USE_SIZE = 66;
      char *rbuf = static_cast<char *>(need_result_buf(RBUF_USE_SIZE, RBUF_VAL));

      double val = 0.0;

	/* Get the actual value from the index. It is possible, by the
	   way, that the vpi_get_value is called from compiletf. If
	   that's the case, there will be no current thread, and this
	   will not have access to the proper value. Punt and return a
	   0.0 value instead. */
      if (vpip_current_vthread)
	    val = vthread_get_real_stack(vpip_current_vthread,
	                                 obj->get_index());

      switch (vp->format) {

	  case vpiObjTypeVal:
	    vp->format = vpiRealVal;
	    // fallthrough
	  case vpiRealVal:
	    vp->value.real = val;
	    break;

	  case vpiIntVal:
	      /* NaN or +/- infinity are translated as 0. */
	    if (val != val || (val && (val == 0.5*val))) {
		  val = 0.0;
	    } else {
		  val = std::round(val);
	    }
	    vp->value.integer = (PLI_INT32)val;
	    break;

	  case vpiDecStrVal:
	    if (std::isnan(val))
		  snprintf(rbuf, RBUF_USE_SIZE, "%s", "nan");
	    else
		  snprintf(rbuf, RBUF_USE_SIZE, "%0.0f", std::round(val));
	    vp->value.str = rbuf;
	    break;

	  case vpiOctStrVal:
	    snprintf(rbuf, RBUF_USE_SIZE, "%" PRIo64, vlg_round_to_u64(val));
	    vp->value.str = rbuf;
	    break;

	  case vpiHexStrVal:
	    snprintf(rbuf, RBUF_USE_SIZE, "%" PRIx64, vlg_round_to_u64(val));
	    vp->value.str = rbuf;
	    break;

	  case vpiBinStrVal: {
		uint64_t vali = vlg_round_to_u64(val);
		unsigned len = 0;

		while (vali > 0) {
		      len += 1;
		      vali /= 2;
		}

		vali = vlg_round_to_u64(val);
		for (unsigned idx = 0 ;  idx < len ;  idx += 1) {
		      rbuf[len-idx-1] = (vali & 1)? '1' : '0';
		      vali /= 2;
		}

		rbuf[len] = 0;
		if (len == 0) {
		      rbuf[0] = '0';
		      rbuf[1] = 0;
		}
		vp->value.str = rbuf;
		break;
	  }

	  case vpiStringVal:
	  case vpiStrengthVal:
	  case vpiVectorVal:
	    /* String, strength and vector formats are not defined for a real
	       value; report them as suppressed so callers such as $display can
	       warn instead of reporting an unsupported format. */
	    vp->format = vpiSuppressVal;
	    vp->value.str = 0;
	    break;

	  default:
	    fprintf(stderr, "vvp error: get %d not supported "
		      "by vpiConstant (Real)\n", (int)vp->format);

	    vp->format = vpiSuppressVal;
	    break;
      }
}

inline __vpiVThrWord::__vpiVThrWord(unsigned base)
{
      name = vpip_name_string("W<>");
      subtype = vpiRealConst;
      index = base;
}

int __vpiVThrWord::get_type_code(void) const
{ return vpiConstant; }

int __vpiVThrWord::vpi_get(int code)
{ return vthr_word_get(code, this); }

void __vpiVThrWord::vpi_get_value(p_vpi_value val)
{ vthr_real_get_value(this, val); }

vpiHandle vpip_make_vthr_word(unsigned base, const char*type)
{
      assert(type[0] == 'r');
      assert(base < 65536);
      __vpiVThrWord*obj = new __vpiVThrWord(base);

      return obj;
}

#ifdef CHECK_WITH_VALGRIND
static map<vpiHandle, bool> handle_map;

void thread_word_delete(vpiHandle item)
{
      handle_map[item] = false;
}

static void thread_word_delete_real(vpiHandle item)
{
      class __vpiVThrWord*obj = dynamic_cast<__vpiVThrWord*>(item);
      delete obj;
}
#endif

class __vpiVThrStrStack : public __vpiHandle {
    public:
      explicit __vpiVThrStrStack(unsigned depth);
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      unsigned depth() const { return depth_; }
    private:
      unsigned depth_;
};

class __vpiVThrObjStack : public __vpiHandle {
    public:
      explicit __vpiVThrObjStack(unsigned depth, char*type = 0);
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      unsigned depth() const { return depth_; }
    private:
      unsigned depth_;
      class_type*declared_type_;
      bool element_signed_;
      vpiHandle property_owner_ = nullptr;
      unsigned property_index_ = 0;
};

__vpiVThrStrStack::__vpiVThrStrStack(unsigned d)
: depth_(d)
{
}

__vpiVThrObjStack::__vpiVThrObjStack(unsigned d, char*type)
: depth_(d), declared_type_(0), element_signed_(type && strcmp(type, "signed") == 0)
{
      if (type && type[0] == 'P') {
            // Packed leaf of a class associative property: P<index>:C<label>.
            char*end;
            errno = 0;
            unsigned long index = strtoul(type + 1, &end, 10);
            if (type[1] < '0' || type[1] > '9' || errno == ERANGE
                || index > UINT_MAX || *end != ':' || end[1] != 'C') {
                  fprintf(stderr, "vvp: invalid associative property argument %s\n", type);
                  compile_errors += 1;
            } else {
                  property_index_ = static_cast<unsigned>(index);
                  compile_vpi_lookup(&property_owner_, strdup(end + 1));
            }
            free(type);
      } else if (type && !element_signed_) {
            compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&declared_type_), type);
      }
}

int __vpiVThrStrStack::get_type_code(void) const
{ return vpiConstant; }

int __vpiVThrObjStack::get_type_code(void) const
{ return vpiClassVar; }

int __vpiVThrStrStack::vpi_get(int code)
{
      switch (code) {
	  case vpiConstType:
	    return vpiStringConst;
#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpiString;
#endif
	  case vpiSize:
	    return vthread_get_str_stack(vpip_current_vthread, depth_).size();
	  default:
	    return 0;
      }
}

int __vpiVThrObjStack::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return 64;

	  case vpiConstType:
	    return vpiNullConst;

	  case vpiSigned:
	    return 0;

	  case vpiAutomatic:
	    return 0;

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpiObj;
#endif

	  default:
	    return 0;
      }
}

void __vpiVThrStrStack::vpi_get_value(p_vpi_value vp)
{
      string val;
      char*rbuf = 0;

      if (vpip_current_vthread)
	    val = vthread_get_str_stack(vpip_current_vthread, depth_);

      switch (vp->format) {

	  case vpiObjTypeVal:
	    vp->format = vpiStringVal;
	    // fallthrough
	  case vpiStringVal:
	    rbuf = static_cast<char *>(need_result_buf(val.size()+1, RBUF_VAL));
	    strcpy(rbuf, val.c_str());
	    vp->value.str = rbuf;
	    break;

	  default:
	    fprintf(stderr, "vvp error: get %d not supported "
		      "by vpiConstant (String)\n", (int)vp->format);

	    vp->format = vpiSuppressVal;
	    break;
      }
}

void __vpiVThrObjStack::vpi_get_value(p_vpi_value vp)
{
      vvp_object_t val;
      if (vpip_current_vthread)
	    val = vthread_get_obj_stack(vpip_current_vthread, depth_);

      switch (vp->format) {
	  case vpiObjTypeVal:
	    vp->value.misc = reinterpret_cast<char*>(val.peek<vvp_object>());
	    break;

	  case vpiBinStrVal:
	  case vpiDecStrVal:
	  case vpiOctStrVal:
	  case vpiHexStrVal:
	  case vpiStringVal: {
		vpiHandle packed_leaf = nullptr;
		if (auto*owner = dynamic_cast<class_type*>(property_owner_)) {
		      if (property_index_ < owner->property_count())
			    packed_leaf = owner->property_typespec(property_index_);
		}
		std::string desc = describe_thread_object_(val, element_signed_, packed_leaf);
		char*rbuf = static_cast<char *>(need_result_buf(desc.size()+1, RBUF_VAL));
		strcpy(rbuf, desc.c_str());
		vp->value.str = rbuf;
		break;
	  }

	  case vpiScalarVal:
	    vp->value.scalar = val.test_nil() ? vpi0 : vpi1;
	    break;

	  case vpiIntVal:
	    vp->value.integer = val.test_nil() ? 0 : 1;
	    break;

	  case vpiVectorVal:
	    vp->value.vector = static_cast<p_vpi_vecval>
	                        (need_result_buf(2*sizeof(s_vpi_vecval),
	                                         RBUF_VAL));
	    vp->value.vector[0].aval = val.test_nil() ? 0 : 1;
	    vp->value.vector[0].bval = 0;
	    vp->value.vector[1].aval = 0;
	    vp->value.vector[1].bval = 0;
	    break;

	  case vpiRealVal:
	    vp->value.real = val.test_nil() ? 0.0 : 1.0;
	    break;

	  case vpiStrengthVal:
	    /* An array parameter has no strength; suppress the format so
	       callers such as $display warn without a vvp error on stderr. */
	    vp->format = vpiSuppressVal;
	    break;

	  default:
	    fprintf(stderr, "vvp error: get %d not supported "
		      "by thread object stack handle\n", (int)vp->format);
	    vp->format = vpiSuppressVal;
	    break;
      }
}

vpiHandle __vpiVThrObjStack::vpi_handle(int code)
{
      vvp_object_t val;

      if (vpip_current_vthread)
            val = vthread_get_obj_stack(vpip_current_vthread, depth_);

      switch (code) {
          case vpiClassTypespec:
            return declared_type_;

          case vpiClassDefn:
            if (vvp_cobject*cobj = val.peek<vvp_cobject>())
                  return const_cast<class_type*>(cobj->get_defn());
            return 0;

          default:
            return 0;
      }
}

vpiHandle __vpiVThrObjStack::vpi_put_value(p_vpi_value vp, int /*flags*/)
{
      vvp_object_t val;

      assert(vpip_current_vthread);

      switch (vp->format) {
	  case vpiObjTypeVal:
	    val = reinterpret_cast<vvp_object*>(vp->value.misc);
	    break;

	  case vpiStringVal:
	    if (vp->value.str
	        && strcmp(vp->value.str, "null") != 0
	        && strcmp(vp->value.str, "    null") != 0) {
		  fprintf(stderr, "vvp error: string value '%s' not supported "
		                  "for thread object stack put\n", vp->value.str);
		  assert(0);
	    }
	    break;

	  default:
	    fprintf(stderr, "vvp error: format %d not supported "
	                    "for thread object stack put\n", (int)vp->format);
	    assert(0);
	    break;
      }

      vthread_set_obj_stack(vpip_current_vthread, depth_, val);
      return 0;
}

vpiHandle __vpiVThrStrStack::vpi_put_value(p_vpi_value vp, int /*flags*/)
{
      assert(vpip_current_vthread);
      if (vp->format == vpiStringVal && vp->value.str) {
	    vthread_set_str_stack(vpip_current_vthread, depth_,
				  string(vp->value.str));
      }
      return 0;
}

class __vpiVThrVec4Stack : public __vpiHandle {
    public:
      __vpiVThrVec4Stack(unsigned depth, bool signed_flag, unsigned wid,
                         vpiHandle typespec);
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char*vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override
      { return code == vpiTypespec ? typespec_ : nullptr; }
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      unsigned depth() const { return depth_; }
    private:
      static void vpi_get_value_string_(p_vpi_value vp, const vvp_vector4_t&val);
      static void vpi_get_value_binstr_(p_vpi_value vp, const vvp_vector4_t&val);
      void vpi_get_value_decstr_(p_vpi_value vp, const vvp_vector4_t&val);
      void vpi_get_value_int_   (p_vpi_value vp, const vvp_vector4_t&val);
      void vpi_get_value_real_  (p_vpi_value vp, const vvp_vector4_t&val);
      static void vpi_get_value_strength_(p_vpi_value vp, const vvp_vector4_t&val);
      static void vpi_get_value_octstr_(p_vpi_value vp, const vvp_vector4_t&val);
      static void vpi_get_value_hexstr_(p_vpi_value vp, const vvp_vector4_t&val);
      static void vpi_get_value_vector_(p_vpi_value vp, const vvp_vector4_t&val);
    private:
      unsigned depth_;
      bool signed_flag_;
      unsigned expect_width_;
      vpiHandle typespec_;
      const char*name;
};

__vpiVThrVec4Stack::__vpiVThrVec4Stack(unsigned d, bool sf, unsigned wid, vpiHandle spec)
: depth_(d), signed_flag_(sf), expect_width_(wid), typespec_(spec)
{
      name = vpip_name_string("S<,vec4,>");
}

int __vpiVThrVec4Stack::get_type_code(void) const
{ return vpiConstant; }


int __vpiVThrVec4Stack::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return expect_width_;

	  case vpiSigned:
	    return signed_flag_? 1 : 0;

	  case vpiConstType:
	    return vpiBinaryConst;

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpiVThr;
#endif

	  default:
	    return 0;
      }
}

char*__vpiVThrVec4Stack::vpi_get_str(int code)
{
      switch (code) {
	  case vpiFullName:
	    return simple_set_rbuf_str(name);

	  default:
	    return 0;
      }
}

void __vpiVThrVec4Stack::vpi_get_value(p_vpi_value vp)
{
      vvp_vector4_t val;

      if (vpip_current_vthread)
	    val = vthread_get_vec4_stack(vpip_current_vthread, depth_);

      switch (vp->format) {

	  case vpiBinStrVal:
	    vpi_get_value_binstr_(vp, val);
	    break;
	  case vpiDecStrVal:
	    vpi_get_value_decstr_(vp, val);
	    break;
	  case vpiOctStrVal:
	    vpi_get_value_octstr_(vp, val);
	    break;
	  case vpiHexStrVal:
	    vpi_get_value_hexstr_(vp, val);
	    break;
	  case vpiIntVal:
	    vpi_get_value_int_(vp, val);
	    break;
	  case vpiRealVal:
	    vpi_get_value_real_(vp, val);
	    break;
	  case vpiStringVal:
	    vpi_get_value_string_(vp, val);
	    break;
	  case vpiStrengthVal:
	    vpi_get_value_strength_(vp, val);
	    break;
	  case vpiObjTypeVal:
	    vp->format = vpiVectorVal;
	    // fallthrough
	  case vpiVectorVal:
	    vpi_get_value_vector_(vp, val);
	    break;

	  default:
	    fprintf(stderr, "internal error: vpi_get_value(<format=%d>)"
		    " not implemented for __vpiVThrVec4Stack.\n", vp->format);
	    assert(0);
      }

}

void __vpiVThrVec4Stack::vpi_get_value_binstr_(p_vpi_value vp, const vvp_vector4_t&val)
{
      unsigned wid = val.size();
      char*rbuf = static_cast<char*>(need_result_buf(wid+1, RBUF_VAL));
      for (unsigned idx = 0 ; idx < wid ; idx += 1) {
	    rbuf[wid-idx-1] = vvp_bit4_to_ascii(val.value(idx));
      }
      rbuf[wid] = 0;
      vp->value.str = rbuf;
}

void __vpiVThrVec4Stack::vpi_get_value_decstr_(p_vpi_value vp, const vvp_vector4_t&val)
{
      unsigned wid = val.size();
      unsigned nbuf = wid * 30103ULL / 100000 + 3;
      char *rbuf = static_cast<char*>(need_result_buf(nbuf, RBUF_VAL));

      vpip_vec4_to_dec_str(val, rbuf, nbuf, signed_flag_);
      vp->value.str = rbuf;
}

void __vpiVThrVec4Stack::vpi_get_value_octstr_(p_vpi_value vp, const vvp_vector4_t&val)
{
      unsigned owid = (val.size() + 2) / 3;
      char*rbuf = static_cast<char*>(need_result_buf(owid+1, RBUF_VAL));
      vpip_vec4_to_oct_str(val, rbuf, owid+1);
      vp->value.str = rbuf;
}

void __vpiVThrVec4Stack::vpi_get_value_hexstr_(p_vpi_value vp, const vvp_vector4_t&val)
{
      unsigned hwid = (val.size() + 3) /4;
      char*rbuf = static_cast<char*>(need_result_buf(hwid+1, RBUF_VAL));
      vpip_vec4_to_hex_str(val, rbuf, hwid+1);
      vp->value.str = rbuf;
}

void __vpiVThrVec4Stack::vpi_get_value_int_(p_vpi_value vp, const vvp_vector4_t&val)
{
      int32_t vali = 0;
      vector4_to_value(val, vali, signed_flag_, false);
      vp->value.integer = vali;
}

void __vpiVThrVec4Stack::vpi_get_value_real_(p_vpi_value vp, const vvp_vector4_t&val)
{
      vp->value.real = 0.0;
      vector4_to_value(val, vp->value.real, signed_flag_);
}

void __vpiVThrVec4Stack::vpi_get_value_string_(p_vpi_value vp, const vvp_vector4_t&val)
{
      char*rbuf = static_cast<char*>(need_result_buf((val.size() / 8) + 1, RBUF_VAL));
      char*cp = rbuf;

      char tmp = 0;
      for (int bitnr = val.size()-1 ; bitnr >= 0 ; bitnr -= 1) {
	    tmp <<= 1;
	    switch (val.value(bitnr)) {
		case BIT4_1:
		  tmp |= 1;
		  break;
		case BIT4_0:
		default:
		  break;
	    }

	    if ((bitnr&7)==0) {
		    // Don't include leading nuls
		  if (tmp == 0 && cp == rbuf)
			continue;

		  *cp++ = tmp? tmp : ' ';
		  tmp = 0;
	    }
      }
      *cp++ = 0;
      vp->format = vpiStringVal;
      vp->value.str = rbuf;
}

void __vpiVThrVec4Stack::vpi_get_value_vector_(p_vpi_value vp, const vvp_vector4_t&val)
{
      unsigned wid = val.size();
      unsigned nwords = (wid+31)/32;

      vp->value.vector = static_cast<s_vpi_vecval*>
                         (need_result_buf(nwords*sizeof(s_vpi_vecval), RBUF_VAL));
      assert(vp->value.vector);

      // Phase 58: need_result_buf reuses one buffer across calls; bits beyond
      // wid would leak prior aval/bval state and make $isunknown / vpiVectorVal
      // return spurious X/Z. format_vpiVectorVal in vpi_signal.cc zeroes for
      // the same reason.
      memset(vp->value.vector, 0, nwords*sizeof(s_vpi_vecval));

      for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
	    int word = idx/32;
	    PLI_INT32 mask = 1 << (idx%32);

	    switch (val.value(idx)) {
		case BIT4_0:
		  vp->value.vector[word].aval &= ~mask;
		  vp->value.vector[word].bval &= ~mask;
		  break;
		case BIT4_1:
		  vp->value.vector[word].aval |=  mask;
		  vp->value.vector[word].bval &= ~mask;
		  break;
		case BIT4_X:
		  vp->value.vector[word].aval |=  mask;
		  vp->value.vector[word].bval |=  mask;
		  break;
		case BIT4_Z:
		  vp->value.vector[word].aval &= ~mask;
		  vp->value.vector[word].bval |=  mask;
		  break;
	    }
      }
}

void __vpiVThrVec4Stack::vpi_get_value_strength_(p_vpi_value vp, const vvp_vector4_t&val)
{
      s_vpi_strengthval*op = static_cast<s_vpi_strengthval*>
                             (need_result_buf(val.size() * sizeof(s_vpi_strengthval),
                                              RBUF_VAL));

      for (unsigned idx = 0 ; idx < val.size() ; idx += 1) {
	    switch (val.value(idx)) {
		case BIT4_0:
		  op[idx].logic = vpi0;
		  op[idx].s0 = vpiStrongDrive;
		  op[idx].s1 = 0;
		  break;
		case BIT4_1:
		  op[idx].logic = vpi1;
		  op[idx].s0 = 0;
		  op[idx].s1 = vpiStrongDrive;
		  break;
		case BIT4_X:
		  op[idx].logic = vpiX;
		  op[idx].s0 = vpiStrongDrive;
		  op[idx].s1 = vpiStrongDrive;
		  break;
		case BIT4_Z:
		  op[idx].logic = vpiZ;
		  op[idx].s0 = vpiHiZ;
		  op[idx].s1 = vpiHiZ;
		  break;
	    }
      }

      vp->format = vpiStrengthVal;
      vp->value.strength = op;
}

static vvp_vector4_t vec4_from_stringval_(const char*str, unsigned wid)
{
      unsigned idx = 0;
      const char*cp = str + strlen(str);
      vvp_vector4_t val(wid, BIT4_0);

      while ((idx < wid) && (cp > str)) {
	    unsigned byte = *--cp;
	    for (int bit = 0 ; bit < 8 && idx < wid ; bit += 1) {
		  val.set_bit(idx, (byte & 1) ? BIT4_1 : BIT4_0);
		  byte >>= 1;
		  idx += 1;
	    }
      }

      return val;
}

vpiHandle __vpiVThrVec4Stack::vpi_put_value(p_vpi_value vp, int /*flags*/)
{
      assert(vpip_current_vthread);
      vvp_vector4_t val(expect_width_, BIT4_0);

      switch (vp->format) {
	  case vpiIntVal: {
		long tmp = vp->value.integer;
		for (unsigned idx = 0 ; idx < expect_width_ ; idx += 1) {
		      val.set_bit(idx, (tmp & 1) ? BIT4_1 : BIT4_0);
		      tmp >>= 1;
		}
		break;
	  }

	  case vpiScalarVal:
		val.set_bit(0, scalar_to_bit4(vp->value.scalar));
		break;

	  case vpiVectorVal:
		for (unsigned idx = 0 ; idx < expect_width_ ; idx += 1) {
		      unsigned word = idx / 32;
		      unsigned bidx = idx % 32;
		      unsigned long aval = vp->value.vector[word].aval >> bidx;
		      unsigned long bval = vp->value.vector[word].bval >> bidx;
		      int bit = (aval & 1) | ((bval << 1) & 2);
		      val.set_bit(idx, scalar_to_bit4(bit));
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

	  case vpiStringVal:
		val = vec4_from_stringval_(vp->value.str, expect_width_);
		break;

	  case vpiRealVal:
		val = vvp_vector4_t(expect_width_, vp->value.real);
		break;

	  case vpiTimeVal: {
		unsigned long tmp = vp->value.time->low;
		for (unsigned idx = 0 ; idx < expect_width_ ; idx += 1) {
		      val.set_bit(idx, (tmp & 1) ? BIT4_1 : BIT4_0);
		      if (idx == 31)
			    tmp = vp->value.time->high;
		      else
			    tmp >>= 1;
		}
		break;
	  }

	  default:
	    fprintf(stderr, "internal error: vpi_put_value(<format=%d>)"
		    " not implemented for __vpiVThrVec4Stack.\n", vp->format);
	    assert(0);
	    return 0;
      }

      vthread_set_vec4_stack(vpip_current_vthread, depth_, val);
      return 0;
}

#ifdef CHECK_WITH_VALGRIND
void thread_vthr_delete(vpiHandle item)
{
      handle_map[item] = true;
}

static void thread_vthr_delete_real(vpiHandle item)
{
      __vpiVThrVec4Stack*obj = dynamic_cast<__vpiVThrVec4Stack*>(item);
      delete obj;
}

void vpi_handle_delete()
{
      map<vpiHandle, bool>::iterator iter;
      for (iter = handle_map.begin(); iter != handle_map.end(); ++ iter ) {
	    if (iter->second) thread_vthr_delete_real(iter->first);
	    else thread_word_delete_real(iter->first);
      }
}
#endif


vpiHandle vpip_make_vthr_str_stack(unsigned depth)
{
      __vpiVThrStrStack*obj = new __vpiVThrStrStack(depth);
      return obj;
}

vpiHandle vpip_make_vthr_obj_stack(unsigned depth, char*type)
{
      __vpiVThrObjStack*obj = new __vpiVThrObjStack(depth, type);
      return obj;
}

vpiHandle vpip_make_vthr_vec4_stack(unsigned depth, bool signed_flag, unsigned wid,
                                   vpiHandle typespec)
{
      __vpiVThrVec4Stack*obj = new __vpiVThrVec4Stack(depth, signed_flag, wid, typespec);
      return obj;
}

bool vpip_get_vthr_stack_ref(vpiHandle ref,
                             vpip_vthr_stack_kind_t*kind,
                             unsigned*depth)
{
      if (kind)
            *kind = VPIP_VTHR_STACK_NONE;
      if (depth)
            *depth = 0;
      if (!ref || !kind || !depth)
            return false;

      if (__vpiVThrVec4Stack*vec =
            dynamic_cast<__vpiVThrVec4Stack*>(ref)) {
            *kind = VPIP_VTHR_STACK_VEC4;
            *depth = vec->depth();
            return true;
      }
      if (__vpiVThrWord*real = dynamic_cast<__vpiVThrWord*>(ref)) {
            *kind = VPIP_VTHR_STACK_REAL;
            *depth = real->get_index();
            return true;
      }
      if (__vpiVThrStrStack*str =
            dynamic_cast<__vpiVThrStrStack*>(ref)) {
            *kind = VPIP_VTHR_STACK_STRING;
            *depth = str->depth();
            return true;
      }
      if (__vpiVThrObjStack*obj =
            dynamic_cast<__vpiVThrObjStack*>(ref)) {
            *kind = VPIP_VTHR_STACK_OBJECT;
            *depth = obj->depth();
            return true;
      }
      return false;
}

#ifdef CHECK_WITH_VALGRIND
static map<vpiHandle, bool> stack_map;

void thread_string_delete(vpiHandle item)
{
      stack_map[item] = false;
}

static void thread_string_delete_real(vpiHandle item)
{
      __vpiVThrStrStack*obj = dynamic_cast<__vpiVThrStrStack*>(item);
      delete obj;
}

void thread_object_delete(vpiHandle item)
{
      stack_map[item] = true;
}

static void thread_object_delete_real(vpiHandle item)
{
      __vpiVThrObjStack*obj = dynamic_cast<__vpiVThrObjStack*>(item);
      delete obj;
}

void vpi_stack_delete()
{
      map<vpiHandle, bool>::iterator iter;
      for (iter = stack_map.begin(); iter != stack_map.end(); ++ iter ) {
	    if (iter->second)
		  thread_object_delete_real(iter->first);
	    else
		  thread_string_delete_real(iter->first);
      }
}
#endif
