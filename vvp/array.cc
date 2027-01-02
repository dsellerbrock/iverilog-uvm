/*
 * Copyright (c) 2007-2026 Stephen Williams (steve@icarus.com)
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

# include  "array_common.h"
# include  "array.h"
# include  "symbols.h"
# include  "schedule.h"
# include  "vpi_priv.h"
# include  "vvp_net_sig.h"
# include  "vvp_darray.h"
# include  "vvp_assoc.h"
# include  "vthread.h"
# include  "vvp_cobject.h"
# include  "class_type.h"
# include  "config.h"
#ifdef CHECK_WITH_VALGRIND
#include  "vvp_cleanup.h"
#endif
# include  <algorithm>
# include  <cstdlib>
# include  <cstring>
# include  <climits>
# include  <iostream>
# include  "compile.h"
# include  <cassert>
# include  "ivl_alloc.h"

using namespace std;

extern bool vvp_object_value_equal(const vvp_object_t&left,
                                   const vvp_object_t&right);
extern bool bits_equal(double a, double b);

unsigned long count_net_arrays = 0;
unsigned long count_net_array_words = 0;
unsigned long count_var_arrays = 0;
unsigned long count_var_array_words = 0;
unsigned long count_real_arrays = 0;
unsigned long count_real_array_words = 0;

static symbol_map_s<struct __vpiArray>* array_table =0;

static bool object_matches_container_layout_(
      const vvp_object_t&value, const vvp_container_layout_t&layout)
{
      if (!layout || value.test_nil())
	    return false;

      switch (layout->kind) {
      case VVP_CONTAINER_QUEUE:
	    return value.peek<vvp_queue>() != 0;
      case VVP_CONTAINER_DARRAY:
	    return value.peek<vvp_darray>() != 0
		  && value.peek<vvp_queue>() == 0;
      case VVP_CONTAINER_ASSOC:
	    return value.peek<vvp_assoc_base>() != 0;
      case VVP_CONTAINER_FIXED:
	    return false;
      }
      return false;
}

class vvp_fun_arrayport;
static void array_attach_port(vvp_array_t, vvp_fun_arrayport*, bool);

/* A fixed unpacked array whose effective lifetime is automatic needs a fresh
 * value container in every activation context. Four-state arrays already use
 * vvp_vector4array_aa; this adapter gives the darray-backed fixed-array kinds
 * (2-state atoms, real, string and object) the same context ownership while
 * preserving their existing element representation and virtual interface. */
class vvp_fixed_darray_aa : public vvp_darray, public automatic_hooks_s {
    public:
      explicit vvp_fixed_darray_aa(vvp_darray*prototype)
      : prototype_(prototype), context_scope_(vpip_peek_context_scope())
      {
            assert(prototype_);
            context_idx_ = vpip_add_item_to_context(this, context_scope_);
      }

      ~vvp_fixed_darray_aa() override { delete prototype_; }

      void alloc_instance(vvp_context_t context) override
      {
            vvp_set_context_item(context, context_idx_,
                                 prototype_->duplicate());
            sample_toggle_all_();
      }

      void reset_instance(vvp_context_t context) override
      {
            vvp_darray*old = static_cast<vvp_darray*>(
                  vvp_get_context_item(context, context_idx_));
            delete old;
            vvp_set_context_item(context, context_idx_,
                                 prototype_->duplicate());
            sample_toggle_all_();
      }

#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override
      {
            delete static_cast<vvp_darray*>(
                  vvp_get_context_item(context, context_idx_));
      }
#endif

      size_t get_size() const override { return prototype_->get_size(); }
      unsigned vec4_word_width() const override
      { return prototype_->vec4_word_width(); }
      __vpiScope*context_scope() const { return context_scope_; }
      void set_toggle_point(vvp_toggle_point*point)
      {
            toggle_point_ = point;
            toggle_width_ = prototype_->vec4_word_width();
      }

      void clear() override
      {
            if (vvp_darray*dst = write_instance_()) dst->clear();
      }

      void set_word(unsigned adr, const vvp_vector4_t&value) override
      {
            if (vvp_darray*dst = write_instance_()) dst->set_word(adr, value);
            if (toggle_point_ && toggle_width_)
                  toggle_point_->sample_word(adr * toggle_width_, value);
      }
      void get_word(unsigned adr, vvp_vector4_t&value) override
      {
            read_instance_()->get_word(adr, value);
      }
      void set_word(unsigned adr, double value) override
      {
            if (vvp_darray*dst = write_instance_()) dst->set_word(adr, value);
      }
      void get_word(unsigned adr, double&value) override
      {
            read_instance_()->get_word(adr, value);
      }
      void set_word(unsigned adr, const std::string&value) override
      {
            if (vvp_darray*dst = write_instance_()) dst->set_word(adr, value);
      }
      void get_word(unsigned adr, std::string&value) override
      {
            read_instance_()->get_word(adr, value);
      }
      void set_word(unsigned adr, const vvp_object_t&value) override
      {
            if (vvp_darray*dst = write_instance_()) dst->set_word(adr, value);
      }
      void get_word(unsigned adr, vvp_object_t&value) override
      {
            read_instance_()->get_word(adr, value);
      }

      void shallow_copy(const vvp_object*obj) override
      {
            vvp_darray*dst = write_instance_();
            if (!dst) return;
            const vvp_fixed_darray_aa*src_aa =
                  dynamic_cast<const vvp_fixed_darray_aa*>(obj);
            dst->shallow_copy(src_aa ? src_aa->read_instance_() : obj);
      }

      vvp_object*duplicate() const override
      { return read_instance_()->duplicate(); }

      vvp_vector4_t get_bitstream(bool as_vec4) override
      { return read_instance_()->get_bitstream(as_vec4); }

      void*dpi_raw_data() override
      {
            vvp_darray*use = write_instance_();
            return use ? use->dpi_raw_data() : 0;
      }
      unsigned dpi_elem_bytes() const override
      { return prototype_->dpi_elem_bytes(); }
      bool dpi_elem_is_real() const override
      { return prototype_->dpi_elem_is_real(); }

    private:
      vvp_darray*write_instance_() const
      {
            return static_cast<vvp_darray*>(
                  vthread_get_wt_context_item_scoped(context_idx_,
                                                     context_scope_));
      }

      vvp_darray*read_instance_() const
      {
            vvp_darray*use = static_cast<vvp_darray*>(
                  vthread_get_rd_context_item_scoped(context_idx_,
                                                     context_scope_));
            return use ? use : prototype_;
      }

      void sample_toggle_all_() const
      {
            if (!toggle_point_ || !toggle_width_) return;
            for (unsigned adr = 0; adr < prototype_->get_size(); adr += 1) {
                  vvp_vector4_t value;
                  prototype_->get_word(adr, value);
                  toggle_point_->sample_word(adr * toggle_width_, value);
            }
      }

      vvp_darray*prototype_;
      __vpiScope*context_scope_;
      unsigned context_idx_;
      vvp_toggle_point*toggle_point_ = nullptr;
      unsigned toggle_width_ = 0;
};

vvp_array_t array_find(const char*label)
{
      if (array_table == 0)
	    return 0;

      vvp_array_t v = array_table->sym_get_value(label);
      return v;
}

struct __vpiArrayVthrA : public __vpiHandle {
      int get_type_code(void) const override { return vpiMemoryWord; }
      int vpi_get(int code) override;
      vpiHandle vpi_iterate(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;

      struct __vpiArray*array;
	// If this is set, then use it to get the index value.
      vpiHandle address_handle;
	// If wid==0, then address is the address into the array.
      unsigned address;

      unsigned get_address() const
      {
	    if (address_handle) {
		  s_vpi_value vp;
		    /* Check to see if the value is defined. */
		  vp.format = vpiVectorVal;
		  address_handle->vpi_get_value(&vp);
		  int words = (address_handle->vpi_get(vpiSize)-1)/32 + 1;
		  for(int idx = 0; idx < words; idx += 1) {
			  /* Return UINT_MAX to indicate an X base. */
			if (vp.value.vector[idx].bval != 0) return UINT_MAX;
		  }
		    /* Preserve the full selector identity until it has been
		     * range-checked. Converting a defined wide selector through
		     * vpiIntVal first aliases bit 32 and above onto word zero. */
		  for (int idx = 1; idx < words; idx += 1)
			if (vp.value.vector[idx].aval != 0) return UINT_MAX;
		    /* Retain vpiIntVal's existing signed/short-width conversion for
		     * the low word after proving that narrowing cannot discard bits. */
		  vp.format = vpiIntVal;
		  address_handle->vpi_get_value(&vp);
		  return vp.value.integer;
	    }

	    return address;
      }
};


struct __vpiArrayVthrAPV : public __vpiHandle {
      int get_type_code(void) const override { return vpiPartSelect; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_handle(int code) override;

      struct __vpiArray*array;
      unsigned word_sel;
      unsigned part_bit;
      unsigned part_wid;
      vpiHandle typespec = nullptr;
};

vpiHandle __vpiArrayWord::as_word_t::vpi_index(int idx)
{
      return vpip_array_word_packed_index(this, idx);
}

/* A word's packed dimensions: its declared packed_ranges, or its single
   range (#3394: a var bit of an array word, 37.17 details 12, 13). */
static vector<__vpiSignal::packed_range_t> word_ranges_(__vpiArray*array)
{
      if (!array->packed_ranges.empty()) return array->packed_ranges;
      __vpiSignal::packed_range_t range;
      range.left = array->msb.get_value();
      range.right = array->lsb.get_value();
      return vector<__vpiSignal::packed_range_t>(1, range);
}

static bool packed_index_slice_(
      const vector<__vpiSignal::packed_range_t>&ranges, unsigned depth,
      int index, unsigned&ordinal, unsigned&remaining)
{
      if (depth >= ranges.size()) return false;
      const __vpiSignal::packed_range_t&range = ranges[depth];
      if (range.left >= range.right) {
            if (index > range.left || index < range.right) return false;
            ordinal = static_cast<unsigned>(index - range.right);
      } else {
            if (index < range.left || index > range.right) return false;
            ordinal = static_cast<unsigned>(range.right - index);
      }
      remaining = 1;
      for (size_t dim = depth + 1; dim < ranges.size(); dim += 1) {
            const __vpiSignal::packed_range_t&next = ranges[dim];
            int64_t left = next.left;
            int64_t right = next.right;
            uint64_t count = static_cast<uint64_t>(
                  left >= right ? left - right : right - left) + 1;
            assert(count <= UINT_MAX && remaining <= UINT_MAX / count);
            remaining *= static_cast<unsigned>(count);
      }
      return true;
}

static vpiHandle array_packed_index_(__vpiArray*array, vpiHandle parent,
                                     unsigned word, unsigned base,
                                     unsigned depth,
                                     const vector<int>&prefix, int idx)
{
      unsigned ordinal = 0, remaining = 0;
      if (!packed_index_slice_(word_ranges_(array), depth, idx,
                               ordinal, remaining)) return 0;
      vector<int>indices = prefix;
      indices.push_back(idx);
      string key = to_string(word);
      for (int item : indices) key += ":" + to_string(item);
      auto found = array->packed_views.find(key);
      if (found != array->packed_views.end()) return found->second;

      __vpiArrayPackedView*view = new __vpiArrayPackedView;
      view->array = array;
      view->packed_parent = parent;
      view->word = word;
      view->base = base + ordinal * remaining;
      view->width = remaining;
      view->depth = depth + 1;
      view->indices = indices;
      array->packed_views[key] = view;
      return view;
}

static void collect_packed_bits_(__vpiArray*array, vpiHandle parent,
                                 unsigned word, unsigned base, unsigned depth,
                                 const vector<int>&prefix, int idx,
                                 vector<vpiHandle>&out)
{
      vpiHandle handle = array_packed_index_(array, parent, word, base, depth,
                                             prefix, idx);
      if (!handle) return;
      __vpiArrayPackedView*view = dynamic_cast<__vpiArrayPackedView*>(handle);
      const vector<__vpiSignal::packed_range_t>&ranges = word_ranges_(array);
      if (view->depth >= ranges.size()) {
            out.push_back(handle);
            return;
      }
      const __vpiSignal::packed_range_t&range = ranges[view->depth];
      int64_t left = range.left;
      int64_t right = range.right;
      uint64_t count = static_cast<uint64_t>(
            left >= right ? left - right : right - left) + 1;
      int64_t step = left <= right ? 1 : -1;
      for (uint64_t pos = 0; pos < count; pos += 1)
            collect_packed_bits_(array, parent, word, view->base, view->depth,
                                 view->indices,
                                 static_cast<int>(left + step * pos), out);
}

vpiHandle vpip_array_word_bit_iter(vpiHandle ref)
{
      __vpiArrayWord*word = array_var_word_from_handle(ref);
      if (!word) return 0;
      __vpiArray*array = dynamic_cast<__vpiArray*>(word->get_parent());
      if (!array || array->nets) return 0;
      if (array->packed_ranges.empty()) {
            if (!array->vals4
                && !(array->vals
                     && array->value_kind == __vpiArray::ARRAY_VALUE_INTEGRAL))
                  return 0;
            if (array->get_word_size() <= 1) return 0;
      }
      const vector<__vpiSignal::packed_range_t>&ranges = word_ranges_(array);
      if (ranges.empty()) return 0;
      const __vpiSignal::packed_range_t&range = ranges[0];
      int64_t left = range.left;
      int64_t right = range.right;
      uint64_t count = static_cast<uint64_t>(
            left >= right ? left - right : right - left) + 1;
      if (count > UINT_MAX) return 0;
      int64_t step = left <= right ? 1 : -1;
      vector<vpiHandle> handles;
      vector<int>prefix;
      for (uint64_t pos = 0; pos < count; pos += 1)
            collect_packed_bits_(array, ref, word->get_index(), 0, 0,
                                 prefix,
                                 static_cast<int>(left + step * pos), handles);
      if (handles.empty()) return 0;
      vpiHandle*args = (vpiHandle*)malloc(handles.size() * sizeof(vpiHandle));
      std::copy(handles.begin(), handles.end(), args);
      return vpip_make_iterator(handles.size(), args, true);
}

static void unpacked_dim_(const __vpiSignal::packed_range_t&range,
			  int&low, unsigned&size)
{
      low = std::min(range.left, range.right);
      size = (unsigned)((int64_t)std::max(range.left, range.right) - low + 1);
}

void __vpiArray::word_indices(unsigned flat, vector<int>&indices) const
{
      indices.assign(unpacked_ranges.size(), 0);
      for (size_t dim = unpacked_ranges.size(); dim-- > 0; ) {
	    int low; unsigned size;
	    unpacked_dim_(unpacked_ranges[dim], low, size);
	    indices[dim] = low + (int)(flat % size);
	    flat /= size;
      }
}

string __vpiArray::word_index_text(unsigned flat) const
{
      vector<int> indices;
      word_indices(flat, indices);
      string text;
      for (size_t dim = 0; dim < indices.size(); dim += 1) {
	    if (dim) text += "][";
	    text += to_string(indices[dim]);
      }
      return text;
}

int __vpiArray::get_word_vpi_index(unsigned idx) const
{
      if (!is_multidim()) return get_word_declared_index(idx);
      vector<int> indices;
      word_indices(idx, indices);
      return indices.back();
}

vpiHandle __vpiArray::word_handle(unsigned flat)
{
      if (flat >= get_size()) return 0;
      if (nets) return nets[flat];
      if (vals_words == 0) make_vals_words();
      return &(vals_words[flat].as_word);
}

vpiHandle __vpiArray::index_const(int value)
{
      auto found = index_consts.find(value);
      if (found != index_consts.end()) return found->second;
      vpiHandle handle = new __vpiDecConst(value);
      index_consts[value] = handle;
      return handle;
}

void __vpiArray::word_index_handles(unsigned flat, vector<vpiHandle>&out)
{
      vector<int> indices;
      word_indices(flat, indices);
      for (size_t dim = indices.size(); dim-- > 0; )
	    out.push_back(index_const(indices[dim]));
}

vpiHandle vpip_array_dim_index(__vpiArray*array, const vector<int>&prefix,
			       int idx)
{
      const vector<__vpiSignal::packed_range_t>&dims = array->unpacked_ranges;
      size_t depth = prefix.size();
      if (depth >= dims.size()) return 0;
      int low; unsigned size;
      unpacked_dim_(dims[depth], low, size);
      if (idx < low || (int64_t)idx >= (int64_t)low + size) return 0;

      vector<int> indices = prefix;
      indices.push_back(idx);
      unsigned base = 0;
      for (size_t dim = 0; dim < indices.size(); dim += 1) {
	    unpacked_dim_(dims[dim], low, size);
	    base = base * size + (unsigned)(indices[dim] - low);
      }
      unsigned count = 1;
      for (size_t dim = indices.size(); dim < dims.size(); dim += 1) {
	    unpacked_dim_(dims[dim], low, size);
	    count *= size;
      }
      base *= count;
      if (indices.size() == dims.size()) return array->word_handle(base);

      string key;
      for (int item : indices) key += to_string(item) + ",";
      auto found = array->subarrays.find(key);
      if (found != array->subarrays.end()) return found->second;
      __vpiSubArray*sub = new __vpiSubArray;
      sub->array = array;
      sub->indices = indices;
      sub->base = base;
      sub->count = count;
      array->subarrays[key] = sub;
      return sub;
}

int __vpiSubArray::get_type_code(void) const
{
      return array->nets ? vpiNetArray : vpiArrayVar;
}

int __vpiSubArray::vpi_get(int code)
{
      switch (code) {
	  case vpiSize: return (int)count;
	  case vpiArrayMember: return 1;
	  case vpiIndex: return indices.back();
	  default: return array->vpi_get(code);
      }
}

char* __vpiSubArray::vpi_get_str(int code)
{
      if (code != vpiName && code != vpiFullName)
	    return array->vpi_get_str(code);
      string name = array->vpi_get_str(code);
      for (int index : indices) name += "[" + to_string(index) + "]";
      return simple_set_rbuf_str(name.c_str());
}

static vpiHandle array_typespec_at_depth_(__vpiArray*array, unsigned depth)
{
      vpiHandle spec = array ? array->array_typespec : 0;
      for (unsigned idx = 0; spec && idx < depth; idx += 1)
	    spec = spec->vpi_handle(vpiElemTypespec);
      return spec;
}

vpiHandle __vpiSubArray::vpi_handle(int code)
{
      const __vpiSignal::packed_range_t&next =
	    array->unpacked_ranges[indices.size()];
      switch (code) {
	  case vpiTypespec:
	    return array_typespec_at_depth_(array, indices.size());
	    // 37.17 detail 26: the largest containing unpacked array.
	  case vpiParent: return array;
	  case vpiLeftRange: return array->index_const(next.left);
	  case vpiRightRange: return array->index_const(next.right);
	  case vpiIndex: return array->index_const(indices.back());
	  case vpiScope: return array->get_scope();
	  case vpiModule: return vpip_module(array->get_scope());
	  default: return 0;
      }
}

vpiHandle __vpiSubArray::vpi_iterate(int code)
{
      const vector<__vpiSignal::packed_range_t>&dims = array->unpacked_ranges;
      vpiHandle*args = 0;
      unsigned nargs = 0;
      switch (code) {
	  case vpiRange:
	    nargs = dims.size() - indices.size();
	    args = (vpiHandle*)malloc(nargs * sizeof(vpiHandle));
	    for (unsigned idx = 0; idx < nargs; idx += 1)
		  args[idx] = vpip_make_range(dims[indices.size() + idx].left,
					      dims[indices.size() + idx].right);
	    break;
	  case vpiIndex:
	    nargs = indices.size();
	    args = (vpiHandle*)malloc(nargs * sizeof(vpiHandle));
	    for (unsigned idx = 0; idx < nargs; idx += 1)
		  args[idx] = array->index_const(indices[nargs - 1 - idx]);
	    break;
	  case vpiReg:
	  case vpiNet:
	  case vpiMemoryWord:
	  case vpiMember:
	    nargs = count;
	    args = (vpiHandle*)malloc(nargs * sizeof(vpiHandle));
	    for (unsigned idx = 0; idx < nargs; idx += 1)
		  args[idx] = array->word_handle(base + idx);
	    break;
	  default:
	    return 0;
      }
      if (nargs == 0) { free(args); return 0; }
      return vpip_make_iterator(nargs, args, true);
}

vpiHandle __vpiSubArray::vpi_index(int idx)
{
      return vpip_array_dim_index(array, indices, idx);
}

vpiHandle vpip_net_word_index(vpiHandle array, vpiHandle id_index,
			      vector<vpiHandle>*all, string*text)
{
      __vpiArray*arr = dynamic_cast<__vpiArray*>(array);
      if (!arr || !arr->is_multidim()) {
	    if (all) all->push_back(id_index);
	    if (text) {
		  s_vpi_value vp;
		  vp.format = vpiDecStrVal;
		  vpi_get_value(id_index, &vp);
		  *text = vp.value.str;
	    }
	    return id_index;
      }
      s_vpi_value vp;
      vp.format = vpiIntVal;
      vpi_get_value(id_index, &vp);
      unsigned flat = (unsigned)(vp.value.integer - arr->first_addr.get_value());
      vector<vpiHandle> handles;
      arr->word_index_handles(flat, handles);
      if (all) all->insert(all->end(), handles.begin(), handles.end());
      if (text) *text = arr->word_index_text(flat);
      return handles.front();
}

vpiHandle vpip_array_word_packed_index(vpiHandle ref, int idx)
{
      __vpiArrayWord*word = array_var_word_from_handle(ref);
      if (!word) return 0;
      __vpiArray*array = dynamic_cast<__vpiArray*>(word->get_parent());
      if (!array || array->nets) return 0;
      if (array->packed_ranges.empty()) {
            if (!array->vals4
                && !(array->vals
                     && array->value_kind == __vpiArray::ARRAY_VALUE_INTEGRAL))
                  return 0;
            /* A variable array whose element has a single packed dimension
               has no packed dimension metadata of its own, so packed_ranges
               is empty. Treat the whole word as one packed dimension
               [width-1:0] so that individual bits (va[3][1]) get handles. */
            int width = array->get_word_size();
            if (width <= 1) return 0;
            __vpiSignal::packed_range_t range;
            range.left = width - 1;
            range.right = 0;
            array->packed_ranges.push_back(range);
      }
      vector<int>prefix;
      return array_packed_index_(array, ref, word->get_index(), 0, 0,
                                 prefix, idx);
}

int __vpiArrayPackedView::get_type_code(void) const
{
      if (depth == word_ranges_(array).size()) return vpiRegBit;
      return array->value_kind == __vpiArray::ARRAY_VALUE_INTEGRAL
            ? vpiBitVar : vpiReg;
}

int __vpiArrayPackedView::vpi_get(int code)
{
      switch (code) {
          case vpiSize: return static_cast<int>(width);
          case vpiSigned: return 0;
          case vpiScalar: return width == 1;
          case vpiVector: return width != 1;
          case vpiConstantSelect: return 1;
          case vpiAutomatic: return array->automatic_storage ? 1 : 0;
          case vpiIndex: return indices.empty() ? vpiUndefined : indices.back();
          case vpiLeftRange:
          case vpiRightRange:
            if (depth < word_ranges_(array).size()) {
                  const auto range = word_ranges_(array)[depth];
                  return code == vpiLeftRange ? range.left : range.right;
            }
            return indices.empty() ? vpiUndefined : indices.back();
          default: return vpiUndefined;
      }
}

char*__vpiArrayPackedView::vpi_get_str(int code)
{
      if (code == vpiFile) return simple_set_rbuf_str(file_names[0]);
      if (code != vpiName && code != vpiFullName) return 0;
      string name = ::vpi_get_str(code, packed_parent);
      for (int index : indices) name += "[" + to_string(index) + "]";
      return simple_set_rbuf_str(name.c_str());
}

void __vpiArrayPackedView::vpi_get_value(p_vpi_value val)
{
      vvp_vector4_t use = array->get_word(word).subvalue(base, width);
      vpip_vec4_get_value(use, width, false, val);
}

vpiHandle __vpiArrayPackedView::vpi_put_value(p_vpi_value val, int flags)
{
      vvp_force_statement_context stmt_context(0);
      if (!array->is_forceable_vec4_array()) return 0;
      if (flags == vpiReleaseFlag) {
            array->release_word(word, base, width);
            vpi_get_value(val);
            return this;
      }
      vvp_vector4_t use = vec4_from_vpi_value(val, width);
      if (flags == vpiForceFlag) array->force_word(word, base, use);
      else array->set_word(word, base, use);
      return this;
}

vpiHandle __vpiArrayPackedView::vpi_handle(int code)
{
      switch (code) {
          case vpiParent: return packed_parent;
          case vpiScope: return array->get_scope();
          case vpiModule: return vpip_module(array->get_scope());
          case vpiArray: return array;
          default: return 0;
      }
}

/* Indexes from the bit outward: the packed ones, then the word's
   (IEEE 1800-2023 37.17 detail 13). */
vpiHandle __vpiArrayPackedView::vpi_iterate(int code)
{
      if (code == vpiBit) {
            const vector<__vpiSignal::packed_range_t>&ranges =
                  word_ranges_(array);
            if (depth >= ranges.size()) return 0;
            const __vpiSignal::packed_range_t&range = ranges[depth];
            int64_t left = range.left;
            int64_t right = range.right;
            uint64_t count = static_cast<uint64_t>(
                  left >= right ? left - right : right - left) + 1;
            if (count > UINT_MAX) return 0;
            int64_t step = left <= right ? 1 : -1;
            vector<vpiHandle> handles;
            for (uint64_t pos = 0; pos < count; pos += 1)
                  collect_packed_bits_(array, packed_parent, word, base, depth,
                                       indices,
                                       static_cast<int>(left + step * pos),
                                       handles);
            if (handles.empty()) return 0;
            vpiHandle*args = (vpiHandle*)malloc(handles.size()
						* sizeof(vpiHandle));
            std::copy(handles.begin(), handles.end(), args);
            return vpip_make_iterator(handles.size(), args, true);
      }
      if (code != vpiIndex) return 0;
      vector<vpiHandle> handles;
      for (size_t idx = indices.size(); idx-- > 0; )
	    handles.push_back(array->index_const(indices[idx]));
      vpiHandle iter = packed_parent->vpi_iterate(vpiIndex), index;
      while (iter && (index = vpi_scan(iter))) handles.push_back(index);
      vpiHandle*args = (vpiHandle*)malloc(handles.size() * sizeof(vpiHandle));
      std::copy(handles.begin(), handles.end(), args);
      return vpip_make_iterator(handles.size(), args, true);
}

vpiHandle __vpiArrayPackedView::vpi_index(int idx)
{
      return array_packed_index_(array, packed_parent, word, base, depth,
                                 indices, idx);
}

/* A packed struct or union member of a fixed-array word. Like
   __vpiArrayPackedView it is a bit view of one word, but it carries the
   member's name, direction and declared type so VPI member iteration and
   lookup can descend through an unpacked array element. */
class __vpiArrayWordMemberView : public __vpiHandle {
    public:
      int get_type_code(void) const override { return type_code_; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;

      __vpiArrayBase*array_ = nullptr;
      vpiHandle array_handle_ = nullptr;
      vpiHandle parent_ = nullptr;
      unsigned word_ = 0;
      unsigned base_ = 0;
      unsigned width_ = 0;
      int type_code_ = vpiReg;
      int left_ = 0;
      int right_ = 0;
      int signed_ = 0;
      vpiHandle typespec_ = nullptr;
      string name_;
      __vpiDecConst left_const_, right_const_;
};

int __vpiArrayWordMemberView::vpi_get(int code)
{
      switch (code) {
	  case vpiSize: return (int)width_;
	  case vpiSigned: return signed_;
	  case vpiScalar: return width_ == 1;
	  case vpiVector: return width_ != 1;
	  case vpiLeftRange: return left_;
	  case vpiRightRange: return right_;
	  case vpiConstantSelect: return 1;
	  case vpiAutomatic: return array_->word_is_automatic() ? 1 : 0;
	  case vpiStructUnionMember: return 1;
	  case vpiIndex: return array_->get_word_vpi_index(word_);
	  case vpiLineNo: return 0;
	  default: return 0;
      }
}

char* __vpiArrayWordMemberView::vpi_get_str(int code)
{
      if (code == vpiFile) return simple_set_rbuf_str(file_names[0]);
      if (code == vpiName) return simple_set_rbuf_str(name_.c_str());
      if (code != vpiFullName) return 0;
      const char*base_name = parent_ ? ::vpi_get_str(vpiFullName, parent_) : 0;
      string full = base_name ? base_name : "";
      if (!full.empty()) full += ".";
      full += name_;
      return simple_set_rbuf_str(full.c_str());
}

void __vpiArrayWordMemberView::vpi_get_value(p_vpi_value val)
{
      vvp_vector4_t use;
      if (!array_->word_get_slice(word_, base_, width_, use)) {
	    val->format = vpiSuppressVal;
	    return;
      }
      vpip_vec4_get_value(use, width_, signed_ != 0, val);
}

vpiHandle __vpiArrayWordMemberView::vpi_put_value(p_vpi_value val, int flags)
{
      vvp_force_statement_context stmt_context(0);
      if ((flags == vpiForceFlag || flags == vpiReleaseFlag)
	  && !array_->word_is_forceable())
	    return 0;
      vvp_vector4_t use = vec4_from_vpi_value(val, width_);
      if (!array_->word_put_slice(word_, base_, width_, use, flags))
	    return 0;
      return this;
}

vpiHandle __vpiArrayWordMemberView::vpi_handle(int code)
{
      switch (code) {
	  case vpiParent: return parent_;
	  case vpiScope: return array_->get_scope();
	  case vpiModule: return vpip_module(array_->get_scope());
	  case vpiArray: return array_handle_;
	  case vpiTypespec: return typespec_;
	  case vpiLeftRange: return &left_const_;
	  case vpiRightRange: return &right_const_;
	  default: return 0;
      }
}

vpiHandle __vpiArrayWordMemberView::vpi_iterate(int code)
{
      if (code == vpiMember) return vpip_array_word_member_iter(this);
      return 0;
}

struct array_word_member_desc_t {
      vpiHandle member;
      unsigned width;
      unsigned offset;
      vpiHandle typespec;
      int type_code;
      string name;
};

vpiHandle __vpiArray::word_typespec() const
{
      vpiHandle spec = array_typespec;
      for (unsigned idx = 0; spec && idx < unpacked_ranges.size();
	   idx += 1)
	    spec = spec->vpi_handle(vpiElemTypespec);
      if (spec) return spec;
      return typespec;
}

bool __vpiArray::word_get_slice(unsigned word, unsigned base, unsigned width,
				vvp_vector4_t&out)
{
      if (word >= get_size()) return false;
      out = get_word(word).subvalue(base, width);
      return true;
}

bool __vpiArray::word_put_slice(unsigned word, unsigned base, unsigned width,
				const vvp_vector4_t&val, int flags)
{
      if (!is_forceable_vec4_array() || word >= get_size()) return false;
      if (flags == vpiReleaseFlag) {
	    release_word(word, base, width);
	    return true;
      }
      if (flags == vpiForceFlag) force_word(word, base, val);
      else set_word(word, base, val);
      return true;
}

static bool array_word_member_layout_(vpiHandle spec, unsigned total_width,
				      vector<array_word_member_desc_t>&out)
{
      out.clear();
      if (!spec) return false;
      int spec_type = spec->get_type_code();
      if (spec_type != vpiStructTypespec && spec_type != vpiUnionTypespec)
	    return false;
      const bool is_union = spec_type == vpiUnionTypespec;
      if (is_union && vpi_get(vpiTagged, spec)) return false;

      vector<vpiHandle> members;
      vpiHandle iter = vpi_iterate(vpiTypespecMember, spec);
      vpiHandle member;
      while (iter && (member = vpi_scan(iter))) members.push_back(member);
      if (members.empty()) return false;

      unsigned payload_width = 0;
      for (vpiHandle m : members) {
	    int wid = vpi_get(vpiSize, m);
	    if (wid <= 0) return false;
	    if (is_union) {
		  if ((unsigned)wid > payload_width) payload_width = (unsigned)wid;
	    } else {
		  if ((unsigned)wid > UINT_MAX - payload_width) return false;
		  payload_width += (unsigned)wid;
	    }
      }
      if (payload_width != total_width) return false;

      unsigned offset = total_width;
      for (vpiHandle m : members) {
	    unsigned wid = (unsigned)vpi_get(vpiSize, m);
	    vpiHandle mtype = vpi_handle(vpiTypespec, m);
	    int mcode = mtype ? mtype->get_type_code() : 0;
	    if (!is_union) offset -= wid;
	    if (mcode == vpiVoidTypespec) continue;
	    array_word_member_desc_t desc;
	    desc.member = m;
	    desc.width = wid;
	    desc.offset = is_union ? 0 : offset;
	    desc.typespec = mtype;
	    desc.type_code = mcode;
	    const char*mname = vpi_get_str(vpiName, m);
	    desc.name = mname ? mname : "";
	    out.push_back(desc);
      }
      return !out.empty();
}

static vpiHandle array_word_member_view_(
      __vpiArrayBase*array, unsigned word, vpiHandle parent, unsigned base,
      const array_word_member_desc_t&desc)
{
      string key = "m:" + to_string(word) + ":" + to_string(base) + ":"
	    + to_string(desc.width) + ":" + desc.name;
      auto found = array->packed_views.find(key);
      if (found != array->packed_views.end()) return found->second;

      __vpiArrayWordMemberView*view = new __vpiArrayWordMemberView;
      view->array_ = array;
      view->array_handle_ = dynamic_cast<vpiHandle>(array);
      view->parent_ = parent;
      view->word_ = word;
      view->base_ = base;
      view->width_ = desc.width;
      view->type_code_ = array->word_is_net() ? vpiNet
	    : (desc.type_code == vpiBitTypespec ? vpiBitVar : vpiReg);
      view->typespec_ = desc.typespec;
      view->name_ = desc.name;
      int left = (int)desc.width - 1, right = 0;
      int signed_flag = 0;
      if (desc.type_code == vpiLogicTypespec
	  || desc.type_code == vpiBitTypespec) {
	    if (desc.typespec) {
		  left = vpi_get(vpiLeftRange, desc.typespec);
		  right = vpi_get(vpiRightRange, desc.typespec);
		  signed_flag = vpi_get(vpiSigned, desc.typespec) != 0;
	    }
      }
      view->left_ = left;
      view->right_ = right;
      view->signed_ = signed_flag;
      view->left_const_.set_value(left);
      view->right_const_.set_value(right);
      array->packed_views[key] = view;
      return view;
}

static bool array_word_member_context_(vpiHandle base,
				       __vpiArrayBase*&array,
				       unsigned&word, unsigned&base_bit,
				       unsigned&width, vpiHandle&spec,
				       vpiHandle&parent)
{
      if (base == 0) return false;
      if (__vpiArrayWord*w = array_var_word_from_handle(base)) {
	    array = dynamic_cast<__vpiArrayBase*>(w->get_parent());
	    if (!array) return false;
	    word = w->get_index();
	    base_bit = 0;
	    width = array->get_word_size();
	    spec = array->word_typespec();
	    parent = base;
	    return true;
      }
      if (__vpiArrayWordMemberView*view =
	    dynamic_cast<__vpiArrayWordMemberView*>(base)) {
	    array = view->array_;
	    word = view->word_;
	    base_bit = view->base_;
	    width = view->width_;
	    spec = view->typespec_;
	    parent = base;
	    return true;
      }
      return false;
}

vpiHandle vpip_array_word_member_iter(vpiHandle base)
{
      __vpiArrayBase*array = 0;
      unsigned word = 0, base_bit = 0, width = 0;
      vpiHandle spec = 0, parent = 0;
      if (!array_word_member_context_(base, array, word, base_bit, width,
				      spec, parent))
	    return 0;
      vector<array_word_member_desc_t> descs;
      if (!array_word_member_layout_(spec, width, descs)) return 0;
      vector<vpiHandle> handles;
      for (const auto&desc : descs)
	    handles.push_back(array_word_member_view_(
		  array, word, parent, base_bit + desc.offset, desc));
      vpiHandle*args = (vpiHandle*)malloc(handles.size() * sizeof(vpiHandle));
      std::copy(handles.begin(), handles.end(), args);
      return vpip_make_iterator(handles.size(), args, true);
}

vpiHandle vpip_array_word_member_by_name(vpiHandle base, const char*name)
{
      if (!name) return 0;
      __vpiArrayBase*array = 0;
      unsigned word = 0, base_bit = 0, width = 0;
      vpiHandle spec = 0, parent = 0;
      if (!array_word_member_context_(base, array, word, base_bit, width,
				      spec, parent))
	    return 0;
      vector<array_word_member_desc_t> descs;
      if (!array_word_member_layout_(spec, width, descs)) return 0;
      for (const auto&desc : descs) {
	    if (desc.name == name)
		  return array_word_member_view_(array, word, parent,
						 base_bit + desc.offset, desc);
      }
      return 0;
}

bool is_net_array(vpiHandle obj)
{
      if (__vpiSubArray*sub = dynamic_cast<__vpiSubArray*>(obj))
	    obj = sub->array;
      struct __vpiArray*rfp = dynamic_cast<__vpiArray*> (obj);
      assert(rfp);

      if (rfp->nets != 0) return true;
      return false;
}

// This function return true if the underlying array words are real.
static bool vpi_array_is_real(const vvp_array_t arr)
{
	// Check to see if this is a variable/register array.
      if (arr->vals4 != 0)  // A bit based variable/register array.
	    return false;

      if (arr->vals && arr->value_kind == __vpiArray::ARRAY_VALUE_REAL)
	    return true;

      if (arr->vals != 0)
	    return false;

	// This must be a net array so look at element 0 to find the type.
      assert(arr->nets != 0);
      assert(arr->get_size() > 0);
      const struct __vpiRealVar*rsig = dynamic_cast<__vpiRealVar*>(arr->nets[0]);
      if (rsig) {
	    return true;
      }

      return false;
}

static bool vpi_array_is_string(const vvp_array_t arr)
{
	// Check to see if this is a variable/register array.
      if (arr->vals4 != 0)  // A bit based variable/register array.
	    return false;

      if (arr->vals && arr->value_kind == __vpiArray::ARRAY_VALUE_STRING)
	    return true;

      return false;
}

static bool vpi_array_is_object(const vvp_array_t arr)
{
      return arr->vals && arr->value_kind == __vpiArray::ARRAY_VALUE_OBJECT;
}

bool __vpiArray::is_forceable_vec4_array() const
{
      if (nets)
	    return false;
      if (vals4)
	    return true;
      if (!vals)
	    return false;
      return !vpi_array_is_real(const_cast<__vpiArray*>(this))
	  && !vpi_array_is_string(const_cast<__vpiArray*>(this))
	  && !vpi_array_is_object(const_cast<__vpiArray*>(this));
}

int __vpiArray::get_word_size() const
{
      unsigned width;

      assert(get_size() > 0);
	/* For a net array we need to get the width from the first element. */
      if (nets) {
	    assert(vals4 == 0 && vals == 0);
	    struct __vpiSignal*vsig = dynamic_cast<__vpiSignal*>(nets[0]);
	    assert(vsig);
	    width = vsig->width();
	/* For a variable array we can get the width from vals_width. */
      } else {
	    assert(vals4 || vals);
	    width = vals_width;
      }

      return width;
}

char*__vpiArray::get_word_str(struct __vpiArrayWord*word, int code)
{
      unsigned index = word->get_index();

      if (code == vpiFile) {  // Not implemented for now!
	    return simple_set_rbuf_str(file_names[0]);
      }

      char sidx [64];
      if (is_multidim())
	    sidx[0] = 0;
      else
	    snprintf(sidx, 63, "%d", (int)index + first_addr.get_value());
      if (aggregate_name) {
	    std::string local = aggregate_name;
	    local += "[";
	    local += is_multidim() ? word_index_text(index) : sidx;
	    local += "]";
	    if (code == vpiName) return simple_set_rbuf_str(local.c_str());
	    const char*base = aggregate_parent
		  ? ::vpi_get_str(vpiFullName, aggregate_parent) : nullptr;
	    std::string full = base ? base : "";
	    if (!full.empty()) full += ".";
	    full += local;
	    return simple_set_rbuf_str(full.c_str());
      }
      if (is_multidim())
	    return generic_get_str(code, get_scope(), name,
				   word_index_text(index).c_str());
      return generic_get_str(code, get_scope(), name, sidx);
}

/* Object-backed struct/class element rendering for %p is provided by the
   shared vvp_format_cobject_p() (see vpi_priv.h), so the static-array element
   path here and the dynamic-array/queue element path (thread object stack)
   render identically. */

void __vpiArray::get_word_value(struct __vpiArrayWord*word, p_vpi_value vp)
{
      unsigned index = word->get_index();

	// An object element (a class handle or an object-backed unpacked
	// struct) cannot be read through the vec4/real/string paths below —
	// doing so reads the object handle as a garbage vector and aborts the
	// decimal formatter. Render it as `'{...}` for %p / string fetches and
	// steer vpiObjTypeVal to that path; numeric fetches return 0.
      if (vpi_array_is_object(this)) {
	    switch (vp->format) {
		case vpiObjTypeVal: {
		  vvp_object_t oval;
		  get_word_obj(index, oval);
		  vp->value.misc = reinterpret_cast<char*>(
			oval.peek<vvp_object>());
		  return;
		}
		case vpiIntVal: {
		  vvp_object_t oval;
		  get_word_obj(index, oval);
		  vp->value.integer = oval.test_nil() ? 0 : 1;
		  return;
		}
		case vpiScalarVal: {
		  vvp_object_t oval;
		  get_word_obj(index, oval);
		  vp->value.scalar = oval.test_nil() ? vpi0 : vpi1;
		  return;
		}
		case vpiBinStrVal:
		case vpiOctStrVal:
		case vpiDecStrVal:
		case vpiHexStrVal:
		case vpiStringVal: {
		      vvp_object_t oval;
		      get_word_obj(index, oval);
		      std::string s = vvp_format_cobject_p(oval, 0, false,
					element_container_layout_.get());
		      char*rbuf = (char*) need_result_buf(s.size()+1, RBUF_VAL);
		      strcpy(rbuf, s.c_str());
		      vp->value.str = rbuf;
		      return;
		}
		default:
		  vp->value.integer = 0;
		  return;
	    }
      }

    // Determine the appropriate format (The Verilog PLI Handbook 5.2.10)
      if(vp->format == vpiObjTypeVal) {
          if(vpi_array_is_real(this))
              vp->format = vpiRealVal;
          else if(vpi_array_is_string(this))
              vp->format = vpiStringVal;
          else
              vp->format = vpiIntVal;
      }

      if (vpi_array_is_real(this)) {
          double d;
          vals->get_word(index, d);
          vpip_real_get_value(d, vp);
          return;
      }

      if(vals4) {
          vpip_vec4_get_value(get_word(index),
                              vals4->width(), signed_flag, vp);
      } else if(vals) {
          switch(vp->format) {
            case vpiBinStrVal:
            case vpiOctStrVal:
            case vpiDecStrVal:
            case vpiHexStrVal:
            case vpiScalarVal:
            case vpiIntVal:
            case vpiVectorVal:
            {
                vvp_vector4_t v = get_word(index);
                vpip_vec4_get_value(v, vals_width, signed_flag, vp);
            }
            break;

            case vpiRealVal:
            {
                double d;
                vals->get_word(index, d);
                vpip_real_get_value(d, vp);
            }
            break;

            case vpiStringVal:
            {
                string s;
                vals->get_word(index, s);
                vpip_string_get_value(s, vp);
            }
            break;

            default:
                fprintf(stderr, "vpi sorry: format is not implemented\n");
                assert(false);
          }
      }
}

void __vpiArray::put_word_value(struct __vpiArrayWord*word, p_vpi_value vp, int flags)
{
      unsigned index = word->get_index();
	if (vpi_array_is_real(this)) {
	      if (vpip_real_put_format_ok(vp))
		    set_word(index, real_from_vpi_value(vp));
	      return;
	}
	if (vpi_array_is_string(this)) {
	      if (vp->format != vpiStringVal || !vp->value.str) {
		    fprintf(stderr, "vpi error: fixed string-array word requires "
			    "vpiStringVal.\n");
		    return;
	      }
	      set_word(index, std::string(vp->value.str));
	      return;
	}
	if (vpi_array_is_object(this)) {
	      vvp_object_t object;
	      if (vp->format == vpiObjTypeVal) {
		    vvp_object*raw = reinterpret_cast<vvp_object*>(vp->value.misc);
		    if (raw && !vvp_object::pointer_is_live(raw)) {
			  fprintf(stderr, "vpi error: fixed object-array word put "
				  "rejected an invalid VVP object pointer.\n");
			  return;
		    }
		    object = raw;
	      } else if (vp->format == vpiIntVal && vp->value.integer == 0) {
		    object.reset();
	      } else {
		    fprintf(stderr, "vpi error: fixed object-array word put "
			    "requires vpiObjTypeVal or integer 0 (null).\n");
		    return;
	      }
	      set_word(index, object);
	      return;
	}
      vvp_vector4_t val = vec4_from_vpi_value(vp, vals_width);
	/* IEEE 1800-2017/2023 10.6.2: vpi_put_value(vpiForceFlag) holds a
	   single variable element until it is released. An unpacked-array
	   word is a singular variable, so route force and release through the
	   same overlay that the packed-view and scalar-signal paths use. A
	   plain deposit still writes storage directly. */
      if (is_forceable_vec4_array()
	  && (flags == vpiForceFlag || flags == vpiReleaseFlag)) {
	    if (flags == vpiForceFlag)
		  force_word(index, 0, val);
	    else
		  release_word(index, 0, vals_width);
	    return;
      }
      set_word(index, 0, val);
}

vpiHandle __vpiArray::vpi_iterate(int code)
{
      if (vpiHandle conn = vpip_conn_iterate(code, this)) return conn;
      if (code == vpiElement && is_interconnect_) {
	    if (unpacked_ranges.empty()) return 0;
	    const __vpiSignal::packed_range_t&range = unpacked_ranges.front();
	    int64_t left = range.left;
	    int64_t right = range.right;
	    uint64_t count = static_cast<uint64_t>(
		  left >= right ? left - right : right - left) + 1;
	    if (count > UINT_MAX) return 0;
	    vpiHandle*args = new vpiHandle[static_cast<size_t>(count)];
	    int64_t step = left <= right ? 1 : -1;
	    for (uint64_t idx = 0; idx < count; idx += 1)
		  args[idx] = interconnect_index(this, 0, 0, get_size(),
						 static_cast<int>(left + step * idx));
	    return vpip_make_iterator(static_cast<unsigned>(count), args, true);
      }
      if (code == vpiRange) {
	    unsigned count = unpacked_ranges.empty() ? 1 : unpacked_ranges.size();
	    vpiHandle*args = new vpiHandle[count];
	    for (unsigned idx = 0; idx < count; idx += 1) {
		  int left, right;
		  if (unpacked_ranges.empty()) {
			left = swap_addr ? last_addr.get_value() : first_addr.get_value();
			right = swap_addr ? first_addr.get_value() : last_addr.get_value();
		  } else {
			left = unpacked_ranges[idx].left;
			right = unpacked_ranges[idx].right;
		  }
		  args[idx] = vpip_make_range(left, right);
	    }
	    return vpip_make_iterator(count, args, true);
      }
      return vpi_array_base_iterate(code);
}

vpiHandle __vpiArray::get_iter_index(struct __vpiArrayIterator*, int idx)
{
      assert(nets || vals4 || vals);
      return word_handle(idx);
}

int __vpiArray::vpi_get(int code)
{
      switch (code) {
	  case vpiLineNo:
	    return 0; // Not implemented for now!

	  case vpiSize:
	    if (is_interconnect_) return unpacked_ranges.front().width();
	    return get_size();

	  case vpiNetType:
	    /* IEEE 1800-2017/2023 37.16: a net array reports its declared kind; an
	     ordinary net array of undeclared kind reports vpiWire. A variable
	     array is not a net and keeps reporting vpiUndefined. */
	    if (is_interconnect_) return vpiInterconnect;
	    return nets ? declared_net_type : 0;

	  case vpiStructUnionMember:
	    return aggregate_parent ? 1 : 0;

	  case vpiArrayType:
	    return vpiStaticArray;

	  case vpiChargeStrength:
	    return charge_strength;

	  case vpiAutomatic:
	    return automatic_storage ? 1 : 0;

	  case vpiConstantSelect:
	    return automatic_storage ? 0 : 1;

	  default:
	    return 0;
      }
}

char* __vpiArray::vpi_get_str(int code)
{
      if (code == vpiFile) {  // Not implemented for now!
            return simple_set_rbuf_str(file_names[0]);
      }

      if (aggregate_name && aggregate_parent
	  && (code == vpiName || code == vpiFullName)) {
	    if (code == vpiName)
		  return simple_set_rbuf_str(aggregate_name);
	    const char*base = ::vpi_get_str(vpiFullName, aggregate_parent);
	    std::string full = base ? base : "";
	    if (!full.empty()) full += ".";
	    full += aggregate_name;
	    return simple_set_rbuf_str(full.c_str());
      }

      return generic_get_str(code, scope, name, NULL);
}

vpiHandle __vpiArray::vpi_handle(int code)
{
      if (is_multidim() && (code == vpiLeftRange || code == vpiRightRange))
	    return index_const(code == vpiLeftRange ? unpacked_ranges[0].left
						    : unpacked_ranges[0].right);
      switch (code) {
	  case vpiParent:
	    if (aggregate_parent) return aggregate_parent;
	    return 0;

          case vpiTypespec:
            return array_typespec;

          case vpiLeftRange:
            if (is_interconnect_) return &interconnect_left_;
            if (swap_addr) return &last_addr;
            else return &first_addr;

          case vpiRightRange:
            if (is_interconnect_) return &interconnect_right_;
            if (swap_addr) return &first_addr;
            else return &last_addr;

	  case vpiScope:
	    return scope;

	  case vpiModule:
	    return vpip_module(scope);
      }

      return 0;
}

/* An unpacked prefix describes one declaration axis and a contiguous
   span of canonical words. The root owns the storage and caches views. */
class interconnect_array_view : public __vpiHandle {
    public:
      interconnect_array_view(__vpiArray&root, vpiHandle parent, int index,
                              unsigned depth, unsigned base, unsigned count)
      : root_(root), parent_(parent), index_(index), depth_(depth),
        base_(base), count_(count), left_(root.unpacked_ranges[depth].left),
        right_(root.unpacked_ranges[depth].right),
        name_(std::string(parent->vpi_get_str(vpiName)) +
              "[" + std::to_string(index) + "]")
      { }

      int get_type_code() const override { return vpiInterconnectArray; }
      int interconnect_vpi_type() const override { return vpiInterconnectArray; }

      int vpi_get(int code) override
      {
            switch (code) {
                case vpiSize: return root_.unpacked_ranges[depth_].width();
                case vpiIndex: return index_.get_value();
                case vpiArray:
                case vpiArrayMember: return 1;
                default: return root_.vpi_get(code);
            }
      }

      char* vpi_get_str(int code) override
      {
            if (code != vpiName && code != vpiFullName) return nullptr;
            return generic_get_str(code, root_.get_scope(), name_.c_str(), nullptr);
      }

      vpiHandle vpi_handle(int code) override
      {
            switch (code) {
                case vpiParent: return parent_;
                case vpiIndex: return &index_;
                case vpiLeftRange: return &left_;
                case vpiRightRange: return &right_;
                default: return root_.vpi_handle(code);
            }
      }

      vpiHandle vpi_iterate(int code) override
      {
            if (code == vpiIndex) return vpip_iterate_interconnect_indices(this);
            if (code == vpiElement) {
                  int64_t left = left_.get_value();
                  int64_t right = right_.get_value();
                  uint64_t count = static_cast<uint64_t>(
                        left >= right ? left - right : right - left) + 1;
                  if (count > UINT_MAX) return nullptr;
                  vpiHandle*args = new vpiHandle[static_cast<size_t>(count)];
                  int64_t step = left <= right ? 1 : -1;
                  for (uint64_t idx = 0; idx < count; idx += 1)
                        args[idx] = root_.interconnect_index(this, depth_,
                                    base_, count_, static_cast<int>(left + step * idx));
                  return vpip_make_iterator(static_cast<unsigned>(count), args, true);
            }
            return nullptr;
      }

      vpiHandle vpi_index(int index) override
      { return root_.interconnect_index(this, depth_, base_, count_, index); }

    private:
      __vpiArray&root_;
      vpiHandle parent_;
      __vpiDecConst index_;
      unsigned depth_, base_, count_;
      __vpiDecConst left_, right_;
      const std::string name_;
};

vpiHandle vpip_iterate_interconnect_indices(vpiHandle obj)
{
      std::vector<vpiHandle> indices;
      // Each parent removes one selected axis.
      while (obj) {
            vpiHandle index = obj->vpi_handle(vpiIndex);
            if (!index) break;
            indices.push_back(index);
            obj = obj->vpi_handle(vpiParent);
      }
      if (indices.empty()) return nullptr;
      auto*args = static_cast<vpiHandle*>(malloc(indices.size() * sizeof(vpiHandle)));
      std::copy(indices.begin(), indices.end(), args);
      return vpip_make_iterator(indices.size(), args, true);
}

bool __vpiArray::mark_interconnect()
{
      if (!nets || canonical_value_owner_() != this || value_views_.size() != 1 ||
          unpacked_ranges.empty()) return false;
      unsigned count = get_size();
      for (const auto&range : unpacked_ranges) {
            if (count % range.width() != 0) return false;
            count /= range.width();
      }
      if (count != 1) return false;
      interconnect_left_.set_value(unpacked_ranges.front().left);
      interconnect_right_.set_value(unpacked_ranges.front().right);
      is_interconnect_ = true;
      return true;
}

vpiHandle __vpiArray::interconnect_index(vpiHandle parent, unsigned depth,
                                        unsigned base, unsigned count, int index)
{
      const auto&range = unpacked_ranges[depth];
      int low = std::min(range.left, range.right);
      int high = std::max(range.left, range.right);
      if (index < low || index > high) return nullptr;

      // Match normalize_variable_unpacked: low first, rightmost fastest.
      unsigned stride = count / range.width();
      base += (static_cast<int64_t>(index) - low) * stride;
      if (++depth == unpacked_ranges.size()) return nets[base];

      auto&view = interconnect_views_[{depth, base}];
      if (!view)
            view.reset(new interconnect_array_view(*this, parent, index, depth,
                                                   base, stride));
      return view.get();
}

int __vpiArray::index_of_word_(unsigned address) const
{
      const auto&range = unpacked_ranges.back();
      return static_cast<int64_t>(std::min(range.left, range.right)) +
             static_cast<int64_t>(address % range.width());
}

vpiHandle __vpiArray::interconnect_word_parent(unsigned address)
{
      vpiHandle parent = this;
      unsigned stride = get_size();
      for (size_t depth = 0; depth + 1 < unpacked_ranges.size(); ++depth) {
            const auto&range = unpacked_ranges[depth];
            stride /= range.width();
            int index = static_cast<int64_t>(std::min(range.left, range.right)) +
                        address / stride;
            parent = parent->vpi_index(index);
            address %= stride;
      }
      return parent;
}

/*
* VPI code passes indices that are not yet converted to canonical
* form, so this index function does it here.
*/
vpiHandle __vpiArray::vpi_index(int index)
{
      if (is_interconnect_)
            return interconnect_index(this, 0, 0, get_size(), index);
      if (is_multidim())
	    return vpip_array_dim_index(this, std::vector<int>(), index);

      index -= first_addr.get_value();
      if (index >= (long) get_size())
	    return 0;
      if (index < 0)
	    return 0;

      return word_handle(index);
}

int __vpiArrayWord::as_word_t::vpi_get(int code)
{
      struct __vpiArrayWord*obj = array_var_word_from_handle(this);
      assert(obj);
      struct __vpiArrayBase*my_parent = obj->get_parent();
      t_vpi_value val;

      switch (code) {
	  case vpiHasActual:
	    return my_parent->get_word_has_actual();
	  case vpiArrayMember:
	    return 1;
	  case vpiLineNo:
	    return 0; // Not implemented for now!

	  case vpiSize:
	    return my_parent->get_word_size();

	  case vpiLeftRange:
            val.format = vpiIntVal;
	    my_parent->get_left_range()->vpi_get_value(&val);
            assert(val.format == vpiIntVal);
            return val.value.integer;

	  case vpiRightRange:
            val.format = vpiIntVal;
	    my_parent->get_right_range()->vpi_get_value(&val);
            assert(val.format == vpiIntVal);
            return val.value.integer;

	  case vpiIndex:
	    return my_parent->get_word_vpi_index(obj->get_index());

	  case vpiScalar:
	    if (__vpiArray*fixed = dynamic_cast<__vpiArray*>(my_parent)) {
		  if (!fixed->packed_ranges.empty()) return 0;
		  return fixed->get_word_size() == 1 ? 1 : 0;
	    }
	    return my_parent->get_word_size() == 1 ? 1 : 0;

	  case vpiVector:
	    if (__vpiArray*fixed = dynamic_cast<__vpiArray*>(my_parent)) {
		  if (!fixed->packed_ranges.empty()) return 1;
		  return fixed->get_word_size() != 1 ? 1 : 0;
	    }
	    return my_parent->get_word_size() != 1 ? 1 : 0;

	  case vpiSigned:
	    if (__vpiArray*fixed = dynamic_cast<__vpiArray*>(my_parent))
		  return fixed->signed_flag ? 1 : 0;
	    if (__vpiDarrayVar*dynamic =
	          dynamic_cast<__vpiDarrayVar*>(my_parent))
		  return dynamic->element_signed() ? 1 : 0;
	    return 0;

	  case vpiAutomatic:
	    if (vpiHandle prefix = my_parent->get_word_prefix())
		  return prefix->vpi_get(vpiAutomatic);
	    if (__vpiArray*fixed = dynamic_cast<__vpiArray*>(my_parent))
		  return fixed->automatic_storage ? 1 : 0;
	    if (__vpiDarrayVar*dynamic =
	          dynamic_cast<__vpiDarrayVar*>(my_parent))
		  return dynamic->automatic_storage() ? 1 : 0;
	    return my_parent->get_scope()->is_automatic() ? 1 : 0;

	  case vpiConstantSelect:
	    if (__vpiArray*fixed = dynamic_cast<__vpiArray*>(my_parent))
		  return fixed->automatic_storage ? 0 : 1;
	    return 0;

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpiNoThr;
#endif

	  default:
	    return 0;
      }
}


int __vpiArrayVthrA::vpi_get(int code)
{
      switch (code) {
	  case vpiLineNo:
	    return 0; // Not implemented for now!

	  case vpiSize:
	    return array->get_word_size();

	  case vpiLeftRange:
	    return array->msb.get_value();

	  case vpiRightRange:
	    return array->lsb.get_value();

	  case vpiIndex: {
	    unsigned addr = get_address();
	    if (addr == UINT_MAX) return vpiUndefined;
	    if (array->is_multidim() && addr < array->get_size())
		  return array->get_word_vpi_index(addr);
	    return (int)addr + array->first_addr.get_value();
	  }

	  case vpiSigned:
	    return array->signed_flag ? 1 : 0;

	  case vpiAutomatic:
	    return array->automatic_storage ? 1 : 0;

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpi_at_A;
#endif

	  // If address_handle is not zero we definitely have a
	  // variable.
	  case vpiConstantSelect:
	    return address_handle == 0;

	  default:
	    return 0;
      }
}

char* __vpiArrayVthrA::vpi_get_str(int code)
{
      if (code == vpiFile) {  // Not implemented for now!
            return simple_set_rbuf_str(file_names[0]);
      }

      if (array->is_multidim() && get_address() < array->get_size())
	    return generic_get_str(code, array->get_scope(), array->name,
				   array->word_index_text(get_address()).c_str());
      char sidx [64];
      unsigned addr = get_address();
      if (addr == UINT_MAX)
	    strcpy(sidx, "x");
      else
	    snprintf(sidx, 63, "%d", (int)addr + array->first_addr.get_value());
      return generic_get_str(code, array->get_scope(), array->name, sidx);
}

void __vpiArrayVthrA::vpi_get_value(p_vpi_value vp)
{
      assert(array);

      unsigned index = get_address();
	// An invalid unpacked-array read uses the default for its element type.
	// ARRAY_VALUE_INTEGRAL is the compact representation of 2-state values;
	// the vec4 representation below remains X for 4-state elements.
      if (index >= array->get_size()
	  && array->value_kind == __vpiArray::ARRAY_VALUE_INTEGRAL) {
	    unsigned width = array->get_word_size();
	    vvp_vector4_t tmp(width, BIT4_0);
	    vpip_vec4_get_value(tmp, width, array->signed_flag, vp);
	    return;
      }
	// An object element (class handle or object-backed unpacked struct):
	// render as `'{...}` for %p / string fetches; the vec4 path below reads
	// the object handle as a garbage vector and aborts the formatter.
      if (vpi_array_is_object(array)) {
	    switch (vp->format) {
		case vpiObjTypeVal: {
		  vvp_object_t oval;
		  array->get_word_obj(index, oval);
		  vp->value.misc = reinterpret_cast<char*>(
		      oval.peek<vvp_object>());
		  return;
		}
		case vpiIntVal: {
		  vvp_object_t oval;
		  array->get_word_obj(index, oval);
		  vp->value.integer = oval.test_nil() ? 0 : 1;
		  return;
		}
		case vpiScalarVal: {
		  vvp_object_t oval;
		  array->get_word_obj(index, oval);
		  vp->value.scalar = oval.test_nil() ? vpi0 : vpi1;
		  return;
		}
		case vpiBinStrVal:
		case vpiOctStrVal:
		case vpiDecStrVal:
		case vpiHexStrVal:
		case vpiStringVal: {
		      vvp_object_t oval;
		      array->get_word_obj(index, oval);
		      std::string s = vvp_format_cobject_p(oval, 0, false,
					array->element_container_layout_.get());
		      char*rbuf = (char*) need_result_buf(s.size()+1, RBUF_VAL);
		      strcpy(rbuf, s.c_str());
		      vp->value.str = rbuf;
		      return;
		}
		default:
		  vp->value.integer = 0;
		  return;
	    }
      }
      if (vpi_array_is_real(array)) {
	    double tmp = array->get_word_r(index);
	    vpip_real_get_value(tmp, vp);
      } else if (vpi_array_is_string(array)) {
	    string tmp = array->get_word_str(index);
	    vpip_string_get_value(tmp, vp);
      } else {
	    vvp_vector4_t tmp = array->get_word(index);
	    unsigned width = array->get_word_size();
	    vpip_vec4_get_value(tmp, width, array->signed_flag, vp);
      }
}

vpiHandle __vpiArrayVthrA::vpi_put_value(p_vpi_value vp, int)
{
      unsigned index = get_address();

      assert(array);
	/* An X/Z, negative or out-of-range selected word is not writable. This
	 * dynamic word handle is shared by integral, real and string arrays, so
	 * apply the ordinary invalid-array-write no-op before dispatching its
	 * element type. */
      if (index >= array->get_size()) return this;

      if (vpi_array_is_real(array)) {
	    if (!vpip_real_put_format_ok(vp)) return 0;
	    double val = real_from_vpi_value(vp);
	    array->set_word(index, val);
	} else if (vpi_array_is_string(array)) {
	    if (vp->format == vpiStringVal && vp->value.str)
		  array->set_word(index, std::string(vp->value.str));
      } else {
	    unsigned width = array->get_word_size();
	    vvp_vector4_t val = vec4_from_vpi_value(vp, width);
	    array->set_word(index, 0, val);
      }

      return this;
}

/* The indexes of the word currently addressed, rightmost first (37.17
   detail 5); only a multidimensional array has more than one. */
vpiHandle __vpiArrayVthrA::vpi_iterate(int code)
{
      if (code != vpiIndex || !array->is_multidim()
	  || get_address() >= array->get_size()) return 0;
      std::vector<vpiHandle> handles;
      array->word_index_handles(get_address(), handles);
      vpiHandle*args = (vpiHandle*)malloc(handles.size() * sizeof(vpiHandle));
      std::copy(handles.begin(), handles.end(), args);
      return vpip_make_iterator(handles.size(), args, true);
}

vpiHandle __vpiArrayVthrA::vpi_handle(int code)
{
      switch (code) {
	  case vpiTypespec: {
	    vpiHandle spec = array_typespec_at_depth_(
		  array, array ? array->unpacked_ranges.size() : 0);
	    if (spec) return spec;
	    return array && array->typespec &&
		  array->typespec->get_type_code() == vpiStructTypespec
		  ? array->typespec : nullptr;
	  }

	  case vpiIndex:
	    if (address_handle) return address_handle;
	    if (array && address < array->get_size())
		  return array->word_handle(address)->vpi_handle(vpiIndex);
	    break;

	  case vpiLeftRange:
	    return &array->msb;

	  case vpiRightRange:
	    return &array->lsb;

	  case vpiParent:
	  case vpiArray:
	    return array;

	  case vpiScope:
	    return array->get_scope();

	  case vpiModule:
	    return vpip_module(array->get_scope());
      }

      return 0;
}


int __vpiArrayVthrAPV::vpi_get(int code)
{
      switch (code) {
	  case vpiLineNo:
	    return 0; // Not implemented for now!

	  case vpiSize:
	    return part_wid;

	  case vpiLeftRange:
	    return part_bit + part_wid - 1;

	  case vpiRightRange:
	    return part_bit;

	  case vpiAutomatic:
	    return array->automatic_storage ? 1 : 0;

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	  case _vpiFromThr:
	    return _vpi_at_APV;
#endif

	  case vpiConstantSelect:
	    return 1;

	  default:
	    return 0;
      }
}

char* __vpiArrayVthrAPV::vpi_get_str(int code)
{
      if (code == vpiFile) {  // Not implemented for now!
            return simple_set_rbuf_str(file_names[0]);
      }

      char sidx [64];
      snprintf(sidx, 63, "%u", word_sel + array->first_addr.get_value());
      return generic_get_str(code, array->get_scope(), array->name, sidx);
}

void __vpiArrayVthrAPV::vpi_get_value(p_vpi_value vp)
{
      assert(array);

      unsigned index = word_sel;
      if (vpi_array_is_real(array)) {
	    double tmp = array->get_word_r(index);
	    vpip_real_get_value(tmp, vp);
      } else {
	    vvp_vector4_t tmp = array->get_word(index);
	    tmp = tmp.subvalue(part_bit, part_wid);
	    vpip_vec4_get_value(tmp, part_wid, array->signed_flag, vp);
      }
}

vpiHandle __vpiArrayVthrAPV::vpi_handle(int code)
{
      switch (code) {
	  case vpiTypespec:
	    return typespec;

            // Not currently implemented. We would need to create a VPI
            // object for the memory word.
	  case vpiParent:
	    return 0;

            // Not part of the Verilog standard. We use this internally.
	  case vpiArray:
	    return array;

	  case vpiScope:
	    return array->get_scope();

	  case vpiModule:
	    return vpip_module(array->get_scope());
      }

      return 0;
}

/* A compact variable array deliberately has no vvp_net_t filter per word.
   This adapter gives a continuously evaluated force RHS a normal fanout
   endpoint while keeping the actual force mask in the array storage. */
class vvp_fun_force_array : public vvp_net_fun_t {
    public:
      explicit vvp_fun_force_array(__vpiArray*array)
      : array_(array), word_(0), base_(0), width_(0), source_base_(0)
      { }

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&value,
                     vvp_context_t) override
      {
            assert(port.port() == 0);
            if (!active())
                  return;
            source_value_ = value;
            array_->update_force_link_(word_, base_, width_, source_base_, active_,
                                       source_value_);
      }

      void recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&value,
                        unsigned base, unsigned full_wid,
                        vvp_context_t) override
      {
            assert(port.port() == 0);
            if (!active())
                  return;
            if (source_value_.size() != full_wid)
                  source_value_ = vvp_vector4_t(full_wid, BIT4_Z);
            if (base <= full_wid && value.size() <= full_wid - base)
                  source_value_.set_vec(base, value);
            array_->update_force_link_(word_, base_, width_, source_base_, active_,
                                       source_value_);
      }

      void recv_real(vvp_net_ptr_t, double, vvp_context_t) override
      {
            assert(0);
      }

      void activate(unsigned word, unsigned base, unsigned wid,
                    unsigned word_wid, vvp_net_t*source, unsigned source_base)
      {
            word_ = word;
            base_ = base;
            width_ = wid;
            source_base_ = source_base;
            active_ = vvp_vector2_t(vvp_vector2_t::FILL0, word_wid);
            for (unsigned idx = 0; idx < wid; idx += 1)
                  active_.set_bit(base + idx, 1);
            source_value_ = vvp_vector4_t();
            if (source && source->fil) {
                  if (vvp_signal_value*sig = source->fil->as_signal_value()) {
                        vvp_vector4_t current;
                        sig->vec4_value(current);
                        source_value_ = current;
                  }
            }
      }

      void remove_range(unsigned word, unsigned base, unsigned wid)
      {
            if (word != word_ || active_.size() == 0)
                  return;
            for (unsigned idx = 0; idx < wid; idx += 1) {
                  unsigned bit = base + idx;
                  if (bit < active_.size())
                        active_.set_bit(bit, 0);
            }
      }

      void deactivate()
      {
            active_ = vvp_vector2_t();
      }

      bool active() const
      {
            return active_.size() != 0 && !active_.is_zero();
      }

      bool configured_for(unsigned word, unsigned base, unsigned wid) const
      {
            return word_ == word && base_ == base && width_ == wid;
      }

    private:
      __vpiArray*array_;
      unsigned word_;
      unsigned base_;
      unsigned width_;
      unsigned source_base_;
      vvp_vector2_t active_;
      vvp_vector4_t source_value_;
};

vvp_vector4_t __vpiArray::apply_force_(unsigned address,
                                       const vvp_vector4_t&raw) const
{
      const __vpiArray*owner = canonical_value_owner_();
      std::map<unsigned, force_word_state_t>::const_iterator cur =
            owner->force_words_.find(address);
      if (cur == owner->force_words_.end())
            return raw;

      const force_word_state_t&state = cur->second;
      assert(state.mask.size() == raw.size());
      assert(state.value.size() == raw.size());
      vvp_vector4_t visible = raw;
      for (unsigned idx = 0; idx < state.mask.size(); idx += 1)
            if (state.mask.value(idx))
                  visible.set_bit(idx, state.value.value(idx));
      return visible;
}

void __vpiArray::set_word_raw_(unsigned address,
                               const vvp_vector4_t&value)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->set_word_raw_(address, value);
            return;
      }

      assert(address < get_size());
      assert(value.size() == vals_width);
      assert(nets == 0);
      if (vals4) {
            vals4->set_word(address, value);
      } else {
            assert(vals);
            vals->set_word(address, value);
      }
}

void __vpiArray::unlink_force_range_(unsigned address, unsigned off,
                                     unsigned wid)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->unlink_force_range_(address, off, wid);
            return;
      }

      for (std::vector<vvp_net_t*>::iterator cur = force_links_.begin();
           cur != force_links_.end(); ++cur) {
            vvp_net_t*link = *cur;
            vvp_fun_force_array*fun =
                  dynamic_cast<vvp_fun_force_array*>(link->fun);
            assert(fun);
            fun->remove_range(address, off, wid);
            if (!fun->active()) {
                  if (vvp_net_t*source = link->port[2].ptr())
                        source->unlink(vvp_net_ptr_t(link, 0));
                  link->port[2] = vvp_net_ptr_t(0, 0);
            }
      }
}

void __vpiArray::force_word(unsigned address, unsigned off,
                            const vvp_vector4_t&value)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->force_word(address, off, value);
            return;
      }

      assert(address < get_size());
      assert(off <= vals_width);
      assert(value.size() <= vals_width - off);
      assert(nets == 0);
      assert(vals4 || vals);

      vvp_vector4_t old_visible = get_word(address);
      hist_snapshot_word_(address);
      unlink_force_range_(address, off, value.size());

      std::pair<std::map<unsigned, force_word_state_t>::iterator, bool> ins =
            force_words_.insert(std::make_pair(address, force_word_state_t()));
      force_word_state_t&state = ins.first->second;
      if (ins.second) {
            state.value = get_word_raw_(address);
            state.mask = vvp_vector2_t(vvp_vector2_t::FILL0, vals_width);
      }

      for (unsigned idx = 0; idx < value.size(); idx += 1) {
            state.value.set_bit(off + idx, value.value(idx));
            state.mask.set_bit(off + idx, 1);
      }

      if (!old_visible.eeq(get_word(address)))
            word_change(address);
      run_packed_force_callbacks(cbForce, address, off, value.size());
}

void __vpiArray::force_link_word(unsigned address, unsigned off, unsigned wid,
                                 vvp_net_t*source, unsigned source_base)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->force_link_word(address, off, wid, source, source_base);
            return;
      }

      assert(address < get_size());
      assert(off <= vals_width);
      assert(wid <= vals_width - off);
      assert(source);

      vvp_net_t*slot = 0;
      for (std::vector<vvp_net_t*>::iterator cur = force_links_.begin();
           cur != force_links_.end(); ++cur) {
            vvp_net_t*link = *cur;
            vvp_fun_force_array*fun =
                  dynamic_cast<vvp_fun_force_array*>(link->fun);
            assert(fun);

            if (!slot && fun->configured_for(address, off, wid)) {
                  slot = link;
                  continue;
            }

            fun->remove_range(address, off, wid);
            if (!fun->active()) {
                  if (vvp_net_t*old_source = link->port[2].ptr())
                        old_source->unlink(vvp_net_ptr_t(link, 0));
                  link->port[2] = vvp_net_ptr_t(0, 0);
            }
      }

      if (!slot) {
            slot = new vvp_net_t;
            slot->fun = new vvp_fun_force_array(this);
            slot->port[2] = vvp_net_ptr_t(0, 0);
            force_links_.push_back(slot);
      } else if (vvp_net_t*old_source = slot->port[2].ptr()) {
            old_source->unlink(vvp_net_ptr_t(slot, 0));
            slot->port[2] = vvp_net_ptr_t(0, 0);
      }

      vvp_fun_force_array*fun =
            dynamic_cast<vvp_fun_force_array*>(slot->fun);
      assert(fun);
      fun->activate(address, off, wid, vals_width, source, source_base);
      slot->port[2] = vvp_net_ptr_t(source, 0);
      source->link(vvp_net_ptr_t(slot, 0));
}

void __vpiArray::update_force_link_(unsigned address, unsigned base,
                                    unsigned wid, unsigned source_base,
                                    const vvp_vector2_t&active,
                                    const vvp_vector4_t&value)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->update_force_link_(address, base, wid, source_base, active,
                                      value);
            return;
      }

      std::map<unsigned, force_word_state_t>::iterator pos =
            force_words_.find(address);
      if (pos == force_words_.end())
            return;

      force_word_state_t&state = pos->second;
      vvp_vector4_t old_visible = get_word(address);
      hist_snapshot_word_(address);
      vvp_vector4_t source = value.subvalue(source_base, wid);
      for (unsigned idx = 0; idx < wid; idx += 1) {
            unsigned bit = base + idx;
            if (bit < active.size() && active.value(bit)
                && state.mask.value(bit))
                  state.value.set_bit(bit, source.value(idx));
      }

      if (!old_visible.eeq(get_word(address)))
            word_change(address);
}

void __vpiArray::release_word(unsigned address, unsigned off, unsigned wid)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->release_word(address, off, wid);
            return;
      }

      assert(address < get_size());
      assert(off <= vals_width);
      assert(wid <= vals_width - off);

      std::map<unsigned, force_word_state_t>::iterator pos =
            force_words_.find(address);
      if (pos == force_words_.end()) {
            unlink_force_range_(address, off, wid);
            return;
      }

      vvp_vector4_t visible = get_word(address);
      unlink_force_range_(address, off, wid);

      // A released variable keeps the value that was visible while forced.
      // Commit those bits to the driven storage before clearing the overlay.
      hist_snapshot_word_(address);
      vvp_vector4_t raw = get_word_raw_(address);
      raw.set_vec(off, visible.subvalue(off, wid));
      set_word_raw_(address, raw);

      force_word_state_t&state = pos->second;
      for (unsigned idx = 0; idx < wid; idx += 1)
            state.mask.set_bit(off + idx, 0);
      if (state.mask.is_zero())
            force_words_.erase(pos);

      // Correct variable release is visibly stable. Keep the equality guard
      // as a defensive check for clipped or future mixed-kind extensions.
      if (!visible.eeq(get_word(address)))
            word_change(address);
      run_packed_force_callbacks(cbRelease, address, off, wid);
}

void __vpiArray::add_packed_force_callback(value_callback*cb, unsigned word,
                                           unsigned base, unsigned width)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->add_packed_force_callback(cb, word, base, width);
            return;
      }
      packed_force_callback_t item = { cb, word, base, width };
      packed_force_callbacks_.push_back(item);
}

void __vpiArray::run_packed_force_callbacks(int reason, unsigned word,
                                            unsigned base, unsigned width)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->run_packed_force_callbacks(reason, word, base, width);
            return;
      }
      unsigned end = base + width;
      size_t pending = packed_force_callbacks_.size();
      for (auto it = packed_force_callbacks_.begin();
           it != packed_force_callbacks_.end() && pending; pending -= 1) {
            value_callback*cb = it->cb;
            if (!cb->cb_data.cb_rtn) {
                  delete cb;
                  it = packed_force_callbacks_.erase(it);
                  continue;
            }
            unsigned cb_end = it->base + it->width;
            if (cb->cb_data.reason == reason && it->word == word &&
                base < cb_end && it->base < end) {
                  if (cb->cb_data.value &&
                      cb->cb_data.value->format != vpiSuppressVal &&
                      cb->cb_data.obj)
                        cb->cb_data.obj->vpi_get_value(cb->cb_data.value);
                  callback_execute(cb);
            }
            ++it;
      }
}

/* R11: record what this word held when the current time step began, the
   first time it is written within the step. */
void __vpiArray::hist_snapshot_word_(unsigned address)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->hist_snapshot_word_(address);
            return;
      }

      if (!hist_enabled_) return;
      vvp_time64_t now = schedule_simtime();
      if (!hist_valid_ || hist_time_ != now) {
	    hist_prev_.clear();
	    hist_time_ = now;
	    hist_valid_ = true;
      }
      if (hist_prev_.find(address) != hist_prev_.end()) return;
      hist_prev_[address] = get_word(address);
}

/* The Preponed-region value of one word: if it changed during the current
   time step, the value it had when the step started; otherwise the current
   value. */
void __vpiArray::enable_sample_hist()
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
	    owner->enable_sample_hist();
	    return;
      }
      if (hist_enabled_) return;
      hist_enabled_ = true;
      if (!nets) return;

      // Net-backed array words change through their signals, bypassing
      // set_word(). Enable the signals' existing first-write history.
      for (unsigned idx = 0; idx < get_size(); idx += 1) {
	    __vpiSignal*word = dynamic_cast<__vpiSignal*>(nets[idx]);
	    if (!word) continue;
	    if (vvp_wire_vec4*sig =
		  dynamic_cast<vvp_wire_vec4*>(word->node->fil))
		  sig->enable_sample_hist();
	    else if (vvp_wire_vec8*sig =
		       dynamic_cast<vvp_wire_vec8*>(word->node->fil))
		  sig->enable_sample_hist();
      }
}

vvp_vector4_t __vpiArray::get_word_preponed(unsigned address)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this)
            return owner->get_word_preponed(address);

      if (nets && address < get_size()) {
	    __vpiSignal*word = dynamic_cast<__vpiSignal*>(nets[address]);
	    if (word) {
		  vvp_vector4_t val;
		  vvp_wire_base*wire =
			dynamic_cast<vvp_wire_base*>(word->node->fil);
		  if (vvp_wire_vec4*sig =
			dynamic_cast<vvp_wire_vec4*>(wire))
			sig->vec4_preponed_value(val);
		  else if (vvp_wire_vec8*sig =
			       dynamic_cast<vvp_wire_vec8*>(wire))
			sig->vec4_preponed_value(val);
		  else
			return get_word(address);

		  return val;
	    }
      }

      if (hist_enabled_ && hist_valid_ && hist_time_ == schedule_simtime()) {
	    std::map<unsigned, vvp_vector4_t>::const_iterator it =
		  hist_prev_.find(address);
	    if (it != hist_prev_.end()) return it->second;
      }
      return get_word(address);
}

__vpiScope*__vpiArray::word_context_scope() const
{
      const __vpiArray*owner = canonical_value_owner_();
      if (!owner->automatic_storage) return nullptr;
      if (owner->vals4)
            return static_cast<const vvp_vector4array_aa*>(owner->vals4)->context_scope();
      return static_cast<const vvp_fixed_darray_aa*>(owner->vals)->context_scope();
}

void __vpiArray::set_word(unsigned address, unsigned part_off, const vvp_vector4_t&val)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->set_word(address, part_off, val);
            return;
      }

      if (address >= get_size())
	    return;

      if (vals4 || vals) {
	    assert(nets == 0);
	    vvp_context_t frame = nullptr;
	    vthread_ref_ctx_save saved;
	    if (automatic_storage) {
		  frame = vthread_get_wt_context_for_scope(word_context_scope());
		  if (!frame) return;
		  /* The readable frame may differ from the destination of
		     this write. Sample and merge in the destination. */
		  vthread_push_ref_context(frame, &saved);
	    }
	    vvp_vector4_t old_visible = get_word(address);
	    hist_snapshot_word_(address);
	    if (part_off != 0 || val.size() != vals_width) {
		  vvp_vector4_t tmp = get_word_raw_(address);
		  if ((part_off + val.size()) > tmp.size()) {
			cerr << "part_off=" << part_off
			     << " val.size()=" << val.size()
			     << " vals[address].size()=" << tmp.size()
			     << " vals_width=" << vals_width << endl;
			assert(0);
		  }
		  tmp.set_vec(part_off, val);
		  set_word_raw_(address, tmp);
	    } else {
		  set_word_raw_(address, val);
	    }
	    vvp_vector4_t new_visible = get_word(address);
	    if (frame) vthread_pop_ref_context(&saved);
	    if (!old_visible.eeq(new_visible))
		  notify_word_change_(address, frame, &new_visible);
	    return;
      }

      assert(nets != 0);

	// Select the word of the array that we affect.
      vpiHandle word = nets[address];
      struct __vpiSignal*vsig = dynamic_cast<__vpiSignal*>(word);
      assert(vsig);

      if (auto*storage = dynamic_cast<vvp_fun_mixed_var*>(vsig->node->fun)) {
	      // The storage filter notifies the array through its word callback.
	    storage->recv_vec4_pv(vvp_net_ptr_t(vsig->node, 0), val,
	                          part_off, vsig->width(), 0);
	    return;
      }

      vsig->node->send_vec4_pv(val, part_off, vsig->width(), 0);
      word_change(address);
}

void __vpiArray::set_word(unsigned address, double val)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->set_word(address, val);
            return;
      }

      assert(vals != 0);
      assert(nets == 0);

      if (address >= vals->get_size())
	    return;

      vvp_context_t frame = nullptr;
      vthread_ref_ctx_save saved;
      if (automatic_storage) {
	    frame = vthread_get_wt_context_for_scope(word_context_scope());
	    if (!frame) return;
	    vthread_push_ref_context(frame, &saved);
      }
      double old;
      vals->get_word(address, old);
      if (bits_equal(old, val)) {
	    if (frame) vthread_pop_ref_context(&saved);
	    return;
      }
      vals->set_word(address, val);
      if (frame) vthread_pop_ref_context(&saved);
      word_change(address);
}

void __vpiArray::set_word(unsigned address, const string&val)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->set_word(address, val);
            return;
      }

      assert(vals != 0);
      assert(nets == 0);

      if (address >= vals->get_size())
	    return;

      vvp_context_t frame = nullptr;
      vthread_ref_ctx_save saved;
      if (automatic_storage) {
	    frame = vthread_get_wt_context_for_scope(word_context_scope());
	    if (!frame) return;
	    vthread_push_ref_context(frame, &saved);
      }
      std::string old;
      vals->get_word(address, old);
      if (old == val) {
	    if (frame) vthread_pop_ref_context(&saved);
	    return;
      }
      vals->set_word(address, val);
      if (frame) vthread_pop_ref_context(&saved);
      word_change(address);
}

void __vpiArray::set_word(unsigned address, const vvp_object_t&val)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->set_word(address, val);
            return;
      }

      assert(vals != 0);
      assert(nets == 0);

      if (address >= vals->get_size())
	    return;

      vvp_object_t stored = val;
      if (object_matches_container_layout_(val, element_container_layout_)) {
	    stored = val.duplicate();
	    stored.peek<vvp_object>()->set_declared_container_layout(
		  element_container_layout_);
      }
      vvp_context_t frame = nullptr;
      vthread_ref_ctx_save saved;
      if (automatic_storage) {
	    frame = vthread_get_wt_context_for_scope(word_context_scope());
	    if (!frame) return;
	    vthread_push_ref_context(frame, &saved);
      }
      vvp_object_t old;
      vals->get_word(address, old);
	/* A nil word and a fresh empty container have equal values, but the
	 * container must still be stored so later writes mutate the slot's
	 * object. Only skip the store when both sides name the same object. */
      if (old.peek<vvp_object>() == stored.peek<vvp_object>()) {
	    if (frame) vthread_pop_ref_context(&saved);
	    return;
      }
      vals->set_word(address, stored);
      bool changed = !vvp_object_value_equal(old, stored);
      if (frame) vthread_pop_ref_context(&saved);
      if (changed)
	    word_change(address);
}

vvp_vector4_t __vpiArray::get_word_raw_(unsigned address)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this)
            return owner->get_word_raw_(address);

      if (vals4) {
	    assert(nets == 0);
	    assert(vals == 0);
	    if (address >= get_size())
		  return vvp_vector4_t(vals_width, BIT4_X);
	    return vals4->get_word(address);
      }

      if (vals) {
	    assert(nets == 0);
	    assert(vals4== 0);
	    if (address >= vals->get_size())
		  return vvp_vector4_t(vals_width, BIT4_X);

	    vvp_vector4_t val;
	    vals->get_word(address, val);
	    return val;
      }

      assert(vals4 == 0);
      assert(vals == 0);
      assert(nets != 0);

      if (address >= get_size()) {
	      // Reading outside the array. Return X's but get the
	      // width by looking at a word that we know is present.
	    assert(get_size() > 0);
	    vpiHandle word = nets[0];
	    assert(word);
	    struct __vpiSignal*vsig = dynamic_cast<__vpiSignal*>(word);
	    assert(vsig);
	    vvp_signal_value*sig = vvp_fil_signal_value(vsig->node->fil);
	    assert(sig);
	    return vvp_vector4_t(sig->value_size(), BIT4_X);
      }

      vpiHandle word = nets[address];
      struct __vpiSignal*vsig = dynamic_cast<__vpiSignal*>(word);
      assert(vsig);
      vvp_signal_value*sig = vvp_fil_signal_value(vsig->node->fil);
      assert(sig);

      vvp_vector4_t val;
      sig->vec4_value(val);
      return val;
}

vvp_vector4_t __vpiArray::get_word(unsigned address)
{
      __vpiArray*owner = canonical_value_owner_();
      vvp_vector4_t raw = owner->get_word_raw_(address);
      if (address >= owner->get_size() || owner->nets)
	    return raw;
      return owner->apply_force_(address, raw);
}

double __vpiArray::get_word_r(unsigned address)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this)
            return owner->get_word_r(address);

      if (vals) {
	    assert(vals4 == 0);
	    assert(nets  == 0);
	      // In this context, address out of bounds returns 0.0
	      // instead of an error.
	    if (address >= vals->get_size())
		  return 0.0;

	    double val;
	    vals->get_word(address, val);
	    return val;
      }

      if (address >= get_size())
	    return 0.0;

      assert(nets);
      vpiHandle word = nets[address];
      struct __vpiRealVar*vsig = dynamic_cast<__vpiRealVar*>(word);
      assert(vsig);
      vvp_signal_value*sig = vvp_fil_signal_value(vsig->net->fil);
      assert(sig);

      double val = sig->real_value();
      return val;
}

void __vpiArray::get_word_obj(unsigned address, vvp_object_t&val)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this) {
            owner->get_word_obj(address, val);
            return;
      }

      if (vals) {
	    assert(vals4 == 0);
	    assert(nets  == 0);
	      // In this context, address out of bounds returns 0.0
	      // instead of an error.
	    if (address >= vals->get_size()) {
		  val = vvp_object_t();
		  return;
	    }

	    vals->get_word(address, val);
	    if (object_matches_container_layout_(val,
					   element_container_layout_)) {
		  vvp_object*object = val.peek<vvp_object>();
		  if (object->declared_container_layout()
		      != element_container_layout_)
			object->set_declared_container_layout(
			      element_container_layout_);
	    }
	      // Lazily default-construct an object-backed unpacked-struct
	      // element on first access so member writes (`arr[i].field = ...`)
	      // to a never-whole-assigned element address a real object rather
	      // than a nil handle. The constructed object is cached back into
	      // the slot so the write persists and later reads see it.
	    if (val.test_nil() && element_defn_) {
		  val = vvp_object_t(new vvp_cobject(element_defn_));
		  vals->set_word(address, val);
	    }
	    return;
      }

      assert(nets);
	// Arrays of string nets not implemented!
      assert(0);
      return;
}

bool __vpiArray::peek_word_obj(unsigned address, vvp_object_t&val)
{
      __vpiArray*owner = canonical_value_owner_();
      if (!vpi_array_is_object(owner))
	    return false;
      if (address < owner->vals->get_size())
	    owner->vals->get_word(address, val);
      else
	    val.reset();
      return true;
}

string __vpiArray::get_word_str(unsigned address)
{
      __vpiArray*owner = canonical_value_owner_();
      if (owner != this)
            return owner->get_word_str(address);

      if (vals) {
	    assert(vals4 == 0);
	    assert(nets  == 0);
	      // In this context, address out of bounds returns 0.0
	      // instead of an error.
	    if (address >= vals->get_size())
		  return "";

	    string val;
	    vals->get_word(address, val);
	    return val;
      }

      assert(nets);
	// Arrays of string nets not implemented!
      assert(0);
      return "";
}

vpiHandle vpip_make_array(const char*label, const char*name,
                          int first_addr, int last_addr,
                          bool signed_flag)
{
      struct __vpiArray*obj = new __vpiArray;

      obj->signed_flag = signed_flag;

	// Assume increasing addresses.
      if (last_addr >= first_addr) {
	    obj->swap_addr = false;
      } else {
	    obj->swap_addr = true;
	    int tmp = last_addr;
	    last_addr = first_addr;
	    first_addr = tmp;
      }
      assert(last_addr >= first_addr);
      unsigned array_count = last_addr+1-first_addr;

	// For now, treat all arrays as memories. This is not quite
	// correct, as arrays are arrays with memories a special case.
      obj->scope = vpip_peek_current_scope();
      obj->name  = vpip_name_string(name);
      obj->array_count = array_count;

      obj->first_addr.set_value(first_addr);
      obj->last_addr .set_value(last_addr);

	// Start off now knowing if we are nets or variables.
      obj->nets = 0;
      obj->vals4 = 0;
      obj->vals  = 0;
      obj->vals_width = 0;
      obj->vals_words = 0;
      obj->value_owner_ = obj;
      obj->value_views_.push_back(obj);
      obj->value_kind = __vpiArray::ARRAY_VALUE_NONE;
      obj->automatic_storage = false;

	// Initialize (clear) the read-ports list.
      obj->ports_ = 0;
      obj->vpi_callbacks = 0;

	/* Add this symbol to the array_symbols table for later lookup. */
      if (!array_table)
	    array_table = new symbol_map_s<struct __vpiArray>;

      assert(!array_find(label));
      array_table->sym_set_value(label, obj);
	/* NOTE: pending references to this label (e.g. a .array/port
	   compiled before the array) must NOT be resolved here: the word
	   storage (vals4/vals) is allocated by the caller after this
	   function returns, and array_attach_port only schedules the
	   initial-value propagation when storage is present. Resolving
	   early made a never-written word read as z instead of x through
	   a continuous assign. Each compile_*_array caller resolves the
	   label after construction completes. */

	/* Add this into the table of VPI objects. This is used for
	   contexts that try to look up VPI objects in
	   general. (i.e. arguments to vpi_task calls.) */
      compile_vpi_symbol(label, obj);

	/* Blindly attach to the scope as an object. */
      vpip_attach_to_current_scope(obj);

      return obj;
}

void __vpiArray::alias_word(unsigned long addr, vpiHandle word, int msb_, int lsb_)
{
      assert(msb.get_value() == msb_);
      assert(lsb.get_value() == lsb_);
      assert(addr < get_size());
      assert(nets);
      nets[addr] = word;
}

void __vpiArray::attach_word(unsigned addr, vpiHandle word)
{
      assert(addr < get_size());
      assert(nets);
      nets[addr] = word;
      int index = is_multidim() ? get_word_declared_index(addr)
                : (is_interconnect_ ? index_of_word_(addr)
                                    : get_word_declared_index(addr));

      if (struct __vpiSignal*sig = dynamic_cast<__vpiSignal*>(word)) {
	    vvp_net_t*net = sig->node;
	    assert(net);
	    vvp_vpi_callback*fun = dynamic_cast<vvp_vpi_callback*>(net->fil);
	    assert(fun);
	    fun->attach_as_word(this, addr);
	    sig->is_netarray = 1;
	    sig->within.parent = this;
	    sig->id.index = new __vpiDecConst(index);
	    sig->array_word_addr = addr;
	      // Now we know the data type, update the array signed_flag.
	    signed_flag = sig->signed_flag;
	    return;
      }

      if (struct __vpiRealVar*sig = dynamic_cast<__vpiRealVar*>(word)) {
	    vvp_net_t*net = sig->net;
	    assert(net);
	    vvp_vpi_callback*fun = dynamic_cast<vvp_vpi_callback*>(net->fil);
	    assert(fun);
	    fun->attach_as_word(this, addr);
	    sig->is_netarray = 1;
	    sig->within.parent = this;
	    sig->id.index = new __vpiDecConst(index);
	    sig->array_word_addr = addr;
	      // Now we know the data type, update the array signed_flag.
	    signed_flag = true;
	    return;
      }
}

template <class Probes, class Arg, class Value>
static void send_word_sample_(const Probes&probes,
                             void (vvp_net_fun_t::*recv)(vvp_net_ptr_t, Arg,
                                                        vvp_context_t),
                             const Value&value)
{
      for (vvp_net_t*probe : probes)
            if (vvp_net_fun_t*fun = probe->fun)
                  (fun->*recv)(vvp_net_ptr_t(probe, 0), value, 0);
}

/* Read the visible word once before any probe can run callbacks. A ref
 * relay supplies its own destination context when forwarding the sample. */
template <class Probes>
static void send_word_to_probes_(__vpiArray*array, unsigned addr,
                                 const Probes&probes)
{
      if (vpi_array_is_real(array)) {
	    send_word_sample_(probes, &vvp_net_fun_t::recv_real, array->get_word_r(addr));
      } else if (vpi_array_is_string(array)) {
	    send_word_sample_(probes, &vvp_net_fun_t::recv_string, array->get_word_str(addr));
      } else if (vpi_array_is_object(array)) {
	    vvp_object_t value;
	    array->get_word_obj(addr, value);
	    send_word_sample_(probes, &vvp_net_fun_t::recv_object, value);
      } else {
	    send_word_sample_(probes, &vvp_net_fun_t::recv_vec4, array->get_word(addr));
      }
}

static void send_word_to_edge_probe_(__vpiArray*array, unsigned addr,
				     vvp_net_t*probe)
{
      vvp_net_t*probes[] = {probe};
      send_word_to_probes_(array, addr, probes);
}

void __vpiArray::attach_word_ref_relay(unsigned addr, vvp_net_t*relay,
                                      vvp_context_t frame, uint64_t generation)
{
      __vpiArray*owner = canonical_value_owner_();
      owner->word_ref_relays_.emplace(addr, word_ref_relay_t{relay, frame, generation});
      send_word_to_edge_probe_(owner, addr, relay);
}

void __vpiArray::detach_word_ref_relay(unsigned addr, vvp_net_t*relay)
{
      auto&relays = canonical_value_owner_()->word_ref_relays_;
      auto range = relays.equal_range(addr);
      for (auto cur = range.first; cur != range.second; ++cur) {
            if (cur->second.relay == relay) {
                  relays.erase(cur);
                  return;
            }
      }
}

void __vpiArray::attach_word_edge_probe(unsigned addr, vvp_net_t*probe)
{
      const unsigned wildcard = static_cast<unsigned>(-1);
      if (!probe || !probe->fun
	  || (addr != wildcard && addr >= get_size()))
	    return;
      for (const word_edge_probe_t&prior : word_edge_probes_)
	    if (prior.addr == addr && prior.probe == probe)
		  return;
      word_edge_probe_t entry = {addr, probe, false};
      word_edge_probes_.push_back(entry);
      /* Seed the edge detector before a thread starts waiting so the first
       * later assignment is compared with the element's current value. */
      if (addr == wildcard) {
	    vvp_vector4_t initial(1, BIT4_0);
	    probe->fun->recv_vec4(vvp_net_ptr_t(probe, 0), initial, 0);
      } else {
	    send_word_to_edge_probe_(this, addr, probe);
      }
}

static bool fixed_array_is_automatic_(int storage_flag)
{
      if (storage_flag < 0)
            return false;
      if (storage_flag > 0)
            return true;
      return vpip_peek_current_scope()->is_automatic();
}

static vvp_darray*fixed_array_storage_(vvp_darray*storage,
				       bool automatic_storage)
{
      return automatic_storage ? new vvp_fixed_darray_aa(storage) : storage;
}

void compile_var_array(char*label, char*name, int last, int first,
		   int msb, int lsb, char signed_flag, int storage_flag)
{
      vpiHandle obj = vpip_make_array(label, name, first, last,
                                      signed_flag != 0);

      struct __vpiArray*arr = dynamic_cast<__vpiArray*>(obj);

      arr->automatic_storage = fixed_array_is_automatic_(storage_flag);
      arr->toggle_coverage_declaration = name && *name;
      arr->value_kind = __vpiArray::ARRAY_VALUE_VEC4;
      arr->integer_array = signed_flag == 2;

	/* Make the words. */
      arr->vals_width = labs(msb-lsb) + 1;
      if (arr->automatic_storage) {
            arr->vals4 = new vvp_vector4array_aa(arr->vals_width,
						 arr->get_size());
      } else {
            arr->vals4 = new vvp_vector4array_sa(arr->vals_width,
						 arr->get_size());
      }
      arr->msb.set_value(msb);
      arr->lsb.set_value(lsb);

      count_var_arrays += 1;
      count_var_array_words += arr->get_size();

	/* Storage is complete: resolve any references (e.g. .array/port)
	   that were compiled before this array was defined. */
      compile_resolve_pending_label(label);

      free(label);
      delete[] name;
}

void compile_var2_array(char*label, char*name, int last, int first,
		   int msb, int lsb, bool signed_flag, int storage_flag)
{
      vpiHandle obj = vpip_make_array(label, name, first, last, signed_flag);

      struct __vpiArray*arr = dynamic_cast<__vpiArray*>(obj);

      arr->automatic_storage = fixed_array_is_automatic_(storage_flag);
      arr->toggle_coverage_declaration = name && *name;
      arr->value_kind = __vpiArray::ARRAY_VALUE_INTEGRAL;

	/* Make the words. */
      arr->msb.set_value(msb);
      arr->lsb.set_value(lsb);
      arr->vals_width = labs(msb-lsb) + 1;

      assert(! arr->nets);
      vvp_darray*storage = 0;
      if (lsb == 0 && msb == 7 && signed_flag) {
	    storage = new vvp_darray_atom<int8_t>(arr->get_size());
      } else if (lsb == 0 && msb == 7 && !signed_flag) {
	    storage = new vvp_darray_atom<uint8_t>(arr->get_size());
      } else if (lsb == 0 && msb == 15 && signed_flag) {
	    storage = new vvp_darray_atom<int16_t>(arr->get_size());
      } else if (lsb == 0 && msb == 15 && !signed_flag) {
	    storage = new vvp_darray_atom<uint16_t>(arr->get_size());
      } else if (lsb == 0 && msb == 31 && signed_flag) {
	    storage = new vvp_darray_atom<int32_t>(arr->get_size());
      } else if (lsb == 0 && msb == 31 && !signed_flag) {
	    storage = new vvp_darray_atom<uint32_t>(arr->get_size());
      } else if (lsb == 0 && msb == 63 && signed_flag) {
	    storage = new vvp_darray_atom<int64_t>(arr->get_size());
      } else if (lsb == 0 && msb == 63 && !signed_flag) {
	    storage = new vvp_darray_atom<uint64_t>(arr->get_size());
      } else {
	    storage = new vvp_darray_vec2(arr->get_size(), arr->vals_width);
      }
      arr->vals = fixed_array_storage_(storage, arr->automatic_storage);
      count_var_arrays += 1;
      count_var_array_words += arr->get_size();

	/* Storage is complete: resolve any references (e.g. .array/port)
	   that were compiled before this array was defined. */
      compile_resolve_pending_label(label);

      free(label);
      delete[] name;
}

void compile_real_array(char*label, char*name, int last, int first,
			int storage_flag, bool shortreal)
{
      vpiHandle obj = vpip_make_array(label, name, first, last, true);

      struct __vpiArray*arr = dynamic_cast<__vpiArray*>(obj);

      arr->automatic_storage = fixed_array_is_automatic_(storage_flag);
      arr->value_kind = __vpiArray::ARRAY_VALUE_REAL;

	/* Make the words. */
      arr->vals = fixed_array_storage_(
            new vvp_darray_real(arr->get_size(), shortreal),
            arr->automatic_storage);
      arr->vals_width = 1;

      count_real_arrays += 1;
      count_real_array_words += arr->get_size();

	/* Storage is complete: resolve any references (e.g. .array/port)
	   that were compiled before this array was defined. */
      compile_resolve_pending_label(label);

      free(label);
      delete[] name;
}

void compile_string_array(char*label, char*name, int last, int first,
			  int storage_flag)
{
      vpiHandle obj = vpip_make_array(label, name, first, last, true);

      struct __vpiArray*arr = dynamic_cast<__vpiArray*>(obj);

      arr->automatic_storage = fixed_array_is_automatic_(storage_flag);
      arr->value_kind = __vpiArray::ARRAY_VALUE_STRING;

	/* Make the words. */
      arr->vals = fixed_array_storage_(new vvp_darray_string(arr->get_size()),
				       arr->automatic_storage);
      arr->vals_width = 1;

      count_real_arrays += 1;
      count_real_array_words += arr->get_size();

	/* Storage is complete: resolve any references (e.g. .array/port)
	   that were compiled before this array was defined. */
      compile_resolve_pending_label(label);

      free(label);
      delete[] name;
}

void compile_object_array(char*label, char*name, int last, int first,
			  int storage_flag, char*element_type,
			  char*container_type, bool virtual_interface)
{
      vpiHandle obj = vpip_make_array(label, name, first, last, true);

      struct __vpiArray*arr = dynamic_cast<__vpiArray*>(obj);

      arr->automatic_storage = fixed_array_is_automatic_(storage_flag);
      arr->value_kind = __vpiArray::ARRAY_VALUE_OBJECT;
      arr->virtual_interface_array_ = virtual_interface;

	/* Make the words. */
      arr->vals = fixed_array_storage_(new vvp_darray_object(arr->get_size()),
				       arr->automatic_storage);
      arr->vals_width = 1;

      if (container_type) {
	    const bool is_queue = container_type[0] == 'Q';
	    const bool is_assoc = container_type[0] == 'A';
	    const bool is_darray = container_type[0] == 'D';
	    vvp_container_layout_t layout;
	    size_t base_length = 0;
	    if ((!is_queue && !is_assoc && !is_darray)
		|| !vvp_parse_container_layout_type(
		      container_type,
		      is_queue ? VVP_CONTAINER_QUEUE
		      : (is_assoc ? VVP_CONTAINER_ASSOC
				  : VVP_CONTAINER_DARRAY),
		      layout, base_length)
		|| base_length != 1) {
		  yyerror("malformed container-layout suffix in .array/obj "
			  "type encoding");
		  compile_errors += 1;
	    } else {
		  arr->element_container_layout_ = layout;
	    }
      }

	/* An object-backed unpacked-struct element type lets get_word_obj()
	   default-construct elements lazily (see __vpiArray::element_defn_).
	   The class definition is resolved by the deferred symbol pass; class
	   handle arrays pass no type here and keep nil elements. */
      if (element_type) {
	    compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&arr->element_defn_),
			       element_type);
      }

      count_real_arrays += 1;
      count_real_array_words += arr->get_size();

	/* Storage is complete: resolve any references (e.g. .array/port)
	   that were compiled before this array was defined. */
      compile_resolve_pending_label(label);

      free(label);
      delete[] name;
      free(container_type);
}

void compile_net_array(char*label, char*name, int last, int first,
		       int storage_flag)
{
	/* Net arrays do not have variable declaration lifetime. Accept the
	 * optional assembly field only so old and new .array grammars share a
	 * single unambiguous production. */
      (void)storage_flag;
	// At this point we don't know the array data type, so we
	// initialise signed_flag to false. This will be corrected
	// (if necessary) when we attach words to the array.
      vpiHandle obj = vpip_make_array(label, name, first, last, false);

      struct __vpiArray*arr = dynamic_cast<__vpiArray*>(obj);
      arr->toggle_coverage_declaration = name && *name;
      arr->nets = static_cast<vpiHandle*>(calloc(arr->get_size(), sizeof(vpiHandle)));

      count_net_arrays += 1;
      count_net_array_words += arr->get_size();

	/* Storage is complete: resolve any references (e.g. .array/port)
	   that were compiled before this array was defined. */
      compile_resolve_pending_label(label);

      free(label);
      delete[] name;
}

class vvp_fun_arrayport  : public vvp_net_fun_t {

    public:
      explicit vvp_fun_arrayport(vvp_array_t mem, vvp_net_t*net);
      explicit vvp_fun_arrayport(vvp_array_t mem, vvp_net_t*net, unsigned long addr);
      ~vvp_fun_arrayport() override;

      virtual void check_word_change(unsigned long addr) = 0;
      void store_word(const vvp_vector4_t&value);

    protected:
      vvp_array_t arr_;
      vvp_net_t  *net_;
      unsigned long addr_;

      friend void array_attach_port(vvp_array_t, vvp_fun_arrayport*, bool);
      friend void __vpiArray::word_change_local_(unsigned long);
      vvp_fun_arrayport*next_;
};

vvp_fun_arrayport::vvp_fun_arrayport(vvp_array_t mem, vvp_net_t*net)
: arr_(mem), net_(net), addr_(0)
{
      next_ = 0;
}

vvp_fun_arrayport::vvp_fun_arrayport(vvp_array_t mem, vvp_net_t*net, unsigned long addr)
: arr_(mem), net_(net), addr_(addr)
{
      next_ = 0;
}

vvp_fun_arrayport::~vvp_fun_arrayport()
{
}

void vvp_fun_arrayport::store_word(const vvp_vector4_t&value)
{
      if (value.size() == 0) {
	    vvp_vector4_t xxx(arr_->get_word_size(), BIT4_X);
	    arr_->set_word(addr_, 0, xxx);
      } else {
	    arr_->set_word(addr_, 0, value);
      }
}

bool vvp_array_port_store(vvp_net_t*net, const vvp_vector4_t&value)
{
      vvp_fun_arrayport*port = dynamic_cast<vvp_fun_arrayport*>(net->fun);
      if (port == 0)
	    return false;

      port->store_word(value);
      return true;
}

/* A fixed-array read port carries the element's declared run-time type. This
 * matters for object arrays (including arrays of virtual interfaces): routing
 * an object word through get_word(vec4) both loses the handle and asks the
 * object-backed darray for an unsupported conversion. Keep the dispatch in one
 * place so address changes and word-change notifications use identical
 * semantics for static and automatic ports. */
static void send_array_port_word_(vvp_array_t array, vvp_net_t*net,
				  unsigned long address,
				  vvp_context_t context,
                                  vvp_context_t storage_context = nullptr)
{
      if (vpi_array_is_real(array)) {
	    net->send_real(array->get_word_r(address), context);
      } else if (vpi_array_is_string(array)) {
	    net->send_string(array->get_word_str(address), context);
      } else if (vpi_array_is_object(array)) {
	    vvp_object_t value;
	    vthread_ref_ctx_save saved;
	    if (storage_context)
		  vthread_push_ref_context(storage_context, &saved);
	    array->get_word_obj(address, value);
	    if (storage_context)
		  vthread_pop_ref_context(&saved);
	    net->send_object(value, context);
      } else {
	    net->send_vec4(array->get_word(address), context);
      }
}

// A struct projection uses a constant port on the storage's activation.
// Its consumers may live in separate, nested automatic activations.
class vvp_fun_arrayport_object : public vvp_fun_arrayport {
    public:
      vvp_fun_arrayport_object(vvp_array_t mem, vvp_net_t*net, unsigned addr)
      : vvp_fun_arrayport(mem, net, addr), scope_(mem->word_context_scope()) { }

      void check_word_change(unsigned long addr) override
      {
            if (addr != addr_)
                  return;
            vvp_context_t source = scope_
                  ? vthread_get_wt_context_for_scope(scope_) : nullptr;
            if (!scope_ || source)
                  send_array_port_word_(arr_, net_, addr_, source, source);
      }

      void seed(vvp_context_t consumer)
      {
            if (!scope_) {
                  if (!consumer)
                        send_array_port_word_(arr_, net_, addr_, nullptr);
                  return;
            }
            vvp_context_t source =
                  vthread_recover_stacked_context_for_scope(consumer, scope_);
            if (source)
                  send_array_port_word_(arr_, net_, addr_, consumer, source);
      }

    private:
      __vpiScope*scope_;
};

void array_object_port_seed(vvp_net_t*net, vvp_context_t consumer)
{
      static_cast<vvp_fun_arrayport_object*>(net->fun)->seed(consumer);
}

class vvp_fun_arrayport_sa  : public vvp_fun_arrayport {

    public:
      explicit vvp_fun_arrayport_sa(vvp_array_t mem, vvp_net_t*net);
      explicit vvp_fun_arrayport_sa(vvp_array_t mem, vvp_net_t*net, long addr);
      vvp_fun_arrayport_sa(vvp_array_t mem, vvp_net_t*net, bool negedge);
      ~vvp_fun_arrayport_sa() override;

      void check_word_change(unsigned long addr) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;

    private:
      bool write_port_;
      bool negedge_;
      bool clock_seen_;
      vvp_bit4_t clock_;
      vvp_bit4_t enable_;
      vvp_vector4_t data_;
};

vvp_fun_arrayport_sa::vvp_fun_arrayport_sa(vvp_array_t mem, vvp_net_t*net)
: vvp_fun_arrayport(mem, net), write_port_(false), negedge_(false),
  clock_seen_(false), clock_(BIT4_X), enable_(BIT4_X)
{
}

vvp_fun_arrayport_sa::vvp_fun_arrayport_sa(vvp_array_t mem, vvp_net_t*net, long addr)
: vvp_fun_arrayport(mem, net, addr), write_port_(false), negedge_(false),
  clock_seen_(false), clock_(BIT4_X), enable_(BIT4_X)
{
}

vvp_fun_arrayport_sa::vvp_fun_arrayport_sa(vvp_array_t mem, vvp_net_t*net,
					   bool negedge)
: vvp_fun_arrayport(mem, net), write_port_(true), negedge_(negedge),
  clock_seen_(false), clock_(BIT4_X), enable_(BIT4_X)
{
}

vvp_fun_arrayport_sa::~vvp_fun_arrayport_sa()
{
}

void vvp_fun_arrayport_sa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                     vvp_context_t)
{
      bool addr_valid_flag;

      switch (port.port()) {

	  case 0: // Address input
	    addr_valid_flag = vector4_to_value(bit, addr_);
	    if (! addr_valid_flag)
		  addr_ = arr_->get_size();
	    send_array_port_word_(arr_, port.ptr(), addr_, 0);

	    break;

	  case 1: { // Write clock
	    assert(write_port_);
	    assert(bit.size() == 1);
	    vvp_bit4_t previous = clock_;
	    clock_ = bit.value(0);
	    if (!clock_seen_) {
		  clock_seen_ = true;
		  break;
	    }

	    int wanted_edge = negedge_ ? -1 : 1;
	    if (edge(previous, clock_) != wanted_edge)
		  break;
	    if (enable_ != BIT4_1 || addr_ >= arr_->get_size()
		|| data_.size() == 0)
		  break;

	      // The source assignment is nonblocking in synthesized clocked
	      // logic. Capture address/data now and apply the store in NBA.
	    schedule_assign_array_word(arr_, addr_, 0, data_, 0);
	    break;
      }

	  case 2: // Write enable
	    assert(write_port_);
	    assert(bit.size() == 1);
	    enable_ = bit.value(0);
	    break;

	  case 3: // Write data
	    assert(write_port_);
	    data_ = bit;
	    break;

	  default:
	    assert(0);
      }
}

void vvp_fun_arrayport_sa::check_word_change(unsigned long addr)
{
      if (addr != addr_) return;
      send_array_port_word_(arr_, net_, addr_, 0);
}

class vvp_fun_arrayport_aa  : public vvp_fun_arrayport, public automatic_hooks_s {

    public:
      explicit vvp_fun_arrayport_aa(__vpiScope*context_scope, vvp_array_t mem, vvp_net_t*net);
      explicit vvp_fun_arrayport_aa(__vpiScope*context_scope, vvp_array_t mem, vvp_net_t*net, long addr);
      ~vvp_fun_arrayport_aa() override;

      void alloc_instance(vvp_context_t context) override;
      void reset_instance(vvp_context_t context) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override;
#endif

      void check_word_change(unsigned long addr) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;

    private:
      void check_word_change_(unsigned long addr, vvp_context_t context);

      __vpiScope*context_scope_;
      unsigned context_idx_;
};

vvp_fun_arrayport_aa::vvp_fun_arrayport_aa(__vpiScope*context_scope, vvp_array_t mem, vvp_net_t*net)
: vvp_fun_arrayport(mem, net), context_scope_(context_scope)
{
      context_idx_ = vpip_add_item_to_context(this, context_scope);
}

vvp_fun_arrayport_aa::vvp_fun_arrayport_aa(__vpiScope*context_scope, vvp_array_t mem, vvp_net_t*net, long addr)
: vvp_fun_arrayport(mem, net, addr), context_scope_(context_scope)
{
      context_idx_ = vpip_add_item_to_context(this, context_scope);
}

vvp_fun_arrayport_aa::~vvp_fun_arrayport_aa()
{
}

void vvp_fun_arrayport_aa::alloc_instance(vvp_context_t context)
{
      unsigned long*addr = new unsigned long;
      vvp_set_context_item(context, context_idx_, addr);

      *addr = addr_;
}

void vvp_fun_arrayport_aa::reset_instance(vvp_context_t context)
{
      unsigned long*addr = static_cast<unsigned long*>
            (vvp_get_context_item(context, context_idx_));

      *addr = addr_;
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_arrayport_aa::free_instance(vvp_context_t context)
{
      unsigned long*addr = static_cast<unsigned long*>
            (vvp_get_context_item(context, context_idx_));
      delete addr;
}
#endif

void vvp_fun_arrayport_aa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                     vvp_context_t context)
{
      if (context) {
            unsigned long*addr = static_cast<unsigned long*>
                  (vvp_get_context_item(context, context_idx_));

            bool addr_valid_flag;

            switch (port.port()) {

		case 0: // Address input
		  addr_valid_flag = vector4_to_value(bit, *addr);
		  if (! addr_valid_flag) *addr = arr_->get_size();
		  send_array_port_word_(arr_, port.ptr(), *addr, context);
		  break;

                default:
                  fprintf(stdout, "XXXX write ports not implemented.\n");
                  assert(0);
            }
      } else {
            context = context_scope_->live_contexts;
            while (context) {
                  recv_vec4(port, bit, context);
                  context = vvp_get_next_context(context);
            }
      }
}

void vvp_fun_arrayport_aa::check_word_change_(unsigned long addr,
                                              vvp_context_t context)
{
      const unsigned long*port_addr = static_cast<unsigned long*>
            (vvp_get_context_item(context, context_idx_));

      if (addr != *port_addr)
	    return;
      send_array_port_word_(arr_, net_, addr, context);
}

void vvp_fun_arrayport_aa::check_word_change(unsigned long addr)
{
      if (arr_->automatic_storage) {
            vvp_context_t context = vthread_get_wt_context_for_scope(context_scope_);
            assert(context);
            vthread_ref_ctx_save saved;
            vthread_push_ref_context(context, &saved);
            check_word_change_(addr, context);
            vthread_pop_ref_context(&saved);
      } else {
            vvp_context_t context = context_scope_->live_contexts;
            while (context) {
                  check_word_change_(addr, context);
                  context = vvp_get_next_context(context);
            }
      }
}

static void array_attach_port(vvp_array_t array, vvp_fun_arrayport*fun,
                              bool propagate_default)
{
      assert(fun->next_ == 0);
      fun->next_ = array->ports_;
      array->ports_ = fun;
      if (propagate_default && !array->automatic_storage &&
          (array->vals4 || array->vals)) {
	      /* propagate initial values for variable arrays */
	    if (vpi_array_is_real(array)) {
		  schedule_init_propagate(fun->net_, 0.0);
	    } else if (vpi_array_is_string(array)) {
		  schedule_init_propagate(fun->net_, std::string());
	    } else if (vpi_array_is_object(array)) {
		  schedule_init_propagate(fun->net_, vvp_object_t());
	    } else {
		  vvp_bit4_t init;
		  if (array->vals4)
		      init = BIT4_X;
		  else
		      init = BIT4_0;
		  vvp_vector4_t tmp(array->vals_width, init);
		  schedule_init_propagate(fun->net_, tmp);
	    }
      }
}

class array_word_value_callback : public value_callback {
    public:
      inline explicit array_word_value_callback(p_cb_data data, long addr)
      : value_callback(data), word_addr(addr)
      { }

    public:
      long word_addr;
};

/* Object elements (class handles, virtual interfaces, object-backed structs)
   compare by stored object identity/value, not by the rendered text. */
class object_array_word_value_callback : public array_word_value_callback {
    public:
      explicit object_array_word_value_callback(p_cb_data data, long addr,
                                                __vpiArray*array)
      : array_word_value_callback(data, addr), array_(array),
        previous_(word_object_(array, addr))
      { }

      bool test_value_callback_ready() override
      {
	    if (!array_ || word_addr < 0
		|| (uint64_t)word_addr >= array_->get_size())
		  return true;
	    vvp_object_t current;
	    array_->get_word_obj((unsigned)word_addr, current);
	    if (vvp_object_value_equal(previous_, current))
	      return false;
	    previous_ = current.value_copy_element();
	    return true;
      }

    private:
      static vvp_object_t word_object_(__vpiArray*array, long addr)
      {
	    vvp_object_t obj;
	    if (array && addr >= 0 && (uint64_t)addr < array->get_size())
	      array->get_word_obj((unsigned)addr, obj);
	    return obj.value_copy_element();
      }

      __vpiArray*const array_;
      vvp_object_t previous_;
};

void __vpiArray::attach_toggle_point(vvp_toggle_point* point)
{
      toggle_point = point;
      if (!automatic_storage) return;
      if (vals4) {
            static_cast<vvp_vector4array_aa*>(vals4)->set_toggle_point(point);
      } else if (vals) {
            if (auto*storage = dynamic_cast<vvp_fixed_darray_aa*>(vals))
                  storage->set_toggle_point(point);
      }
}

void __vpiArray::sample_toggle_word_(unsigned address,
                                    const vvp_vector4_t*word)
{
      if (!toggle_point || address >= get_size()) return;
      unsigned width = get_word_size();
      if (!width) return;
      vvp_vector4_t value;
      if (word) value = *word;
      else value = get_word((unsigned)address);
      unsigned base = (unsigned)address * width;
      if (base >= toggle_point->seen_zero.size()) return;
      unsigned limit = width;
      if (base + limit > toggle_point->seen_zero.size())
	    limit = toggle_point->seen_zero.size() - base;
      for (unsigned bit = 0; bit < limit && bit < value.size(); bit += 1)
	    toggle_point->sample(base + bit, value.value(bit));
}

void __vpiArray::notify_word_change_(unsigned long addr, vvp_context_t frame,
                                    const vvp_vector4_t*sample)
{
      bool has_toggle_point = toggle_point != nullptr;
      for (__vpiArray*view : value_views_)
	    if (view->toggle_point) {
		  has_toggle_point = true;
		  break;
	    }
      if (has_toggle_point && addr < get_size()) {
	    vvp_vector4_t visible;
	    if (sample) visible = *sample;
	    else visible = get_word((unsigned)addr);
	    if (value_views_.empty()) {
		  if (toggle_point)
			sample_toggle_word_((unsigned)addr, &visible);
	    } else {
		  for (__vpiArray*view : value_views_)
			if (view->toggle_point)
			      view->sample_toggle_word_((unsigned)addr, &visible);
	    }
      }
      if (!word_ref_relays_.empty() && addr < get_size()) {
            auto range = word_ref_relays_.equal_range(static_cast<unsigned>(addr));
            if (range.first != range.second) {
                  /* A callback may detach a relay during dispatch. Its net
                   * stays alive with a null functor until deferred reclamation. */
                  std::vector<vvp_net_t*> probes;
                  uint64_t generation = frame ? vthread_context_generation(frame) : 0;
                  for (auto cur = range.first; cur != range.second; ++cur) {
                        const word_ref_relay_t&ref = cur->second;
                        if (ref.frame == frame && ref.generation == generation)
                              probes.push_back(ref.relay);
                  }
                  if (!probes.empty()) {
                        if (sample) {
                              send_word_sample_(probes, &vvp_net_fun_t::recv_vec4, *sample);
                        } else {
                              vthread_ref_ctx_save saved;
                              vthread_push_ref_context(frame, &saved);
                              send_word_to_probes_(this, static_cast<unsigned>(addr), probes);
                              vthread_pop_ref_context(&saved);
                        }
                  }
            }
      }

      if (value_views_.empty()) {
            word_change_local_(addr);
            return;
      }

      for (__vpiArray*view : value_views_)
            view->word_change_local_(addr);
}

void __vpiArray::word_change(unsigned long addr)
{
      __vpiArray*owner = canonical_value_owner_();
      vvp_context_t frame = nullptr;
      if (!owner->word_ref_relays_.empty() && owner->automatic_storage)
            frame = vthread_get_wt_context_for_scope(owner->word_context_scope());
      owner->notify_word_change_(addr, frame);
}

void __vpiArray::word_change_local_(unsigned long addr)
{
      auto notify_ports = [this, addr]() {
            for (vvp_fun_arrayport*cur = ports_; cur; cur = cur->next_)
                  cur->check_word_change(addr);
      };
      if (ports_ && vpi_array_is_object(this)) {
            // All member projections observe one replacement, so a
            // derived event expression sees their new values together.
            vvp_event_source_guard_s update;
            notify_ports();
      } else {
            notify_ports();
      }

      const unsigned wildcard = static_cast<unsigned>(-1);
      for (word_edge_probe_t&probe : word_edge_probes_) {
	    if (probe.addr == wildcard) {
		  probe.wildcard_state = !probe.wildcard_state;
		  vvp_vector4_t changed(1, probe.wildcard_state
					 ? BIT4_1 : BIT4_0);
		  probe.probe->fun->recv_vec4(vvp_net_ptr_t(probe.probe, 0),
					       changed, 0);
	    } else if (probe.addr == addr) {
		  send_word_to_edge_probe_(this, (unsigned)addr, probe.probe);
	    }
      }

	// Run callbacks attached to the array itself.
      struct __vpiCallback *next = vpi_callbacks;
      struct __vpiCallback *prev = 0;

      while (next) {
	    array_word_value_callback*cur = dynamic_cast<array_word_value_callback*>(next);
	    value_callback*vcb = cur;
	    if (!vcb) vcb = dynamic_cast<value_callback*>(next);
	    if (!vcb) {
		  prev = next;
		  next = next->next;
		  continue;
	    }
	    next = vcb->next;

	      // Skip callbacks that are not for me. -1 is for every element.
	    if (cur && cur->word_addr != (long)addr && cur->word_addr != -1) {
		  prev = vcb;
		  continue;
	    }

	      // For whole array callbacks we need to set the index.
	    if (cur && cur->word_addr == -1) {
		  vcb->cb_data.index = (PLI_INT32) ((int)addr +
						    first_addr.get_value());
	    }

	    if (vcb->cb_data.cb_rtn != 0) {
		  if (vcb->test_value_callback_ready()) {
			if (vcb->cb_data.value
			    && vcb->cb_data.value->format != vpiSuppressVal) {
			      __vpiArrayPackedView*view =
			            dynamic_cast<__vpiArrayPackedView*>(vcb->cb_data.obj);
			      vpiHandle changed_word = word_handle((unsigned)addr);
			      if (view)
			            view->vpi_get_value(vcb->cb_data.value);
			      else if (changed_word)
				    changed_word->vpi_get_value(vcb->cb_data.value);
			      else
				    vcb->cb_data.value->format = vpiSuppressVal;
			}

			callback_execute(vcb);
		  }

		  prev = vcb;

	    } else if (prev == 0) {

		  vpi_callbacks = next;
		  vcb->next = 0;
		  delete vcb;

	    } else {
		  assert(prev->next == vcb);
		  prev->next = next;
		  vcb->next = 0;
		  delete vcb;
	    }
      }
}

class array_resolv_list_t : public resolv_list_s {

    public:
      explicit array_resolv_list_t(char*lab) : resolv_list_s(lab) {
	    array = 0;
      }

      vvp_array_t*array;
      bool resolve(bool mes) override;

    private:
};

bool array_resolv_list_t::resolve(bool mes)
{
      *array = array_find(label());
      if (*array == 0) {
	    assert(!mes);
	    return false;
      }
      return true;
}

class array_port_resolv_list_t : public resolv_list_s {

    public:
      explicit array_port_resolv_list_t(char* lab, bool use_addr__,
					int64_t addr__, bool write_port__ = false,
					bool negedge__ = false,
                                        bool object_word__ = false);

      __vpiScope*context_scope;
      vvp_net_t*ptr;
      bool use_addr;
      int64_t addr;
      bool write_port;
      bool negedge;
      bool object_word;
      bool resolve(bool mes) override;

    private:
};

array_port_resolv_list_t::array_port_resolv_list_t(char *lab, bool use_addr__,
						   int64_t addr__, bool write_port__,
						   bool negedge__, bool object_word__)
: resolv_list_s(lab), use_addr(use_addr__), addr(addr__),
  write_port(write_port__), negedge(negedge__), object_word(object_word__)
{
      __vpiScope*owner = vpip_peek_context_scope();
      context_scope = owner && owner->has_automatic_context() ? owner : 0;
      ptr = new vvp_net_t;
}

bool array_port_resolv_list_t::resolve(bool mes)
{
      vvp_array_t mem = array_find(label());
      if (mem == 0) {
            if (object_word && mes) {
                  fprintf(stderr, "unresolved .struct/leaf array %s\n", label());
                  compile_errors += 1;
                  return true;
            }
	    assert(mem || !mes);
	    return false;
      }

      // A fixed word's net can feed probes in several scopes. Its storage
      // determines the context, while a variable address belongs to its
      // particular reader and retains that reader's context.
      if (use_addr)
            context_scope = mem->word_context_scope();

      vvp_fun_arrayport*fun;
      if (object_word) {
            if (!vpi_array_is_object(mem) || addr < 0
                || static_cast<uint64_t>(addr) >= mem->get_size()) {
                  fprintf(stderr, "invalid .struct/leaf object array or word %s[%lld]\n",
                          label(), static_cast<long long>(addr));
                  compile_errors += 1;
                  return true;
            }
            fun = new vvp_fun_arrayport_object(mem, ptr, static_cast<unsigned>(addr));
      } else if (write_port) {
	    // Synthesizable storage belongs to a static module/interface scope.
	    // Keep an explicit boundary instead of sharing write-port state across
	    // live instances of an automatic scope.
	    assert(!context_scope);
	    assert(!use_addr);
	    fun = new vvp_fun_arrayport_sa(mem, ptr, negedge);
      } else if (use_addr)
            if (context_scope)
                  fun = new vvp_fun_arrayport_aa(context_scope, mem, ptr,
                                                 static_cast<long>(addr));
            else
                  fun = new vvp_fun_arrayport_sa(mem, ptr, static_cast<long>(addr));
      else
            if (context_scope)
                  fun = new vvp_fun_arrayport_aa(context_scope, mem, ptr);
            else
                  fun = new vvp_fun_arrayport_sa(mem, ptr);
      ptr->fun = fun;

      // A struct projection seeds its port from the selected storage.
      array_attach_port(mem, fun, !object_word);

      return true;
}

class array_word_part_callback : public array_word_value_callback {
    public:
      explicit array_word_part_callback(p_cb_data data, long addr);
      ~array_word_part_callback() override;

      array_word_part_callback(const array_word_part_callback&) = delete;
      array_word_part_callback& operator=(const array_word_part_callback&) = delete;

      bool test_value_callback_ready(void) override;

    private:
      char*value_bits_;
};

array_word_part_callback::array_word_part_callback(p_cb_data data, long addr)
: array_word_value_callback(data, addr)
{
	// Get the initial value of the part, to use as a reference.
      s_vpi_value tmp_value;
      tmp_value.format = vpiBinStrVal;
      data->obj->vpi_get_value(&tmp_value);

      unsigned width = ::vpi_get(vpiSize, data->obj);
      value_bits_ = new char[width+1];

      memcpy(value_bits_, tmp_value.value.str, width);
      value_bits_[width] = 0;
}

array_word_part_callback::~array_word_part_callback()
{
      delete[]value_bits_;
}

bool array_word_part_callback::test_value_callback_ready(void)
{
	// Get a reference value that can be used to compare with an
	// updated value.
      s_vpi_value tmp_value;
      tmp_value.format = vpiBinStrVal;
      cb_data.obj->vpi_get_value(&tmp_value);

      unsigned width = ::vpi_get(vpiSize, cb_data.obj);
      if (memcmp(value_bits_, tmp_value.value.str, width) == 0)
	    return false;

      memcpy(value_bits_, tmp_value.value.str, width);
      return true;

}

/*
 * A runtime container is notified through its declaring object signal. One
 * class object may own many containers, so every mutation wakes every
 * element callback attached to that root. Keep a natural-format snapshot
 * and suppress callbacks whose particular element did not change.
 */
class runtime_array_word_value_callback : public value_callback {
    public:
      explicit runtime_array_word_value_callback(p_cb_data data)
      : value_callback(data)
      {
	    snapshot_(false);
      }

      bool test_value_callback_ready(void) override
      {
	    return snapshot_(true);
      }

    private:
      bool snapshot_(bool compare)
      {
	    s_vpi_value natural = {};
	    natural.format = vpiObjTypeVal;
	    cb_data.obj->vpi_get_value(&natural);

	    if (natural.format == vpiSuppressVal) {
		  bool changed = !compare || value_kind_ != vpiSuppressVal;
		  value_kind_ = vpiSuppressVal;
		  text_value_.clear();
		  return changed;
	    }

	    if (natural.format == vpiRealVal) {
		  bool changed = !compare || value_kind_ != vpiRealVal
			      || natural.value.real != real_value_;
		  real_value_ = natural.value.real;
		  value_kind_ = vpiRealVal;
		  return changed;
	    }

	    if (natural.format == vpiObjTypeVal) {
		  const void*next_raw = natural.value.misc;
		  vvp_object_t next_object(
			reinterpret_cast<vvp_object*>(const_cast<void*>(next_raw)));
		  s_vpi_value text = {};
		  text.format = vpiBinStrVal;
		  cb_data.obj->vpi_get_value(&text);
		  std::string next_text = text.value.str ? text.value.str : "";
		  bool object_changed =
			!vvp_object_value_equal(object_value_, next_object);
		  if (object_changed && next_text == text_value_) {
			const vvp_cobject*prev =
			      object_value_.peek<vvp_cobject>();
			const vvp_cobject*curr = next_object.peek<vvp_cobject>();
			auto is_value_struct = [](const vvp_cobject*obj) {
			      return obj && obj->get_defn()
				    && (obj->get_defn()->is_struct_type()
					|| obj->get_defn()->is_union_type());
			};
			/* A nil unpacked-struct element renders as the default value.
			   Assigning that same default value replaces the nil with a
			   real object, but the value did not change. */
			if ((object_value_.test_nil() && is_value_struct(curr))
			    || (next_object.test_nil() && is_value_struct(prev)))
			      object_changed = false;
		  }
		  bool changed = !compare || value_kind_ != vpiObjTypeVal
			      || object_changed
			      || next_text != text_value_;
		  object_value_ = next_object.value_copy_element();
		  value_kind_ = vpiObjTypeVal;
		  text_value_ = next_text;
		  return changed;
	    }

	    s_vpi_value text = {};
	    if (natural.format == vpiStringVal) {
		  text.format = vpiStringVal;
	    } else {
		  text.format = vpiBinStrVal;
	    }
	    cb_data.obj->vpi_get_value(&text);
	    std::string next = text.value.str ? text.value.str : "";
	    bool changed = !compare || value_kind_ != text.format
			 || next != text_value_;
	    value_kind_ = text.format;
	    text_value_ = next;
	    return changed;
      }

      int value_kind_ = vpiSuppressVal;
      double real_value_ = 0.0;
      vvp_object_t object_value_;
      std::string text_value_;
};

value_callback*vpip_array_word_change_target(p_cb_data data, vpiHandle target)
{
      struct __vpiArray*parent = 0;
      array_word_value_callback*cbh = 0;
      if (__vpiDarrayVthrW*dword = dynamic_cast<__vpiDarrayVthrW*>(target)) {
	    __vpiDarrayVar*base = dword->container();
	    vvp_fun_signal_base*fun = base ? base->get_callback_functor() : 0;
	    if (!fun) {
		  fprintf(stderr, "vpi error: cannot attach value-change "
			  "callback to this dynamic-array word.\n");
		  return 0;
	    }
	    value_callback*runtime_cbh =
		  new runtime_array_word_value_callback(data);
	    fun->add_vpi_callback(runtime_cbh);
	    return runtime_cbh;
      }
      if (const struct __vpiArrayWord*word = array_var_word_from_handle(target)) {
	    __vpiArrayBase*base = word->get_parent();
	    parent = dynamic_cast<__vpiArray*>(base);
	    if (!parent) {
		  vvp_fun_signal_base*fun = base->get_callback_functor();
		  if (!fun) {
			fprintf(stderr, "vpi error: cannot attach value-change "
				"callback to this runtime-container word.\n");
			return 0;
		  }
		  value_callback*runtime_cbh =
			new runtime_array_word_value_callback(data);
		  fun->add_vpi_callback(runtime_cbh);
		  return runtime_cbh;
	    }
	    unsigned addr = word->get_index();
	    if (vpi_array_is_object(parent))
	      cbh = new object_array_word_value_callback(data, addr, parent);
	    else
	      cbh = new array_word_value_callback(data, addr);

	  } else if (struct __vpiArrayVthrA*tword = dynamic_cast<__vpiArrayVthrA*>(target)) {
	    parent = tword->array;
	    if (vpi_array_is_object(parent))
	      cbh = new object_array_word_value_callback(data, tword->address,
							 parent);
	    else
	      cbh = new array_word_value_callback(data, tword->address);

	  } else if (struct __vpiArrayVthrAPV*apvword = dynamic_cast<__vpiArrayVthrAPV*>(target)) {
	    parent = apvword->array;
	    cbh = new array_word_part_callback(data, apvword->word_sel);

	  } else if (struct __vpiArrayPackedView*packed =
	             dynamic_cast<__vpiArrayPackedView*>(target)) {
	    parent = packed->array;
	    cbh = new array_word_part_callback(data, packed->word);
      }

      assert(cbh);
      assert(parent);
      cbh->next = parent->vpi_callbacks;
      parent->vpi_callbacks = cbh;

      return cbh;
}

value_callback*vpip_array_word_change(p_cb_data data)
{
      return vpip_array_word_change_target(data, data->obj);
}

value_callback*vpip_array_change_target(p_cb_data data, vpiHandle target)
{
      array_word_value_callback*cbh = new array_word_value_callback(data, -1);
      assert(target);

	struct __vpiArray*arr = dynamic_cast<__vpiArray*>(target);
	if (!arr) {
	      fprintf(stderr, "vpi error: canonical array callback target has "
		      "type code %d, expected vpiMemory.\n",
		      target->get_type_code());
	      delete cbh;
	      return 0;
	}
      cbh->next = arr->vpi_callbacks;
      arr->vpi_callbacks = cbh;
      return cbh;
}

value_callback* vpip_array_change(p_cb_data data)
{
      return vpip_array_change_target(data, data->obj);
}

void compile_array_port(char*label, char*array, char*addr)
{
      array_port_resolv_list_t*resolv_mem
	    = new array_port_resolv_list_t(array, false, 0);

      define_functor_symbol(label, resolv_mem->ptr);
      free(label);
	// Connect the port-0 input as the address.
      input_connect(resolv_mem->ptr, 0, addr);

      resolv_submit(resolv_mem);
}

void compile_array_port(char*label, char*array, char*addr,
			char*clock, char*enable, char*data, long negedge)
{
      array_port_resolv_list_t*resolv_mem =
	    new array_port_resolv_list_t(array, false, 0, true, negedge != 0);

      define_functor_symbol(label, resolv_mem->ptr);
      free(label);
	// Address, clock, scalar write enable and packed write data.
      input_connect(resolv_mem->ptr, 0, addr);
      input_connect(resolv_mem->ptr, 1, clock);
      input_connect(resolv_mem->ptr, 2, enable);
      input_connect(resolv_mem->ptr, 3, data);

      resolv_submit(resolv_mem);
}

void compile_array_port(char*label, char*array, long addr)
{
      array_port_resolv_list_t*resolv_mem
	    = new array_port_resolv_list_t(array, true, addr);

      define_functor_symbol(label, resolv_mem->ptr);
      free(label);

      resolv_submit(resolv_mem);
}

vvp_net_t*compile_array_object_port(char*array, unsigned addr)
{
      auto*resolv_mem = new array_port_resolv_list_t(
            array, true, addr, false, false, true);
      vvp_net_t*net = resolv_mem->ptr;
      resolv_submit(resolv_mem);
      return net;
}

void compile_array_alias(char*label, char*name, char*src)
{
      vvp_array_t mem = array_find(src);
      assert(mem);

      struct __vpiArray*obj = new __vpiArray;

      obj->scope = vpip_peek_current_scope();
      obj->name  = vpip_name_string(name);
      obj->array_count = mem->array_count;
      obj->signed_flag = mem->signed_flag;

	// Need to set an accurate range of addresses.
      obj->first_addr = mem->first_addr;
      obj->last_addr  = mem->last_addr;
      obj->swap_addr = mem->swap_addr;

      obj->msb = mem->msb;
      obj->lsb = mem->lsb;

	// Share the words with the source array.
      obj->nets = mem->nets;
      obj->vals4 = mem->vals4;
      obj->vals  = mem->vals;
      obj->vals_width = mem->vals_width;
      obj->vals_words = mem->vals_words;
      obj->value_kind = mem->value_kind;
      obj->integer_array = mem->integer_array;
      obj->automatic_storage = mem->automatic_storage;
      obj->packed_ranges = mem->packed_ranges;
	/* The canonical owner applies this metadata to shared word storage, but
	 * retain it on every VPI alias as well for consistent introspection. */
      obj->element_container_layout_ =
	    mem->canonical_value_owner_()->element_container_layout_;
      obj->element_defn_ = mem->canonical_value_owner_()->element_defn_;
      obj->value_owner_ = mem->canonical_value_owner_();
      obj->value_owner_->value_views_.push_back(obj);
      obj->toggle_coverage_declaration = name && *name;

      obj->ports_ = 0;
      obj->vpi_callbacks = 0;

      assert(array_table);
      assert(!array_find(label));
      array_table->sym_set_value(label, obj);
      compile_resolve_pending_label(label);

      compile_vpi_symbol(label, obj);
      vpip_attach_to_current_scope(obj);

      free(label);
      free(name);
      free(src);
}

/* The array and canonical word a constant word handle names, for the
   driver and load index (37.16, 37.21): an &A<label,addr> handle, a
   variable array word or a word of a net array. */
bool vpip_array_word_of(vpiHandle ref, vpiHandle&array, unsigned&word)
{
      if (__vpiArrayVthrA*obj = dynamic_cast<__vpiArrayVthrA*>(ref)) {
	    if (obj->address_handle || !obj->array) return false;
	    array = obj->array;
	    word = obj->address;
	    return true;
      }
      if (__vpiArrayWord*obj = array_var_word_from_handle(ref)) {
	    array = dynamic_cast<__vpiHandle*>(obj->get_parent());
	    word = obj->get_index();
	    return array != 0;
      }
      __vpiSignal*sig = dynamic_cast<__vpiSignal*>(ref);
      if (!sig || !sig->is_netarray) return false;
      __vpiArray*arr = dynamic_cast<__vpiArray*>(sig->within.parent);
      for (unsigned idx = 0; arr && arr->nets && idx < arr->get_size(); idx += 1)
	    if (arr->nets[idx] == ref) {
		  array = arr;
		  word = idx;
		  return true;
	    }
      return false;
}

/* Return the parent word object for an &A operand. A constant address
   resolves to the array's own word object; a variable address remains
   the live &A handle, which already answers vpiParent/vpiIndex/value. */
vpiHandle vpip_array_word_handle(vpiHandle ref)
{
      __vpiArrayVthrA*obj = dynamic_cast<__vpiArrayVthrA*>(ref);
      if (!obj || !obj->array)
	    return nullptr;
      if (obj->address_handle)
	    return obj;
      if (obj->address >= obj->array->get_size())
	    return nullptr;
      return obj->array->word_handle(obj->address);
}

/*
 * &A<label,addr>
 * This represents a VPI handle for an addressed array. This comes
 * from expressions like "label[addr]" where "label" is the array and
 * "addr" is the canonical address of the desired word.
 */
vpiHandle vpip_make_vthr_A(char*label, unsigned addr)
{
      struct __vpiArrayVthrA*obj = new __vpiArrayVthrA;

      array_resolv_list_t*resolv_mem
	    = new array_resolv_list_t(label);

      resolv_mem->array = &obj->array;
      resolv_submit(resolv_mem);

      obj->address_handle = 0;
      obj->address = addr;

      return obj;
}

/*
 * &A<label,symbol>
 * This represents a VPI handle for an addressed word, where the
 * word address is calculated from the VPI object that symbol
 * represents. The expression that leads to this looks like label[symbol].
 */
vpiHandle vpip_make_vthr_A(char*label, char*symbol)
{
      struct __vpiArrayVthrA*obj = new __vpiArrayVthrA;

      array_resolv_list_t*resolv_mem
	    = new array_resolv_list_t(label);

      resolv_mem->array = &obj->array;
      resolv_submit(resolv_mem);

      obj->address_handle = 0;
      compile_vpi_lookup(&obj->address_handle, symbol);
      obj->address = 0;

      return obj;
}

vpiHandle vpip_make_vthr_A(char*label, vpiHandle handle)
{
      struct __vpiArrayVthrA*obj = new __vpiArrayVthrA;

      array_resolv_list_t*resolv_mem
	    = new array_resolv_list_t(label);

      resolv_mem->array = &obj->array;
      resolv_submit(resolv_mem);

      obj->address_handle = handle;
      obj->address = 0;

      return obj;
}

vpiHandle vpip_make_vthr_APV(char*label, unsigned index, unsigned bit, unsigned wid)
{
      struct __vpiArrayVthrAPV*obj = new __vpiArrayVthrAPV;

      array_resolv_list_t*resolv_mem
	    = new array_resolv_list_t(label);

      resolv_mem->array = &obj->array;
      resolv_submit(resolv_mem);

      obj->word_sel = index;
      obj->part_bit = bit;
      obj->part_wid = wid;

      return obj;
}

void vpip_bind_part_typespec(vpiHandle item, char*label)
{
      if (auto*part = dynamic_cast<__vpiPV*>(item)) {
	    compile_packed_typespec_ref(&part->typespec, label, part->width);
      } else if (auto*array_part = dynamic_cast<__vpiArrayVthrAPV*>(item)) {
	    compile_packed_typespec_ref(&array_part->typespec, label, array_part->part_wid);
      } else if (vpip_bind_item_typespec(item, label)) {
      } else {
	    fprintf(stderr, "vvp: packed typespec %s requires a part-select handle\n", label);
	    compile_errors += 1;
	    free(label);
      }
}

void compile_array_cleanup(void)
{
      delete array_table;
      array_table = 0;
}

#ifdef CHECK_WITH_VALGRIND
void memory_delete(vpiHandle item)
{
      struct __vpiArray*arr = static_cast<struct __vpiArray*>(item);
      if (arr->vals_words) delete [] (arr->vals_words-1);

//      if (arr->vals4) {}
// Delete the individual words?
// constant_delete(handle)?
      delete arr->vals4;

//      if (arr->vals) {}
// Delete the individual words?
// constant_delete(handle)?
      delete arr->vals;

      if (arr->nets) {
	    for (unsigned idx = 0; idx < arr->get_size(); idx += 1) {
		  if (struct __vpiSignal*sig =
		      dynamic_cast<__vpiSignal*>(arr->nets[idx])) {
// Delete the individual words?
			constant_delete(sig->id.index);
		    /* These should only be the real words. */
		  } else {
			assert(arr->nets[idx]->get_type_code() ==
			       vpiRealVar);
			struct __vpiRealVar *sigr = static_cast<struct __vpiRealVar *>
			                            (arr->nets[idx]);
			constant_delete(sigr->id.index);
// Why are only the real words still here?
			delete arr->nets[idx];
		  }
	    }
	    free(arr->nets);
      }

      while (arr->vpi_callbacks) {
	    struct __vpiCallback*tmp = arr->vpi_callbacks->next;
	    delete arr->vpi_callbacks;
	    arr->vpi_callbacks = tmp;
      }
      for (auto&item : arr->packed_force_callbacks_)
            delete item.cb;
      arr->packed_force_callbacks_.clear();
      for (auto&item : arr->packed_views)
            delete item.second;
      arr->packed_views.clear();
      delete arr;
}

void A_delete(vpiHandle item)
{
      struct __vpiArrayVthrA*obj = static_cast<struct __vpiArrayVthrA*>(item);
      if (obj->address_handle) {
	    switch (obj->address_handle->get_type_code()) {
		case vpiMemoryWord:
		  if (vpi_get(_vpiFromThr, obj->address_handle) == _vpi_at_A) {
			A_delete(obj->address_handle);
		  }
		  break;
		case vpiBitSelect:
		case vpiPartSelect:
		case vpiIndexedPartSelect:
		  assert(vpi_get(_vpiFromThr, obj->address_handle) ==
		         _vpi_at_PV);
		  PV_delete(obj->address_handle);
		  break;
	    }
      }

      delete obj;
}

void APV_delete(vpiHandle item)
{
      struct __vpiArrayVthrAPV*obj = static_cast<struct __vpiArrayVthrAPV*>(item);
      delete obj;
}
#endif
