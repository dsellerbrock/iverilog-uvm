/*
 * Copyright (c) 2014-2025 Stephen Williams (steve@icarus.com)
 * Copyright (c) 2014 CERN
 * @author Maciej Suminski <maciej.suminski@cern.ch>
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

#include "array_common.h"
#include "vpi_priv.h"

vpiHandle __vpiArrayBase::vpi_array_base_iterate(int code)
{
    switch (code) {
        case vpiReg:
        case vpiMemoryWord:
	  // M12: SystemVerilog container elements iterate under
	  // vpiMember as well.
        case vpiMember: {
                struct __vpiArrayIterator*res;
                res = new __vpiArrayIterator;
                res->array = this;
                res->next = 0;
                return res;
        }
    }

    return 0;
}

void __vpiArrayBase::make_vals_words()
{
    unsigned needed = get_size();
    if (vals_words && vals_words_capacity >= needed)
          return;

    /*
     * A VPI word handle may outlive a queue resize or a class-owner
     * replacement. Grow by allocating a new handle block and retain the old
     * block: existing handles remain valid and continue to resolve their
     * positional index through this live parent. VPI handles are
     * simulator-lifetime objects, so the retired block has the same lifetime.
     */
    struct __vpiArrayWord*raw =
          new struct __vpiArrayWord[needed + 1];
    raw->parent = this;
    // Now point to word-0
    vals_words = raw + 1;
    vals_words_capacity = needed;

    struct __vpiArrayWord*words = vals_words;
    for (unsigned idx = 0 ; idx < needed ; idx += 1) {
            words[idx].word0 = words;
    }
}

vpiHandle __vpiArrayIterator::vpi_index(int)
{
      if (next >= array->get_size()) {
	    vpi_free_object(this);
	    return 0;
      }

      unsigned use_index = next;
      next += 1;

      return array->get_iter_index(this, use_index);
}

static int array_iterator_free_object(vpiHandle ref)
{
      struct __vpiArrayIterator*obj = dynamic_cast<__vpiArrayIterator*>(ref);
      delete obj;
      return 1;
}

__vpiHandle::free_object_fun_t __vpiArrayIterator::free_object_fun(void)
{ return &array_iterator_free_object; }

vpiHandle __vpiArrayIndex::vpi_iterate(int code)
{
    // TODO originally, __vpiArrayIndex is casted to __vpiDecConst and assigned
    // to res->index - seems like a bug to me

      if (code == vpiIndex) {
	    struct __vpiArrayIndex*res;
	    res = new __vpiArrayIndex;
	    res->index = index;         // see the comment above
	    res->done = 0;
	    return res;
      }
      return 0;
}

vpiHandle __vpiArrayIndex::vpi_index(int)
{
      if (done == 0) {
            done = 1;
            return index;
      }

      vpi_free_object(this);
      return 0;
}

static int array_index_free_object(vpiHandle ref)
{
      struct __vpiArrayIndex*obj = dynamic_cast<__vpiArrayIndex*>(ref);
      delete obj;
      return 1;
}

__vpiHandle::free_object_fun_t __vpiArrayIndex::free_object_fun(void)
{ return &array_index_free_object; }

char* __vpiArrayWord::as_word_t::vpi_get_str(int code)
{
      struct __vpiArrayWord*obj = array_var_word_from_handle(this);
      assert(obj);
      struct __vpiArrayBase*my_parent = obj->get_parent();
      return my_parent->get_word_str(obj, code);
}

void __vpiArrayWord::as_word_t::vpi_get_value(p_vpi_value vp)
{
      struct __vpiArrayWord*obj = array_var_word_from_handle(this);
      assert(obj);
      struct __vpiArrayBase*my_parent = obj->get_parent();
      return my_parent->get_word_value(obj, vp);
}

int __vpiArrayWord::as_word_t::get_type_code(void) const
{
      struct __vpiArrayWord*obj = array_var_word_from_handle(
            const_cast<__vpiArrayWord::as_word_t*>(this));
      assert(obj);
      __vpiArray*array = dynamic_cast<__vpiArray*>(obj->get_parent());
      if (array && array->is_virtual_interface_array())
            return vpiVirtualInterfaceVar;
      return vpiMemoryWord;
}

vpiHandle __vpiArrayWord::as_word_t::vpi_put_value(p_vpi_value vp, int flags)
{
      struct __vpiArrayWord*obj = array_var_word_from_handle(this);
      assert(obj);
      struct __vpiArrayBase*my_parent = obj->get_parent();
      my_parent->put_word_value(obj, vp, flags);
      return this;
}

/*
 * IEEE 1800-2023 37.17 details 5 and 18: vpi_iterate(vpiIndex) on a var
 * select returns the indices that select it, starting with its own. A
 * word of this (one-dimensional) array has exactly one: its vpiIndex.
 */
vpiHandle __vpiArrayWord::as_word_t::vpi_iterate(int code)
{
      if (code == vpiBit)
	    return vpip_array_word_bit_iter(this);
      if (code == vpiMember) {
	    vpiHandle members = vpip_array_word_member_iter(this);
	    if (members) return members;
      }
      if (code == vpiIndex) {
	    struct __vpiArrayWord*obj = array_var_word_from_handle(this);
	    assert(obj);
	    __vpiArray*array = dynamic_cast<__vpiArray*>(obj->get_parent());
	    if (array && array->is_multidim()) {
		  std::vector<vpiHandle> handles;
		  array->word_index_handles(obj->get_index(), handles);
		  vpiHandle*args = (vpiHandle*)malloc(handles.size()
						      * sizeof(vpiHandle));
		  std::copy(handles.begin(), handles.end(), args);
		  return vpip_make_iterator(handles.size(), args, true);
	    }
	    vpiHandle*args = (vpiHandle*)malloc(sizeof(vpiHandle));
	    args[0] = &obj->as_index;
	    return vpip_make_iterator(1, args, true);
      }
      return vpip_conn_iterate(code, this);
}

vpiHandle __vpiArrayWord::as_word_t::vpi_handle(int code)
{
      struct __vpiArrayWord*obj = array_var_word_from_handle(this);
      assert(obj);
      struct __vpiArrayBase*my_parent = obj->get_parent();

      switch (code) {

	  case vpiIndex:
	    return &(obj->as_index);

	  case vpiLeftRange:
	    return my_parent->get_left_range();

	  case vpiRightRange:
	    return my_parent->get_right_range();

	  case vpiParent:
	    return dynamic_cast<vpiHandle>(my_parent);

	  case vpiPrefix:
	    return my_parent->get_word_prefix();

	  case vpiTypespec:
	    if (__vpiArray*array = dynamic_cast<__vpiArray*>(my_parent)) {
		  vpiHandle spec = array->array_typespec;
		  for (unsigned idx = 0; spec &&
		       idx < array->unpacked_ranges.size(); idx += 1)
			spec = spec->vpi_handle(vpiElemTypespec);
		  if (spec) return spec;
		  return array->typespec;
	    }
	    if (__vpiDarrayVar*array = dynamic_cast<__vpiDarrayVar*>(my_parent))
		  return array->element_typespec;
	    return 0;

	  case vpiScope:
	    return my_parent->get_scope();

	  case vpiModule:
	    return vpip_module(my_parent->get_scope());
      }

      return 0;
}

void __vpiArrayWord::as_index_t::vpi_get_value(p_vpi_value vp)
{
      struct __vpiArrayWord*obj = array_var_index_from_handle(this);
      assert(obj);
      struct __vpiArrayBase*parent = obj->get_parent();

      assert(vp->format == vpiIntVal);
      vp->value.integer = parent->get_word_vpi_index(obj->get_index());
}

struct __vpiArrayWord*array_var_word_from_handle(vpiHandle ref)
{
      if (ref == 0)
	    return 0;
      const __vpiArrayWord::as_word_t*ptr = dynamic_cast<__vpiArrayWord::as_word_t*> (ref);
      if (ptr == 0)
	    return 0;

      return (struct __vpiArrayWord*)(ref);
}

struct __vpiArrayWord* array_var_index_from_handle(vpiHandle ref)
{
      if (ref == 0)
	    return 0;
      const __vpiArrayWord::as_index_t*ptr = dynamic_cast<__vpiArrayWord::as_index_t*> (ref);
      if (ptr == 0)
	    return 0;

      assert(sizeof(__vpiHandle) == sizeof(__vpiArrayWord::as_index_t));
      assert(sizeof(__vpiHandle) == sizeof(__vpiArrayWord::as_word_t));
      return (struct __vpiArrayWord*)(ref-1);
}
