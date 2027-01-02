/*
 * Copyright (c) 2010-2025 Stephen Williams (steve@icarus.com)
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

# include  "compile.h"
# include  "class_type.h"
# include  "enum_type.h"
# include  "vpi_priv.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  <iostream>
# include  <cassert>
# include  <climits>
# include  <cstdlib>
# include  <cstring>

using namespace std;

class __vpiTypeParameter : public __vpiHandle {
    public:
      __vpiTypeParameter(__vpiScope*scope, const char*name, bool local,
                         unsigned file_idx, unsigned lineno, vpiHandle typespec)
      : scope_(scope), name_(strdup(name)), local_(local), file_idx_(file_idx),
        lineno_(lineno), typespec_(typespec) { }
      ~__vpiTypeParameter() override { free(name_); }
      int get_type_code(void) const override { return vpiTypeParameter; }
      int vpi_get(int code) override
      {
            switch (code) {
                case vpiLocalParam: return local_;
                case vpiLineNo: return lineno_;
                default: return vpiUndefined;
            }
      }
      char* vpi_get_str(int code) override
      {
            if (code == vpiFile) return simple_set_rbuf_str(file_names[file_idx_]);
            return generic_get_str(code, scope_, name_, nullptr);
      }
      vpiHandle vpi_handle(int code) override
      {
            switch (code) {
                case vpiScope: return scope_;
                case vpiModule: return vpip_module(scope_);
                case vpiTypespec: return typespec_;
                default: return nullptr;
            }
      }
    private:
      __vpiScope* scope_;
      char* name_;
      bool local_;
      unsigned file_idx_;
      unsigned lineno_;
      vpiHandle typespec_;
};

void vpip_type_parameter_delete(__vpiHandle*item)
{
      delete dynamic_cast<__vpiTypeParameter*>(item);
}

struct enumconst_s : public __vpiHandle {
      enumconst_s();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;

      const char*name;
      vvp_vector2_t val2;
      vvp_vector4_t val4;
};

struct __vpiEnumTypespec : public __vpiHandle {
      __vpiEnumTypespec();
      int get_type_code(void) const override;
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override
      { return code == vpiName ? const_cast<char*>(typedef_name) : 0; }
      vpiHandle vpi_iterate(int code) override;

      std::vector<enumconst_s> names;
      unsigned width;
      int base_type_code;
      bool is_signed;
	/* The typedef name (37.25 detail 1), or nil. */
      const char*typedef_name = 0;
};


inline __vpiEnumTypespec::__vpiEnumTypespec()
{ }

int __vpiEnumTypespec::get_type_code(void) const
{ return vpiEnumTypespec; }

int __vpiEnumTypespec::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return names.size();

	    /* This is not currently set correctly. We always use vpiReg for
	     * four state variables and vpiBitVar for two state variables.
	     * This minimal functionality is needed to get the next() and
	     * prev() methods to work correctly with invalid values. */
	  case vpiBaseTypespec:
	    return base_type_code;

	  case vpiSigned:
	    return is_signed;

	  default:
	    fprintf(stderr, "vvp error: get %d not supported "
		    "by __vpiEnumTypespec\n", code);
	    assert(0);
	    return 0;
      }
}


vpiHandle __vpiEnumTypespec::vpi_iterate(int code)
{
      if (code == vpiEnumConst) {
	    vpiHandle*args = static_cast<vpiHandle*>
	                                (calloc(names.size(), sizeof(vpiHandle*)));
	    for (size_t idx = 0 ; idx < names.size() ; idx += 1)
		  args[idx] = &names[idx];

	    return vpip_make_iterator(names.size(), args, true);
      }

      return 0;
}


inline enumconst_s::enumconst_s()
{ }

int enumconst_s::get_type_code(void) const
{ return vpiEnumConst; }

int enumconst_s::vpi_get(int code)
{
      switch (code) {
	  case vpiSize:
	    return val4.size()? val4.size() : val2.size();
	  default:
	    return 0;
      }
}


char* enumconst_s::vpi_get_str(int code)
{
      switch (code) {
	  case vpiName:
	    return const_cast<char*> (name);
	  default:
	    return 0;
      }
}


void enumconst_s::vpi_get_value(p_vpi_value val)
{
      if (val4.size() > 0)
	    vpip_vec4_get_value(val4, val4.size(), false, val);
      else if (val->format == vpiIntVal || val->format == vpiObjTypeVal ||
               val->format == vpiVectorVal || val->format == vpiSuppressVal)
	    vpip_vec2_get_value(val2, val2.size(), false, val);
      else  /* The string formats exist only for 4-state vectors. */
	    vpip_vec4_get_value(vector2_to_vector4(val2, val2.size()),
	                        val2.size(), false, val);
}


void compile_enum_base_type(char*label, long base_type_code)
{
      vpiHandle handle = vvp_lookup_handle(label);
      auto*spec = dynamic_cast<__vpiEnumTypespec*>(handle);
      if (!spec) {
	    yyerror("invalid .enum_base metadata");
	    compile_errors += 1;
      } else
	    spec->base_type_code = static_cast<int>(base_type_code);
      free(label);
}

void compile_enum2_type(char*label, long width, bool signed_flag,
                        std::list<struct enum_name_s>*names)
{
      struct __vpiEnumTypespec*spec = new struct __vpiEnumTypespec;
      spec->names = std::vector<enumconst_s> (names->size());
      spec->width = width;
      spec->is_signed = signed_flag;
      spec->base_type_code = vpiBitVar;

      size_t idx = 0;
      for (list<struct enum_name_s>::iterator cur = names->begin()
		 ; cur != names->end() ;  ++cur, ++idx) {
	    spec->names[idx].name = cur->text;
	    if (cur->val4) {
		  vvp_vector4_t value4 = vector4_from_text(cur->val4, width);
		  spec->names[idx].val2 = vvp_vector2_t(value4);
		  free(cur->val4);
	    } else
		  spec->names[idx].val2 = vvp_vector2_t(cur->val2, width);
      }

      assert(idx == spec->names.size());
      compile_vpi_symbol(label, spec);
      vpip_attach_to_current_scope(spec);

      free(label);
      delete names;
}

void compile_enum4_type(char*label, long width, bool signed_flag,
                        std::list<struct enum_name_s>*names)
{
      struct __vpiEnumTypespec*spec = new struct __vpiEnumTypespec;
      spec->names = std::vector<enumconst_s> (names->size());
      spec->width = width;
      spec->is_signed = signed_flag;
      spec->base_type_code = vpiReg;

      size_t idx = 0;
      for (list<struct enum_name_s>::iterator cur = names->begin()
		 ; cur != names->end() ;  ++cur, ++idx) {
	    spec->names[idx].name = cur->text;
	    assert(cur->val4);
	    spec->names[idx].val4 = vector4_from_text(cur->val4, width);
	    free(cur->val4);
	    cur->val4 = 0;
      }

      assert(idx == spec->names.size());
      compile_vpi_symbol(label, spec);
      vpip_attach_to_current_scope(spec);

      free(label);
      delete names;
}

#ifdef CHECK_WITH_VALGRIND
void enum_delete(vpiHandle item)
{
      struct __vpiEnumTypespec*obj = dynamic_cast<__vpiEnumTypespec*>(item);

      for (vector<enumconst_s>::iterator iter = obj->names.begin();
           iter != obj->names.end(); ++ iter ) {
	    delete [] iter->name;
      }

      delete obj;
}
#endif

/*
 * Typespecs that .vartype attaches to a signal (vpiTypespec), so VPI
 * applications such as waveform dumpers see enum and packed struct/union
 * types. A plain vector member has a vpiLogicTypespec or vpiBitTypespec.
 */
struct __vpiVectorTypespec : public __vpiHandle {
      __vpiVectorTypespec(int code, int left, int right, bool signed_flag,
			  vpiHandle element = 0, bool scalar = false)
      : code_(code), left_(left), right_(right), signed_(signed_flag),
	element_(element), scalar_(scalar) { }
      int get_type_code(void) const override { return code_; }
      char* vpi_get_str(int code) override
      { return code == vpiName ? const_cast<char*>(typedef_name) : 0; }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiLeftRange: return new __vpiDecConst(left_);
		case vpiRightRange: return new __vpiDecConst(right_);
		case vpiElemTypespec: return element_;
		default: return 0;
	    }
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiRange) return 0;
	    vpiHandle*args = new vpiHandle[1];
	    args[0] = vpip_make_range(left_, right_);
	    return vpip_make_iterator(1, args, true);
      }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return abs(left_ - right_) + 1;
		case vpiLeftRange: return left_;
		case vpiRightRange: return right_;
		case vpiSigned: return signed_;
		case vpiScalar: return scalar_ ? 1 : 0;
		case vpiVector: return scalar_ ? 0 : 1;
		default: return 0;
	    }
      }
      int left_bound() const { return left_; }
      int right_bound() const { return right_; }
      bool scalar_flag() const { return scalar_; }
      const char*typedef_name = 0;
    private:
      int code_, left_, right_;
      bool signed_;
      vpiHandle element_;
      bool scalar_;
};

/* A packed array dimension over an element typespec (IEEE 1800-2017/2023
 * Annex M.2 vpiPackedArrayTypespec). The leftmost range belongs to this
 * node; vpiElemTypespec removes that range. */
struct __vpiPackedArrayTypespec : public __vpiHandle {
      __vpiPackedArrayTypespec(int left, int right, unsigned width,
                               vpiHandle element)
      : left_(left), right_(right), width_(width), element_(element) { }
      int get_type_code(void) const override { return vpiPackedArrayTypespec; }
      char* vpi_get_str(int code) override
      { return code == vpiName ? const_cast<char*>(typedef_name) : 0; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return static_cast<int>(width_);
		case vpiLeftRange: return left_;
		case vpiRightRange: return right_;
		case vpiSigned:
		  return element_ ? element_->vpi_get(vpiSigned) : 0;
		case vpiVector: return 1;
		case vpiScalar: return 0;
		default: return 0;
	    }
      }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiLeftRange: return new __vpiDecConst(left_);
		case vpiRightRange: return new __vpiDecConst(right_);
		case vpiElemTypespec: return element_;
		default: return 0;
	    }
      }
      vpiHandle vpi_iterate(int code) override;
      const char*typedef_name = 0;
      int left_, right_;
      unsigned width_;
      vpiHandle element_;
};

class __vpiBuiltinTypespec : public __vpiHandle {
    public:
      explicit __vpiBuiltinTypespec(int code) : code_(code) { }
      int get_type_code(void) const override { return code_; }
      int vpi_get(int code) override
      {
	    if (code == vpiSize) return code_ == vpiIntTypespec ? 32 : 1;
	    if (code == vpiSigned) return code_ == vpiIntTypespec;
	    return 0;
      }
    private:
      int code_;
};

vpiHandle vpip_make_builtin_typespec(int type_code)
{
      static __vpiBuiltinTypespec int_typespec(vpiIntTypespec);
      static __vpiBuiltinTypespec real_typespec(vpiRealTypespec);
      static __vpiBuiltinTypespec shortreal_typespec(vpiShortRealTypespec);
      static __vpiBuiltinTypespec string_typespec(vpiStringTypespec);
      static __vpiBuiltinTypespec chandle_typespec(vpiChandleTypespec);
      switch (type_code) {
	  case vpiIntTypespec: return &int_typespec;
	  case vpiRealTypespec: return &real_typespec;
	  case vpiShortRealTypespec: return &shortreal_typespec;
	  case vpiStringTypespec: return &string_typespec;
	  case vpiChandleTypespec: return &chandle_typespec;
	  default: return 0;
      }
}

vpiHandle vpip_make_vector_typespec(int type_code, int left, int right,
                                    bool signed_flag)
{
      if (type_code != vpiLogicTypespec && type_code != vpiBitTypespec)
	    return 0;
      return new __vpiVectorTypespec(type_code, left, right, signed_flag);
}

struct __vpiTypespecMember : public __vpiHandle {
      int get_type_code(void) const override { return vpiTypespecMember; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return (int)width;
		case vpiRandType: return rand_type;
		default: return 0;
	    }
      }
      char* vpi_get_str(int code) override
      { return code == vpiName ? name : 0; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiTypespec) return typespec;
	    if (code == vpiExpr) return default_expr;
	    return 0;
      }

      char*name = 0;
      unsigned width = 0;
      int rand_type = vpiNotRand;
      vpiHandle typespec = 0;
      vpiHandle default_expr = 0;
};

static vpiHandle unwrap_typespec_alias_(vpiHandle spec);

class __vpiArrayTypespec : public __vpiHandle {
    public:
      __vpiArrayTypespec(int left, int right, vpiHandle element)
      : left_(left), right_(right), element_(element),
	array_kind_(vpiStaticArray), index_typespec_(0) { }
      __vpiArrayTypespec(int kind, vpiHandle element,
			vpiHandle index_typespec = 0)
      : left_(0), right_(0), element_(element), array_kind_(kind),
	index_typespec_(index_typespec) { }
      int get_type_code(void) const override { return vpiArrayTypespec; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiArrayType: return array_kind_;
		case vpiLeftRange:
		  return array_kind_ == vpiStaticArray ? left_ : 0;
		case vpiRightRange:
		  return array_kind_ == vpiStaticArray ? right_ : 0;
		case vpiSize:
		  return array_kind_ == vpiStaticArray
			? abs(left_ - right_) + 1 : 0;
		default: return 0;
	    }
      }
      char* vpi_get_str(int code) override
      {
	    return code == vpiName ? const_cast<char*>(typedef_name) : 0;
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiLeftRange && array_kind_ == vpiStaticArray)
		  return new __vpiDecConst(left_);
	    if (code == vpiRightRange && array_kind_ == vpiStaticArray)
		  return new __vpiDecConst(right_);
	    if (code == vpiElemTypespec) return element_;
	    if (code == vpiIndexTypespec) return index_typespec_;
	    return 0;
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiRange || array_kind_ != vpiStaticArray) return 0;
	    std::vector<vpiHandle> ranges;
	    const __vpiArrayTypespec*node = this;
	    while (node && node->array_kind_ == vpiStaticArray) {
		  ranges.push_back(vpip_make_range(node->left_, node->right_));
		  vpiHandle next = unwrap_typespec_alias_(node->element_);
		  node = dynamic_cast<const __vpiArrayTypespec*>(next);
	    }
	    vpiHandle*args = static_cast<vpiHandle*>(
		  calloc(ranges.size(), sizeof(vpiHandle)));
	    for (size_t idx = 0; idx < ranges.size(); idx += 1)
		  args[idx] = ranges[idx];
	    return vpip_make_iterator(ranges.size(), args, true);
      }
      vpiHandle element_handle() const { return element_; }
      unsigned long long dimension_size() const
      { return static_cast<unsigned long long>(llabs(
	      static_cast<long long>(left_) - right_)) + 1; }
      const char*typedef_name = 0;
    private:
      int left_, right_;
      vpiHandle element_;
      int array_kind_;
      vpiHandle index_typespec_;
};

static vpiHandle unwrap_typespec_alias_(vpiHandle spec);

static bool array_typespec_dimensions_(vpiHandle spec,
				       unsigned long long*product,
				       unsigned*dims)
{
      *product = 1;
      *dims = 0;
      spec = unwrap_typespec_alias_(spec);
      __vpiArrayTypespec*node = dynamic_cast<__vpiArrayTypespec*>(spec);
      while (node) {
	    unsigned long long size = node->dimension_size();
	    if (!size || *product > ~0ULL / size) return false;
	    *product *= size;
	    *dims += 1;
	    vpiHandle next = unwrap_typespec_alias_(node->element_handle());
	    node = dynamic_cast<__vpiArrayTypespec*>(next);
      }
      return *dims > 0;
}

struct __vpiVoidTypespec : public __vpiHandle {
      int get_type_code(void) const override { return vpiVoidTypespec; }
      int vpi_get(int code) override
      { (void)code; return 0; }
};

struct __vpiStructTypespec : public __vpiHandle {
      explicit __vpiStructTypespec(int code, bool packed = true,
                                   bool tagged = false, bool soft = false)
      : code_(code), packed_(packed), tagged_(tagged), soft_(soft) { }
      int get_type_code(void) const override { return code_; }
      char* vpi_get_str(int code) override
      { return code == vpiName ? const_cast<char*>(typedef_name) : 0; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return width;
		case vpiPacked: return packed_ ? 1 : 0;
		case vpiTagged: return tagged_ ? 1 : 0;
		case vpiSoft: return soft_ ? 1 : 0;
		default: return 0;
	    }
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiTypespecMember || members.empty()) return 0;
	    vpiHandle*args = static_cast<vpiHandle*>
		  (calloc(members.size(), sizeof(vpiHandle)));
	    for (size_t idx = 0 ; idx < members.size() ; idx += 1)
		  args[idx] = members[idx];
	    return vpip_make_iterator(members.size(), args, true);
      }

      unsigned width = 0;
      std::vector<__vpiTypespecMember*> members;
      const char*typedef_name = 0;
    private:
      int code_;
      bool packed_ = true;
      bool tagged_ = false;
      bool soft_ = false;
};

/* A typedef alias (37.25 detail 1): its own name, vpiTypedefAlias to the
   typespec of the typedef it aliases; everything else is that typespec's. */
class __vpiTypespecAlias : public __vpiHandle {
    public:
      __vpiTypespecAlias(const char*name, vpiHandle aliased)
      : name_(name), aliased_(aliased) { }
      int get_type_code(void) const override
      { return aliased_->get_type_code(); }
      int vpi_get(int code) override { return aliased_->vpi_get(code); }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    return aliased_->vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiTypedefAlias) return aliased_;
	    return aliased_->vpi_handle(code);
      }
      vpiHandle vpi_iterate(int code) override
      { return aliased_->vpi_iterate(code); }
    private:
      const char*name_;
      vpiHandle aliased_;
};

static vpiHandle unwrap_typespec_alias_(vpiHandle spec)
{
      while (auto*alias = dynamic_cast<__vpiTypespecAlias*>(spec))
	    spec = alias->vpi_handle(vpiTypedefAlias);
      return spec;
}

static void collect_packed_ranges_(vpiHandle spec,
				   std::vector<vpiHandle>&ranges)
{
      while (auto*alias = dynamic_cast<__vpiTypespecAlias*>(spec))
	    spec = alias->vpi_handle(vpiTypedefAlias);
      if (auto*array = dynamic_cast<__vpiPackedArrayTypespec*>(spec)) {
	    ranges.push_back(vpip_make_range(array->left_, array->right_));
	    collect_packed_ranges_(array->element_, ranges);
      } else if (auto*vector = dynamic_cast<__vpiVectorTypespec*>(spec)) {
	    if (!vector->scalar_flag())
		  ranges.push_back(vpip_make_range(vector->left_bound(),
						   vector->right_bound()));
      }
}

vpiHandle __vpiPackedArrayTypespec::vpi_iterate(int code)
{
      if (code != vpiRange) return 0;
      std::vector<vpiHandle> ranges;
      collect_packed_ranges_(this, ranges);
      vpiHandle*args = static_cast<vpiHandle*>(
			calloc(ranges.size(), sizeof(vpiHandle)));
      for (size_t idx = 0; idx < ranges.size(); idx += 1)
	    args[idx] = ranges[idx];
      return vpip_make_iterator(ranges.size(), args, true);
}

/* Render the declared type of a packed value for %p. Struct members are
   laid out MSB first. */
std::string vpip_format_packed_value(vpiHandle spec, vvp_vector4_t value,
				    bool assignment_pattern)
{
      while (auto*alias = dynamic_cast<__vpiTypespecAlias*>(spec))
	    spec = alias->vpi_handle(vpiTypedefAlias);

      const bool is_union = spec->get_type_code() == vpiUnionTypespec;
      if (spec->get_type_code() == vpiStructTypespec
	  || (assignment_pattern && is_union)) {
	    auto*aggregate = static_cast<__vpiStructTypespec*>(spec);
	    if (value.size() != aggregate->width) return {};
	    std::string result = "'{";
	    unsigned remaining = value.size();
	    for (const auto*member : aggregate->members) {
		  remaining = is_union ? 0 : remaining - member->width;
		  if (member != aggregate->members.front()) result += ", ";
		  result += member->name;
		  result += ':';
		  /* A one-bit four-state member displays as x or z, not as a
		     sized literal; wider members keep every bit of an assignment
		     pattern (IEEE 1800-2017/2023 21.2.1.7). */
		  result += vpip_format_packed_value(member->typespec,
		        value.subvalue(remaining, member->width),
		        assignment_pattern && member->width > 1);
		  if (is_union) break;
	    }
	    result += '}';
	    return result;
      }

      if (auto*enumeration = dynamic_cast<__vpiEnumTypespec*>(spec)) {
	    if (value.size() != enumeration->width) return {};
	    if (enumeration->base_type_code == vpiBitVar) value.cast2();
	    for (const auto&literal : enumeration->names) {
		  if (literal.val4.size() ? value.eeq(literal.val4)
		      : value.eeq(vector2_to_vector4(literal.val2, literal.val2.size())))
			return literal.name;
	    }
      } else if (spec->get_type_code() == vpiBitTypespec) {
	    value.cast2();
      }

      const bool is_signed = spec->vpi_get(vpiSigned);
      if (assignment_pattern)
	    return vpip_format_integral_literal(value, is_signed);

      // log10(2) < 0.30103. Leave space for the sign and the terminator.
      unsigned cap = value.size() * 30103ULL / 100000 + 3;
      std::vector<char> decimal(cap);
      vpip_vec4_to_dec_str(value, decimal.data(), cap, is_signed);
      return decimal.data();
}

std::string vpip_format_integral_literal(const vvp_vector4_t&value, bool is_signed)
{
      if (value.has_xz()) {
	    // Preserve every X and Z in a legal literal.
	    std::string out = std::to_string(value.size());
	    out += is_signed ? "'sb" : "'b";
	    for (unsigned bit = value.size(); bit > 0; --bit)
		  out += vvp_bit4_to_ascii(value.value(bit - 1));
	    return out;
      }

      return vpip_format_integral_decimal(value, is_signed);
}

std::string vpip_format_integral_decimal(const vvp_vector4_t&value, bool is_signed)
{
      // log10(2) < 0.30103. Leave space for the sign and the terminator.
      unsigned cap = value.size() * 30103ULL / 100000 + 3;
      std::vector<char> decimal(cap);
      vpip_vec4_to_dec_str(value, decimal.data(), cap, is_signed);
      return decimal.data();
}

/* Parse one type of a .vartype string (see tgt-vvp emit_vartypes).
 * Return 0 and set *missing when an enum label is not defined yet. */
static vpiHandle parse_vartype(const char*&cp, unsigned&width, bool&missing)
{
      char*end;
      switch (*cp) {
	  case 'N': {
		/* N<len>:<name><type> -- a length-delimited typedef name
		   (37.25 detail 1). The old N<name>:<type> spelling is kept
		   as a compatibility fallback. An enum keeps the first name
		   it is given. On a type that already has a name it is a
		   typedef alias. */
		size_t len;
		if (isdigit((unsigned char)cp[1])) {
		      char*len_end = 0;
		      len = strtoul(cp + 1, &len_end, 10);
		      if (len_end == cp + 1 || *len_end != ':' ||
		          strlen(len_end + 1) < len)
			    return 0;
		      const char*name = vpip_name_string(
		            std::string(len_end + 1, len).c_str());
		      cp = len_end + 1 + len;
		      bool inner_named = *cp == 'N';
		      bool inner_time = *cp == 'T';
		      bool inner_builtin = *cp == 'A';
		      vpiHandle type = parse_vartype(cp, width, missing);
		      if (type && (inner_time || inner_builtin))
		            return new __vpiTypespecAlias(name, type);
		      if (type && inner_named && type->vpi_get_str(vpiName))
		            return new __vpiTypespecAlias(name, type);
		      if (__vpiStructTypespec*st = dynamic_cast<__vpiStructTypespec*>(type))
		            st->typedef_name = name;
		      else if (__vpiVectorTypespec*vt = dynamic_cast<__vpiVectorTypespec*>(type))
		            vt->typedef_name = name;
		      else if (__vpiEnumTypespec*et = dynamic_cast<__vpiEnumTypespec*>(type)) {
		            if (!et->typedef_name) et->typedef_name = name;
		      }
		      else if (__vpiPackedArrayTypespec*pt =
			     dynamic_cast<__vpiPackedArrayTypespec*>(type)) {
		            if (!pt->typedef_name) pt->typedef_name = name;
		      }
		      else if (__vpiArrayTypespec*at =
			     dynamic_cast<__vpiArrayTypespec*>(type)) {
		            if (!at->typedef_name) at->typedef_name = name;
		      }
		      return type;
		}
		len = strcspn(cp + 1, ":");
		if (len == 0 || cp[1 + len] != ':') return 0;
		const char*name = vpip_name_string(std::string(cp + 1, len).c_str());
		cp += len + 2;
		bool inner_named = *cp == 'N';
		bool inner_time = *cp == 'T';
		bool inner_builtin = *cp == 'A';
		vpiHandle type = parse_vartype(cp, width, missing);
		if (type && (inner_time || inner_builtin))
		      return new __vpiTypespecAlias(name, type);
		if (type && inner_named && type->vpi_get_str(vpiName))
		      return new __vpiTypespecAlias(name, type);
		if (__vpiStructTypespec*st = dynamic_cast<__vpiStructTypespec*>(type))
		      st->typedef_name = name;
		else if (__vpiVectorTypespec*vt = dynamic_cast<__vpiVectorTypespec*>(type))
		      vt->typedef_name = name;
		else if (__vpiEnumTypespec*et = dynamic_cast<__vpiEnumTypespec*>(type)) {
		      if (!et->typedef_name) et->typedef_name = name;
		}
		else if (__vpiPackedArrayTypespec*pt =
			 dynamic_cast<__vpiPackedArrayTypespec*>(type)) {
		      if (!pt->typedef_name) pt->typedef_name = name;
		}
		else if (__vpiArrayTypespec*at =
			 dynamic_cast<__vpiArrayTypespec*>(type)) {
		      if (!at->typedef_name) at->typedef_name = name;
		}
		return type;
	  }
	  case 'D': {
		/* D<len>:<label> -- a class typespec scope. */
		if (!isdigit((unsigned char)cp[1])) return 0;
		char*len_end = 0;
		size_t len = strtoul(cp + 1, &len_end, 10);
		if (len_end == cp + 1 || *len_end != ':' ||
		    strlen(len_end + 1) < len)
		      return 0;
		std::string label(len_end + 1, len);
		cp = len_end + 1 + len;
		vpiHandle handle = vvp_lookup_handle(label.c_str());
		if (!handle) {
		      missing = true;
		      return 0;
		}
		if (handle->get_type_code() != vpiClassTypespec) return 0;
		return handle;
	  }
	  case 'T': {
		++cp;
		bool signed_flag = *cp == 's';
		if (signed_flag) ++cp;
		width = 64;
		return new __vpiVectorTypespec(vpiTimeTypespec, 63, 0, signed_flag);
	  }
	  case 'A': {
		/* A<vpitype>:<width>:<signed> -- a declared built-in atom. The
		   kind must match the width so a corrupt string is rejected. */
		long code = strtol(cp + 1, &end, 10);
		if (end == cp + 1 || *end != ':') return 0;
		cp = end + 1;
		long size = strtol(cp, &end, 10);
		if (end == cp || *end != ':' || size <= 0 || size > INT_MAX)
		      return 0;
		cp = end + 1;
		if (*cp != '0' && *cp != '1') return 0;
		bool signed_flag = *cp == '1';
		cp += 1;
		width = size;
		switch (code) {
		  case vpiIntTypespec:
			if (size != 32) return 0;
			break;
		  case vpiIntegerTypespec:
			if (size != 32) return 0;
			break;
		  case vpiByteTypespec:
			if (size != 8) return 0;
			break;
		  case vpiShortIntTypespec:
			if (size != 16) return 0;
			break;
		  case vpiLongIntTypespec:
			if (size != 64) return 0;
			break;
		  case vpiRealTypespec:
			if (size != 1 || signed_flag) return 0;
			width = 1;
			return vpip_make_builtin_typespec(vpiRealTypespec);
		  case vpiShortRealTypespec:
			if (size != 1 || signed_flag) return 0;
			width = 1;
			return vpip_make_builtin_typespec(vpiShortRealTypespec);
		  case vpiStringTypespec:
			if (size != 1 || signed_flag) return 0;
			width = 1;
			return vpip_make_builtin_typespec(vpiStringTypespec);
		  case vpiChandleTypespec:
			if (size != 1 || signed_flag) return 0;
			width = 1;
			return vpip_make_builtin_typespec(vpiChandleTypespec);
		  default:
			return 0;
		}
		return new __vpiVectorTypespec(static_cast<int>(code),
					       static_cast<int>(size) - 1, 0,
					       signed_flag);
	  }
	  case 'V':
	  case 'B': {
		int code = *cp == 'V' ? vpiLogicTypespec : vpiBitTypespec;
		++cp;
		bool signed_flag = *cp == 's';
		if (signed_flag) ++cp;
		if (*cp == '*') {
		      ++cp;
		      width = 1;
		      return new __vpiVectorTypespec(code, 0, 0, signed_flag, 0, true);
		}
		std::vector<std::pair<int, int> > ranges;
		do {
		      long long left = strtoll(cp, &end, 10);
		      if (end == cp || *end != ':' || left < INT_MIN || left > INT_MAX)
			return 0;
		      cp = end + 1;
		      long long right = strtoll(cp, &end, 10);
		      if (end == cp || right < INT_MIN || right > INT_MAX)
			return 0;
		      cp = end;
		      ranges.push_back(std::make_pair(static_cast<int>(left),
					      static_cast<int>(right)));
		} while (*cp == '|' && ++cp);
		if (ranges.size() == 1) {
		      long long size = llabs(static_cast<long long>(ranges[0].first)
				     - ranges[0].second) + 1;
		      if (size > INT_MAX) return 0;
		      width = size;
		      return new __vpiVectorTypespec(code, ranges[0].first,
					     ranges[0].second, signed_flag);
		}
		unsigned long long total = 1;
		for (const auto& range : ranges) {
		      unsigned long long size = llabs(
			    static_cast<long long>(range.first) - range.second) + 1;
		      if (total > static_cast<unsigned long long>(INT_MAX) / size)
			return 0;
		      total *= size;
		}
		width = total;
		struct build_s {
		      static vpiHandle make(int code,
				    const std::vector<std::pair<int, int> >& ranges,
				    size_t start, bool signed_flag)
		      {
			    unsigned long long size = llabs(
				  static_cast<long long>(ranges[start].first)
				  - ranges[start].second) + 1;
			    if (start + 1 == ranges.size())
				  return new __vpiVectorTypespec(code,
						ranges[start].first,
						ranges[start].second,
						signed_flag);
			    for (size_t idx = start + 1; idx < ranges.size(); idx += 1) {
				  unsigned long long dim = llabs(
						static_cast<long long>(ranges[idx].first)
						- ranges[idx].second) + 1;
				  size *= dim;
			    }
			    vpiHandle elem = make(code, ranges, start + 1,
						  signed_flag);
			    return new __vpiVectorTypespec(code,
						  static_cast<int>(size) - 1, 0,
						  signed_flag, elem);
		      }
		};
		return build_s::make(code, ranges, 0, signed_flag);
	  }
	  case 'E': {
		unsigned long size = strtoul(cp+1, &end, 10);
		if (end == cp+1 || *end != ':' || size == 0 || size > INT_MAX)
		      return 0;
		cp = end + 1;
		size_t len = strcspn(cp, ",}");
		if (len == 0) return 0;
		std::string label(cp, len);
		cp += len;
		vpiHandle handle = vvp_lookup_handle(label.c_str());
		if (!handle) missing = true;
		auto*enum_type = dynamic_cast<__vpiEnumTypespec*>(handle);
		if (!enum_type || enum_type->width != size) return 0;
		width = size;
		return enum_type;
	  }
	  case 'd':
	  case 'q': {
		/* d<element> / q<element> -- dynamic array or queue. */
		int kind = *cp == 'd' ? vpiDynamicArray : vpiQueueArray;
		++cp;
		unsigned elem_width = 0;
		vpiHandle elem = parse_vartype(cp, elem_width, missing);
		if (!elem || elem_width == 0) return 0;
		width = elem_width;
		return new __vpiArrayTypespec(kind, elem);
	  }
	  case 'a': {
		/* a w<element> / a t<index><element> -- wildcard or typed-key
		   associative array. */
		++cp;
		vpiHandle index = 0;
		if (*cp == 'w') {
		      ++cp;
		} else if (*cp == 't') {
		      ++cp;
		      unsigned index_width = 0;
		      index = parse_vartype(cp, index_width, missing);
		      if (!index || index_width == 0) return 0;
		} else return 0;
		unsigned elem_width = 0;
		vpiHandle elem = parse_vartype(cp, elem_width, missing);
		if (!elem || elem_width == 0) return 0;
		width = elem_width;
		return new __vpiArrayTypespec(vpiAssocArray, elem, index);
	  }
	  case 'P': {
		/* P<left>:<right>;<element> -- one packed array dimension. */
		++cp;
		long long left = strtoll(cp, &end, 10);
		if (end == cp || *end != ':' || left < INT_MIN || left > INT_MAX)
		      return 0;
		cp = end + 1;
		long long right = strtoll(cp, &end, 10);
		if (end == cp || *end != ';' || right < INT_MIN || right > INT_MAX)
		      return 0;
		cp = end + 1;
		unsigned elem_width = 0;
		vpiHandle elem = parse_vartype(cp, elem_width, missing);
		if (!elem || elem_width == 0) return 0;
		unsigned long long dim = llabs(left - right) + 1;
		if (dim == 0 || elem_width > static_cast<unsigned>(INT_MAX) / dim)
		      return 0;
		width = static_cast<unsigned>(dim * elem_width);
		return new __vpiPackedArrayTypespec(static_cast<int>(left),
						    static_cast<int>(right),
						    width, elem);
	  }
	  case 'R': {
		++cp;
		std::vector<std::pair<int, int> > dims;
		do {
		      long long left = strtoll(cp, &end, 10);
		      if (end == cp || *end != ':' || left < INT_MIN || left > INT_MAX)
			    return 0;
		      cp = end + 1;
		      long long right = strtoll(cp, &end, 10);
		      if (end == cp || right < INT_MIN || right > INT_MAX)
			    return 0;
		      cp = end;
		      dims.push_back(std::make_pair(static_cast<int>(left),
						    static_cast<int>(right)));
		} while (*cp == '|' && ++cp);
		if (dims.empty() || *cp != ';') return 0;
		++cp;
		unsigned elem_width = 0;
		vpiHandle elem = parse_vartype(cp, elem_width, missing);
		if (!elem || elem_width == 0) return 0;
		unsigned long long total = 1;
		for (const auto& dim : dims) {
		      unsigned long long size = static_cast<unsigned long long>(llabs(
			    static_cast<long long>(dim.first) - dim.second)) + 1;
		      if (total > ~0ULL / size) return 0;
		      total *= size;
		}
		vpiHandle node = elem;
		for (size_t idx = dims.size(); idx-- > 0; )
		      node = new __vpiArrayTypespec(dims[idx].first, dims[idx].second,
						    node);
		width = elem_width;
		return node;
	  }
	  case 'Z': {
		++cp;
		width = 0;
		return new __vpiVoidTypespec;
	  }
	  case 'S':
	  case 'U':
	  case 'W':
	  case 's':
	  case 'u':
	  case 't':
	  case 'G': {
		bool soft = *cp == 'W';
		bool is_union = *cp == 'U' || *cp == 'u' || *cp == 't'
			    || *cp == 'G' || soft;
		bool packed = *cp == 'S' || *cp == 'U' || *cp == 'G' || soft;
		bool tagged = *cp == 't' || *cp == 'G';
		if (soft && (!is_union || !packed || tagged)) return 0;
		unsigned declared_storage = 0;
		if (*cp == 'G' && cp[1] != '{') {
		      char*storage_end = 0;
		      unsigned long storage = strtoul(cp + 1, &storage_end, 10);
		      if (storage_end == cp + 1 || *storage_end != '{' ||
		          storage == 0 || storage > INT_MAX)
			    return 0;
		      declared_storage = static_cast<unsigned>(storage);
		      cp = storage_end + 1;
		} else {
		      if (cp[1] != '{') return 0;
		      cp += 2;
		}
		__vpiStructTypespec*spec = new __vpiStructTypespec(
		      is_union ? vpiUnionTypespec : vpiStructTypespec,
		      packed, tagged, soft);
		while (*cp && *cp != '}') {
		      __vpiTypespecMember*member = new __vpiTypespecMember;
		      size_t len = strspn(cp,
		            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_$");
		      if (len == 0 || (cp[len] != '=' && cp[len] != '@')) return 0;
		      member->name = static_cast<char*>(malloc(len + 1));
		      memcpy(member->name, cp, len);
		      member->name[len] = 0;
		      cp += len;
		      if (*cp == '@') {
			    cp += 1;
			    if (*cp == 'r') member->rand_type = vpiRand;
			    else if (*cp == 'c') member->rand_type = vpiRandC;
			    else return 0;
			    cp += 1;
		      }
		      if (*cp != '=') return 0;
		      cp += 1;
		      member->typespec = parse_vartype(cp, member->width, missing);
		      if (!member->typespec) return 0;
		      if (*cp == '?') {
			cp += 1;
			if (!*cp) return 0;
			char kind = *cp++;
			char*len_end = 0;
			unsigned long len = strtoul(cp, &len_end, 10);
			if (len_end == cp || *len_end != ':' ||
			    len > strlen(len_end + 1))
			      return 0;
			const char*payload = len_end + 1;
			cp = payload + len;
			std::string data(payload, len);
			switch (kind) {
			    case 'I': {
				  char*num_end = 0;
				  unsigned long width = strtoul(data.c_str(), &num_end, 10);
				  if (num_end == data.c_str() || *num_end != ':' ||
				      width == 0 || width > INT_MAX)
					return 0;
				  const char*rest = num_end + 1;
				  if (*rest != '0' && *rest != '1') return 0;
				  bool signed_flag = *rest == '1';
				  rest += 1;
				  if (*rest != ':') return 0;
				  rest += 1;
				  if (strlen(rest) != width) return 0;
				  for (unsigned idx = 0; idx < width; idx += 1)
					if (rest[idx] != '0' && rest[idx] != '1' &&
					    rest[idx] != 'x' && rest[idx] != 'z')
						  return 0;
				  char*tmp = static_cast<char*>(malloc(width + 2));
				  if (!tmp) return 0;
				  char*dp = tmp;
				  if (signed_flag) *dp++ = 's';
				  memcpy(dp, rest, width);
				  dp[width] = 0;
				  member->default_expr =
					vpip_make_binary_const(static_cast<unsigned>(width),
							       tmp, 0);
				  free(tmp);
				  break;
			    }
			    case 'R': {
				  char*real_end = 0;
				  double value = strtod(data.c_str(), &real_end);
				  if (real_end == data.c_str() || *real_end) return 0;
				  member->default_expr = vpip_make_real_const(value);
				  break;
			    }
			    case 'S': {
				  char*text = new char[len + 1];
				  memcpy(text, payload, len);
				  text[len] = 0;
				  member->default_expr = vpip_make_string_const(text);
				  break;
			    }
			    case 'N':
				  if (len != 0) return 0;
				  member->default_expr = vpip_make_null_const();
				  break;
			    case 'P': {
				  vpiHandle handle = vvp_lookup_handle(data.c_str());
				  if (!handle) {
					missing = true;
					return 0;
				  }
				  member->default_expr = handle;
				  break;
			    }
			    default:
				  return 0;
			}
		      }
		      bool void_member =
		            member->typespec->get_type_code() == vpiVoidTypespec;
		      if (void_member && (!is_union || !tagged)) return 0;
		      if (!void_member && member->width == 0) return 0;
		      spec->members.push_back(member);
		      if (is_union) {
			    if (member->width > spec->width)
				  spec->width = member->width;
		      } else {
			    if (member->width > INT_MAX - spec->width) return 0;
			    spec->width += member->width;
		      }
		      if (*cp == '}') break;
		      if (*cp != ',' || cp[1] == '}') return 0;
		      cp += 1;
		}
		if (*cp != '}' || spec->members.empty()) return 0;
		cp += 1;
		if (declared_storage && (!tagged || !packed ||
		    declared_storage < spec->width)) return 0;
		if (declared_storage) spec->width = declared_storage;
		width = spec->width;
		return spec;
	  }
	  default:
	    return 0;
      }
}

class vartype_resolv_t : public resolv_list_s {
    public:
      vartype_resolv_t(char*label, char*text)
      : resolv_list_s(label), text_(text) { }
      ~vartype_resolv_t() override { delete[] text_; }

      bool resolve(bool message_flag) override
      {
	    __vpiCobjectVar*cobject = dynamic_cast<__vpiCobjectVar*>(vvp_lookup_handle(label()));
	    __vpiArray*vif_array = dynamic_cast<__vpiArray*>(vvp_lookup_handle(label()));
	    if ((cobject || vif_array) && text_[0] == 'I') {
		  char*sep;
		  unsigned long len = strtoul(text_ + 1, &sep, 10);
		  if (sep == text_ + 1 || *sep != ':' || len == 0 ||
		      len > strlen(sep + 1) ||
		      !(cobject ? cobject->get_type_code() == vpiVirtualInterfaceVar
		                 : vif_array->is_virtual_interface_array())) {
			  yyerror("invalid .vartype metadata");
			  compile_errors += 1;
		  } else {
			  std::string defname(sep + 1, len);
			  vpiHandle type = vpip_make_interface_typespec(defname.c_str(), sep + 1 + len);
			  if (cobject) cobject->set_interface_typespec(type);
			  else vif_array->typespec = type;
		  }
		  return true;
	    }
	    __vpiSignal*sig = dynamic_cast<__vpiSignal*>(vvp_lookup_handle(label()));
	    __vpiArray*array = dynamic_cast<__vpiArray*>(vvp_lookup_handle(label()));
	    __vpiDarrayVar*darray = dynamic_cast<__vpiDarrayVar*>(vvp_lookup_handle(label()));
	        const char*cp = text_;
    unsigned width = 0;
    bool missing = false;
    vpiHandle spec = (sig || array || darray || cobject)
		  ? parse_vartype(cp, width, missing) : 0;
    if (cobject) {
	      const int kind = spec ? spec->get_type_code() : 0;
	      if (!spec || *cp || missing ||
	          (kind != vpiStructTypespec && kind != vpiUnionTypespec)) {
		    if (missing && !message_flag) return false;
		    yyerror("invalid .vartype metadata");
		    compile_errors += 1;
		    return true;
	      }
	      cobject->set_typespec(spec);
	      return true;
    }
    /* A net array can be declared before the drivers of its word nets.
     * Those words attach during link cleanup, so defer width checks until
     * the first word exists instead of calling get_word_size() on an
     * incomplete array. */
    bool array_net_words_pending = array && array->nets
	  && (array->get_size() == 0 || array->nets[0] == nullptr);
    if (array_net_words_pending && !message_flag)
	  return false;
    bool array_width_available = array && !array_net_words_pending;
	    bool aggregate_type = spec &&
	          (spec->get_type_code() == vpiStructTypespec ||
	           spec->get_type_code() == vpiUnionTypespec ||
	           spec->get_type_code() == vpiEnumTypespec);
	    vpiHandle leaf_spec = spec;
	    while (leaf_spec && leaf_spec->get_type_code()
			  == vpiPackedArrayTypespec)
		  leaf_spec = leaf_spec->vpi_handle(vpiElemTypespec);
	    bool leaf_aggregate = leaf_spec &&
	          (leaf_spec->get_type_code() == vpiStructTypespec ||
	           leaf_spec->get_type_code() == vpiUnionTypespec ||
	           leaf_spec->get_type_code() == vpiEnumTypespec);
	    int leaf_width = leaf_aggregate ? vpi_get(vpiSize, leaf_spec) : 0;
	    bool signal_width_matches = sig && width == sig->width();
	    bool packed_aggregate_width_candidate = sig && aggregate_type &&
	          width > 0 && sig->width() > width && sig->width() % width == 0;
	    if (packed_aggregate_width_candidate &&
	        sig->declared_packed_ranges.empty() && !message_flag)
	      return false;
	    bool packed_base_dimension_matches = sig &&
	          sig->declared_packed_ranges.size() > 1 && width > 0 &&
	          static_cast<unsigned>(labs(static_cast<long>(
	                sig->declared_packed_ranges.back().left) -
	                sig->declared_packed_ranges.back().right) + 1) == width;
	    bool packed_aggregate_width_matches =
	          packed_aggregate_width_candidate &&
	          packed_base_dimension_matches;
	    const vvp_container_layout_s*layout = darray
		  ? darray->container_layout() : nullptr;
	    bool nested_container = layout && layout->element;
	    bool darray_type_matches = darray && spec &&
		  (nested_container
		    ? (spec->get_type_code() == vpiStructTypespec ||
		       spec->get_type_code() == vpiUnionTypespec) &&
		      width == vvp_packed_container_leaf_width(layout)
		    : width == darray->declared_element_width &&
		      (spec->get_type_code() == vpiEnumTypespec ||
		       spec->get_type_code() == vpiStructTypespec ||
		       spec->get_type_code() == vpiUnionTypespec));
	    if (((!sig && !array && !darray) || missing) && !message_flag) return false;
	    if (spec && spec->get_type_code() == vpiArrayTypespec) {
		  if (darray) {
			const int kind = spec->vpi_get(vpiArrayType);
			if (*cp || missing ||
			    (kind != vpiDynamicArray && kind != vpiQueueArray &&
			     kind != vpiAssocArray) ||
			    kind != darray->declared_array_type()) {
			      yyerror("invalid .vartype metadata");
			      compile_errors += 1;
			      return true;
			}
			darray->array_typespec = spec;
			vpiHandle leaf = spec;
			for (;;) {
			      leaf = unwrap_typespec_alias_(leaf);
			      __vpiArrayTypespec*node =
				    dynamic_cast<__vpiArrayTypespec*>(leaf);
			      if (!node) break;
			      leaf = node->element_handle();
			}
			if (leaf && (leaf->get_type_code() == vpiEnumTypespec ||
				     leaf->get_type_code() == vpiStructTypespec ||
				     leaf->get_type_code() == vpiUnionTypespec)) {
			      if (nested_container) darray->packed_leaf_typespec = leaf;
			      else darray->element_typespec = leaf;
			}
			return true;
		  }
		  unsigned long long product = 0;
		  unsigned dims = 0;
		  if (!array || !array_width_available || *cp ||
		      !array_typespec_dimensions_(spec, &product, &dims) ||
		      product != array->get_size() ||
		      width != static_cast<unsigned>(array->get_word_size())) {
			yyerror("invalid .vartype metadata");
			compile_errors += 1;
			return true;
		  }
		  array->array_typespec = spec;
		  vpiHandle leaf = spec;
		  leaf = unwrap_typespec_alias_(leaf);
		  while (__vpiArrayTypespec*node =
			 dynamic_cast<__vpiArrayTypespec*>(leaf))
			leaf = node->element_handle();
		  if (leaf && (leaf->get_type_code() == vpiTimeTypespec ||
			       leaf->get_type_code() == vpiEnumTypespec ||
			       leaf->get_type_code() == vpiStructTypespec ||
			       leaf->get_type_code() == vpiUnionTypespec ||
			       leaf->vpi_get_str(vpiName) != 0))
			array->typespec = leaf;
		  return true;
	    }
	    if ((!sig && !array && !darray) || !spec || *cp ||
	        !(signal_width_matches || packed_aggregate_width_matches ||
	          (array_width_available &&
	           width == static_cast<unsigned>(array->get_word_size())) ||
	          darray_type_matches)) {
		  yyerror("invalid .vartype metadata");
		  compile_errors += 1;
		  return true;
	    }
	    if (sig) {
		  sig->typespec = spec;
		  bool packed_array_aggregate = spec &&
		        spec->get_type_code() == vpiPackedArrayTypespec &&
		        leaf_aggregate && leaf_width > 0;
		  if (packed_aggregate_width_matches) {
			sig->packed_base_width = width;
			vpip_trim_packed_base_dimension(sig);
		  } else if (packed_array_aggregate &&
			     !sig->declared_packed_ranges.empty() &&
			     (int)(labs(static_cast<long>(
				   sig->declared_packed_ranges.back().left) -
				   sig->declared_packed_ranges.back().right) + 1)
			     == leaf_width) {
			sig->packed_base_width = leaf_width;
			vpip_trim_packed_base_dimension(sig);
		  }
		  vpip_trim_packed_base_dimension(sig);
	    } else if (array) array->typespec = spec;
	    else if (nested_container) darray->packed_leaf_typespec = spec;
	    else darray->element_typespec = spec;
	    return true;
      }

    private:
      char*text_;
};

vpiHandle vpip_parse_vartype_text(const char* text, unsigned* width,
						 bool* missing)
{
      const char* cp = text;
      *width = 0;
      *missing = false;
      vpiHandle spec = parse_vartype(cp, *width, *missing);
      if (!spec || *cp) return 0;
      return spec;
}

void compile_vartype(char*label, char*text)
{
      resolv_submit(new vartype_resolv_t(label, text));
}

class packed_vartype_resolv_t : public resolv_list_s {
    public:
      packed_vartype_resolv_t(char*label, char*text)
      : resolv_list_s(label), text_(text) { }
      ~packed_vartype_resolv_t() override { delete[] text_; }

      bool resolve(bool message_flag) override
      {
	    const char*cp = text_;
	    unsigned width = 0;
	    bool missing = false;
	    vpiHandle spec = parse_vartype(cp, width, missing);
	    if (missing && !message_flag) return false;
	    if (spec && !*cp && !vvp_lookup_handle(label())) {
		  compile_vpi_symbol(label(), spec);
	    } else {
		  yyerror("invalid .vartype/packed metadata");
		  compile_errors += 1;
	    }
	    return true;
      }

    private:
      char*text_;
};

void compile_packed_vartype(char*label, char*text)
{
      resolv_submit(new packed_vartype_resolv_t(label, text));
}

class interconnect_vartype_resolv_t : public resolv_list_s {
    public:
      interconnect_vartype_resolv_t(char*label, uint64_t bit, char*text)
      : resolv_list_s(label), bit_(bit), text_(text) { }
      ~interconnect_vartype_resolv_t() override { delete[] text_; }

      bool resolve(bool message_flag) override
      {
	    __vpiSignal*sig = dynamic_cast<__vpiSignal*>(
		  vvp_lookup_handle(label()));
	    if (!sig && !message_flag) return false;
	    if (sig && !sig->is_interconnect && !message_flag) return false;
	    const char*cp = text_;
	    unsigned width = 0;
	    bool missing = false;
	    vpiHandle spec = sig ? parse_vartype(cp, width, missing) : 0;
	    if (spec && *cp == 0 && !missing) {
		  if (sig->interconnect_packed_rank) {
			if (width == 1 && bit_ < sig->width()) {
			      sig->interconnect_leaf_types[(unsigned)bit_] = spec;
			      return true;
			}
		  } else if (width == sig->width() && bit_ == 0) {
			sig->typespec = spec;
			return true;
		  }
	    }
	    if (missing && !message_flag) return false;
	    yyerror("invalid .interconnect_vartype metadata");
	    compile_errors += 1;
	    return true;
      }

    private:
      uint64_t bit_;
      char*text_;
};

void compile_interconnect_vartype(char*label, uint64_t bit, char*text)
{
      resolv_submit(new interconnect_vartype_resolv_t(label, bit, text));
}

class property_vartype_resolv_t : public resolv_list_s {
    public:
      property_vartype_resolv_t(char*label, uint64_t idx, char*text)
      : resolv_list_s(label), idx_(idx), text_(text) { }
      ~property_vartype_resolv_t() override { delete[] text_; }

      bool resolve(bool message_flag) override
      {
	    vpiHandle handle = vvp_lookup_handle(label());
	    if (!handle && !message_flag) return false;
	    auto*defn = dynamic_cast<class_type*>(handle);
	    if (defn && idx_ < defn->property_count()) {
		  const char*cp = text_;
		  unsigned width = 0;
		  bool missing = false;
		  vpiHandle spec = parse_vartype(cp, width, missing);
		  if (missing && !message_flag) return false;
		  const auto*layout = defn->property_container_layout(idx_);
		  const int kind = spec ? spec->get_type_code() : 0;
		  if (spec && !*cp && (kind == vpiStructTypespec
		      || (layout && layout->kind == VVP_CONTAINER_ASSOC
			  && (kind == vpiEnumTypespec || kind == vpiUnionTypespec)))
		      && width == defn->property_typespec_width(idx_)
		      && !defn->property_typespec(idx_)) {
			defn->set_property_typespec(idx_, spec);
			return true;
		  }
	    }
	    yyerror("invalid .vartype property metadata");
	    compile_errors += 1;
	    return true;
      }

    private:
      uint64_t idx_;
      char*text_;
};

void compile_property_vartype(char*label, uint64_t idx, char*text)
{
      resolv_submit(new property_vartype_resolv_t(label, idx, text));
}

class typeparam_resolv_t : public resolv_list_s {
    public:
      typeparam_resolv_t(char*label, const char*name, char*text, bool local,
                         long file_idx, long lineno)
      : resolv_list_s(label), name_(strdup(name)), text_(text), local_(local),
        file_idx_(file_idx), lineno_(lineno), scope_(vpip_peek_current_scope()) { }
      ~typeparam_resolv_t() override { free(name_); delete[] text_; }
      bool resolve(bool message_flag) override
      {
            const char*cp = text_;
            unsigned width = 0;
            bool missing = false;
            vpiHandle typespec = parse_vartype(cp, width, missing);
            if (missing && !message_flag) return false;
            if (!typespec || *cp) {
                  yyerror("invalid .param/type metadata");
                  compile_errors += 1;
                  return true;
            }
            vpiHandle param = new __vpiTypeParameter(scope_, name_, local_,
                  file_idx_, lineno_, typespec);
            compile_vpi_symbol(label(), param);
            vpip_attach_to_scope(scope_, param);
            return true;
      }
    private:
      char* name_;
      char* text_;
      bool local_;
      unsigned file_idx_;
      unsigned lineno_;
      __vpiScope* scope_;
};

void compile_type_param(char*label, const char*name, char*type,
                        bool local_flag, long file_idx, long lineno)
{
      resolv_submit(new typeparam_resolv_t(label, name, type, local_flag,
                                           file_idx, lineno));
      free(const_cast<char*>(name));
}
