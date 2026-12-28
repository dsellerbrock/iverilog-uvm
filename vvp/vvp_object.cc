/*
 * Copyright (c) 2012-2020 Stephen Williams (steve@icarus.com)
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

# include  "vvp_object.h"
# include  "vvp_darray.h"
# include  "vvp_net.h"
# include  "vthread.h"
# include  <iostream>
# include  <typeinfo>
# include  <utility>
# include  <set>
# include  <map>
# include  <unordered_set>
# include  <vector>
# include  <functional>
# include  <limits>
# include  <cstring>
# include  <cerrno>
# include  <climits>
# include  <algorithm>

using namespace std;

vvp_container_layout_t vvp_make_container_layout(
      vvp_container_layout_kind_t kind, bool queue_bound_known,
      uint64_t queue_max_size, const vvp_container_layout_t&element,
      unsigned packed_width, vvp_assoc_layout_t assoc_layout,
      bool queue_signed, bool queue_shortreal)
{
      return vvp_container_layout_t(new vvp_container_layout_s(
            kind, queue_bound_known, queue_max_size, element,
            packed_width, assoc_layout, queue_signed, queue_shortreal));
}

vvp_container_layout_t vvp_make_fixed_container_layout(
      int left, int right, vvp_fixed_leaf_kind_t leaf, unsigned width,
      const vvp_container_layout_t&child)
{
      return vvp_container_layout_t(new vvp_container_layout_s(
            left, right, leaf, width, child));
}

vvp_object_t vvp_make_fixed_array_value(
      const vvp_container_layout_t&layout)
{
      if (!layout || layout->kind != VVP_CONTAINER_FIXED)
            return vvp_object_t();
      const int64_t left = layout->fixed_left;
      const int64_t right = layout->fixed_right;
      const uint64_t count = static_cast<uint64_t>(
            left >= right ? left - right : right - left) + 1;
      if (layout->element && layout->element->kind == VVP_CONTAINER_FIXED) {
            vvp_darray_object*objects = new vvp_darray_object(count);
            for (uint64_t idx = 0; idx < count; idx += 1) {
                  vvp_object_t child = vvp_make_fixed_array_value(
                        layout->element);
                  if (child.test_nil())
                        return vvp_object_t();
                  objects->set_word(static_cast<unsigned>(idx), child);
            }
            objects->set_declared_container_layout(layout);
            return vvp_object_t(objects);
      }
      vvp_darray*array = 0;
      switch (layout->fixed_leaf) {
          case VVP_FIXED_BOOL:
            array = new vvp_darray_vec2(count, layout->fixed_width);
            break;
          case VVP_FIXED_LOGIC:
            array = new vvp_darray_vec4(count, layout->fixed_width);
            break;
          case VVP_FIXED_OBJECT:
            array = new vvp_darray_object(count);
            break;
          case VVP_FIXED_REAL:
            array = new vvp_darray_real(count);
            break;
          case VVP_FIXED_SHORTREAL:
            array = new vvp_darray_real(count, true);
            break;
          case VVP_FIXED_STRING:
            array = new vvp_darray_string(count);
            break;
      }
      if (!array)
            return vvp_object_t();
      array->set_declared_container_layout(layout);
      return vvp_object_t(array);
}

/* A fixed associative element uses numeric-low-first storage. A fixed
 * source already has that ordering; other container values and target-built
 * typed patterns are left-to-right. Make the positional conversion on the
 * copied value before source metadata is replaced with the destination
 * declaration (IEEE 1800-2017/2023 7.6). */
void vvp_rebind_fixed_array_value(
      vvp_object*value, const vvp_container_layout_t&layout)
{
      if (!value || !layout || layout->kind != VVP_CONTAINER_FIXED)
            return;
      vvp_darray*array = dynamic_cast<vvp_darray*>(value);
      if (array) {
            const vvp_container_layout_t source =
                  value->declared_container_layout();
            const bool dst_desc = layout->fixed_left > layout->fixed_right;
            bool reverse = false;
            if (source && source->kind == VVP_CONTAINER_FIXED)
                  reverse = (source->fixed_left > source->fixed_right)
                        != dst_desc;
            else
                  reverse = dst_desc;

            const int64_t left = layout->fixed_left;
            const int64_t right = layout->fixed_right;
            const uint64_t count = static_cast<uint64_t>(
                  left >= right ? left - right : right - left) + 1;
            if (reverse && array->get_size() == count) {
                  const size_t size = array->get_size();
                  for (size_t idx = 0; idx < size / 2; ++idx) {
                        const unsigned lo = static_cast<unsigned>(idx);
                        const unsigned hi = static_cast<unsigned>(size-1-idx);
                        if (layout->fixed_leaf == VVP_FIXED_OBJECT) {
                              vvp_object_t a, b;
                              array->get_word(lo, a);
                              array->get_word(hi, b);
                              array->set_word(lo, b);
                              array->set_word(hi, a);
                        } else if (layout->fixed_leaf == VVP_FIXED_REAL
                                   || layout->fixed_leaf == VVP_FIXED_SHORTREAL) {
                              double a, b;
                              array->get_word(lo, a);
                              array->get_word(hi, b);
                              array->set_word(lo, b);
                              array->set_word(hi, a);
                        } else if (layout->fixed_leaf == VVP_FIXED_STRING) {
                              std::string a, b;
                              array->get_word(lo, a);
                              array->get_word(hi, b);
                              array->set_word(lo, b);
                              array->set_word(hi, a);
                        } else {
                              vvp_vector4_t a, b;
                              array->get_word(lo, a);
                              array->get_word(hi, b);
                              array->set_word(lo, b);
                              array->set_word(hi, a);
                        }
                  }
                  std::vector<size_t> order(size);
                  for (size_t idx = 0; idx < size; ++idx)
                        order[idx] = size - 1 - idx;
                  array->reorder_element_refs(order);
                  array->reorder_rand_modes(order);
            }
      }
      value->set_declared_container_layout(layout);
}

static bool parse_layout_uint64_(const char*&cur, uint64_t&value)
{
      if (!cur || *cur < '0' || *cur > '9')
            return false;
      uint64_t parsed = 0;
      do {
            const unsigned digit = static_cast<unsigned>(*cur - '0');
            if (parsed > (numeric_limits<uint64_t>::max() - digit) / 10)
                  return false;
            parsed = parsed * 10 + digit;
            ++cur;
      } while (*cur >= '0' && *cur <= '9');
      value = parsed;
      return true;
}

static bool parse_layout_int_(const char*&cur, int&value)
{
      char*end = 0;
      errno = 0;
      const long parsed = strtol(cur, &end, 10);
      if (end == cur || errno || parsed < INT_MIN || parsed > INT_MAX)
            return false;
      cur = end;
      value = static_cast<int>(parsed);
      return true;
}

static bool parse_strict_container_layout_(
      const char*cur, vvp_container_layout_kind_t expected_outer,
      vvp_container_layout_t&layout)
{
      vector<vvp_container_layout_kind_t> kinds;
      vector<uint64_t> queue_bounds;
	// Per-layer element signedness, for queue/darray layers whose
	// integral elements are signed (a fixed array of signed queues).
      vector<bool> layer_signed;
	// Per-layer shortreal marker for direct shortreal elements.
      vector<bool> layer_shortreal;
	// Per-layer associative metadata. An associative layer nested in a
	// queue/darray chain carries the index and value kind of that layer
	// only; the layers around it keep the default (no index width).
      vector<vvp_assoc_layout_t> layer_assoc;
      vector<int> layer_fixed_lefts, layer_fixed_rights;
      vector<vvp_fixed_leaf_kind_t> layer_fixed_leaves;
      vector<unsigned> layer_fixed_widths;
      unsigned packed_width = 0;
      bool seen_fixed = false;
      if (!cur || *cur != '!')
            return false;
      ++cur;

      while (*cur) {
            if (seen_fixed && *cur != 'F' && *cur != ',')
                  return false;
            if (*cur == 'Q') {
                  if (seen_fixed) return false;
                  ++cur;
                  uint64_t bound = 0;
                  if (!parse_layout_uint64_(cur, bound))
                        return false;
                  bool element_signed = false;
                  if (*cur == 's') {
                        element_signed = true;
                        ++cur;
                  }
                  bool element_shortreal = false;
                  if (*cur == 'f') {
                        element_shortreal = true;
                        ++cur;
                  }
                  kinds.push_back(VVP_CONTAINER_QUEUE);
                  queue_bounds.push_back(bound);
                  layer_assoc.push_back(vvp_assoc_layout_t());
                  layer_signed.push_back(element_signed);
                  layer_shortreal.push_back(element_shortreal);
                  layer_fixed_lefts.push_back(0);
                  layer_fixed_rights.push_back(0);
                  layer_fixed_leaves.push_back(VVP_FIXED_OBJECT);
                  layer_fixed_widths.push_back(0);
            } else if (*cur == 'D') {
                  if (seen_fixed) return false;
                  ++cur;
                  bool element_signed = false;
                  if (*cur == 's') {
                        element_signed = true;
                        ++cur;
                  }
                  bool element_shortreal = false;
                  if (*cur == 'f') {
                        element_shortreal = true;
                        ++cur;
                  }
                  kinds.push_back(VVP_CONTAINER_DARRAY);
                  queue_bounds.push_back(0);
                  layer_assoc.push_back(vvp_assoc_layout_t());
                  layer_signed.push_back(element_signed);
                  layer_shortreal.push_back(element_shortreal);
                  layer_fixed_lefts.push_back(0);
                  layer_fixed_rights.push_back(0);
                  layer_fixed_leaves.push_back(VVP_FIXED_OBJECT);
                  layer_fixed_widths.push_back(0);
            } else if (*cur == 'A') {
                  if (seen_fixed) return false;
                  ++cur;
                  vvp_assoc_layout_t assoc;
                  if (*cur >= '0' && *cur <= '9') {
                        uint64_t width = 0;
                        if (!parse_layout_uint64_(cur, width)
                            || width == 0 || width > UINT_MAX
                            || (*cur != 's' && *cur != 'u'))
                              return false;
                        assoc.index_width = static_cast<unsigned>(width);
                        assoc.index_signed = *cur++ == 's';
                        if (!*cur || !strchr("bvrSof", *cur))
                              return false;
                        assoc.value_kind = *cur++;
                        if (assoc.value_kind == 'b' || assoc.value_kind == 'v') {
                              if (*cur != 's' && *cur != 'u')
                                    return false;
                              assoc.value_signed = *cur++ == 's';
                        }
                  } else if (*cur && strchr("bvrSof", *cur)) {
                        assoc.value_kind = *cur++;
                        if (assoc.value_kind == 'b' || assoc.value_kind == 'v') {
                              if (*cur != 's' && *cur != 'u')
                                    return false;
                              assoc.value_signed = *cur++ == 's';
                        }
                  }
                  kinds.push_back(VVP_CONTAINER_ASSOC);
                  queue_bounds.push_back(0);
                  layer_assoc.push_back(assoc);
                  layer_signed.push_back(false);
                  layer_shortreal.push_back(assoc.value_kind == 'f');
                  layer_fixed_lefts.push_back(0);
                  layer_fixed_rights.push_back(0);
                  layer_fixed_leaves.push_back(VVP_FIXED_OBJECT);
                  layer_fixed_widths.push_back(0);
            } else if (*cur == 'P') {
                  if (seen_fixed) return false;
                  ++cur;
                  uint64_t width = 0;
                  if (kinds.empty()
                      || !parse_layout_uint64_(cur, width)
                      || width == 0 || width > INT_MAX || *cur
                      || (kinds.size() > 1
                          && std::find(kinds.begin(), kinds.end(),
                                       VVP_CONTAINER_ASSOC) != kinds.end()))
                        return false;
                  packed_width = static_cast<unsigned>(width);
                  layer_shortreal.push_back(false);
                  layer_fixed_lefts.push_back(0);
                  layer_fixed_rights.push_back(0);
                  layer_fixed_leaves.push_back(VVP_FIXED_OBJECT);
                  layer_fixed_widths.push_back(0);
            } else if (*cur == 'F') {
                  if (kinds.empty())
                        return false;
                  seen_fixed = true;
                  ++cur;
                  int fixed_left = 0, fixed_right = 0;
                  if (!parse_layout_int_(cur, fixed_left) || *cur != ':')
                        return false;
                  ++cur;
                  if (!parse_layout_int_(cur, fixed_right) || *cur != ':')
                        return false;
                  ++cur;
                  const int64_t left = fixed_left, right = fixed_right;
                  const uint64_t count = static_cast<uint64_t>(
                        left >= right ? left - right : right - left) + 1;
                  if (count > UINT_MAX)
                        return false;
                  vvp_fixed_leaf_kind_t fixed_leaf = VVP_FIXED_OBJECT;
                  if (*cur == 'b') fixed_leaf = VVP_FIXED_BOOL;
                  else if (*cur == 'v') fixed_leaf = VVP_FIXED_LOGIC;
                  else if (*cur == 'o') fixed_leaf = VVP_FIXED_OBJECT;
                  else if (*cur == 'r') fixed_leaf = VVP_FIXED_REAL;
                  else if (*cur == 'f') fixed_leaf = VVP_FIXED_SHORTREAL;
                  else if (*cur == 's') fixed_leaf = VVP_FIXED_STRING;
                  else return false;
                  ++cur;
                  uint64_t width = 0;
                  if (fixed_leaf == VVP_FIXED_OBJECT
                      || fixed_leaf == VVP_FIXED_REAL
                      || fixed_leaf == VVP_FIXED_SHORTREAL
                      || fixed_leaf == VVP_FIXED_STRING) {
                        if (*cur && *cur != ',') return false;
                  } else if (!parse_layout_uint64_(cur, width)
                             || width == 0 || width > UINT_MAX
                             || (*cur && *cur != ',')) {
                        return false;
                  }
                  layer_fixed_lefts.push_back(fixed_left);
                  layer_fixed_rights.push_back(fixed_right);
                  layer_fixed_leaves.push_back(fixed_leaf);
                  layer_fixed_widths.push_back(static_cast<unsigned>(width));
                  kinds.push_back(VVP_CONTAINER_FIXED);
                  queue_bounds.push_back(0);
                  layer_assoc.push_back(vvp_assoc_layout_t());
                  layer_signed.push_back(false);
                  layer_shortreal.push_back(false);
            } else {
                  return false;
            }
            if (!*cur)
                  break;
            if (*cur != ',')
                  return false;
            ++cur;
            if (!*cur)
                  return false;
      }

      if (kinds.empty() || kinds.front() != expected_outer)
            return false;
	// An associative layer's index metadata describes that layer alone, so
	// it may appear at any depth of a queue/darray chain. A packed leaf
	// width still belongs to a packed integral or vector value only.
      for (size_t idx = 0; idx < layer_assoc.size(); idx += 1) {
            if (layer_assoc[idx].index_width
                && packed_width
                && layer_assoc[idx].value_kind != 'b'
                && layer_assoc[idx].value_kind != 'v')
                  return false;
      }
      vvp_container_layout_t result;
      for (size_t idx = kinds.size(); idx > 0; --idx) {
            const vvp_container_layout_kind_t kind = kinds[idx-1];
            if (kind == VVP_CONTAINER_FIXED) {
                  vvp_container_layout_t child;
                  if (result && result->kind == VVP_CONTAINER_FIXED) {
                        if (layer_fixed_leaves[idx-1] != VVP_FIXED_OBJECT
                            || layer_fixed_widths[idx-1] != 0)
                              return false;
                        child = result;
                  }
                  result = vvp_make_fixed_container_layout(
                        layer_fixed_lefts[idx-1], layer_fixed_rights[idx-1],
                        layer_fixed_leaves[idx-1],
                        layer_fixed_widths[idx-1], child);
            } else {
                  result = std::make_shared<vvp_container_layout_s>(
                        kind, kind == VVP_CONTAINER_QUEUE, queue_bounds[idx-1],
                        result, packed_width, layer_assoc[idx-1],
                        layer_signed[idx-1], layer_shortreal[idx-1]);
                  packed_width = 0;
            }
      }
      layout = result;
      return true;
}

bool vvp_parse_container_layout_type(
      const char*text, vvp_container_layout_kind_t expected_outer,
      vvp_container_layout_t&layout, size_t&base_length)
{
      layout.reset();
      base_length = 0;
      if (!text || !*text)
            return false;

      const char*suffix = strpbrk(text, "@#!");
      base_length = suffix ? static_cast<size_t>(suffix - text) : strlen(text);
      if (base_length == 0)
            return false;

      if (suffix && *suffix == '!')
            return parse_strict_container_layout_(suffix, expected_outer,
                                                  layout);

      bool own_bound_known = false;
      uint64_t own_bound = 0;
      bool child_bound_known = false;
      uint64_t child_bound = 0;
      const char*cur = suffix;
      if (cur && *cur == '@') {
            if (expected_outer != VVP_CONTAINER_QUEUE)
                  return false;
            ++cur;
            if (!parse_layout_uint64_(cur, own_bound) || own_bound == 0)
                  return false;
            own_bound_known = true;
      }
      if (cur && *cur == '#') {
            ++cur;
            if (!parse_layout_uint64_(cur, child_bound))
                  return false;
            child_bound_known = true;
      }
      if (cur && *cur)
            return false;

      vvp_container_layout_t child;
      if (child_bound_known)
            child = vvp_make_container_layout(
                  VVP_CONTAINER_QUEUE, true, child_bound,
                  vvp_container_layout_t());
      layout = vvp_make_container_layout(
            expected_outer, own_bound_known, own_bound, child);
      return true;
}

void vvp_object::set_declared_container_layout(
      const vvp_container_layout_t&value)
{
      declared_container_layout_ = value;
      if (value && value->kind == VVP_CONTAINER_FIXED)
            if (vvp_darray*array = dynamic_cast<vvp_darray*>(this))
                  array->dpi_set_decl_range(
                        value->fixed_left, value->fixed_right);
      apply_declared_container_layout_own(value);
      if (value && value->element)
	    rebind_declared_element_container_layout(value->element);
}

void vvp_object::apply_declared_container_layout_own(
      const vvp_container_layout_t&)
{
}

void vvp_object::rebind_declared_element_container_layout(
      const vvp_container_layout_t&)
{
}

int vvp_object::total_active_cnt_ = 0;
static std::unordered_set<const vvp_object*> live_vvp_objects_;
typedef std::pair<vvp_net_t*, void*> object_alias_key_t;
static std::map<const vvp_object*, std::set<object_alias_key_t> > object_signal_aliases_;

struct object_mutation_key_t {
      vvp_object*object;
      unsigned property;
      unsigned word;
      unsigned bit;
      bool active;

      bool operator < (const object_mutation_key_t&that) const
      {
            if (object != that.object)
                  return std::less<vvp_object*>()(object, that.object);
            if (property != that.property)
                  return property < that.property;
            if (word != that.word)
                  return word < that.word;
            if (bit != that.bit)
                  return bit < that.bit;
            return active < that.active;
      }
};

static std::map<object_mutation_key_t, std::set<vthread_t> >
      object_mutation_waiters_;
static std::map<vthread_t,
                std::map<object_mutation_key_t, vvp_object_t> >
      thread_mutation_objects_;
typedef vvp_object::mutation_callback_t mutation_callback_t;
static std::map<object_mutation_key_t,
                std::map<void*, mutation_callback_t> >
      object_mutation_callbacks_;
static std::map<void*,
                std::map<object_mutation_key_t, vvp_object_t> >
      callback_mutation_objects_;

static bool remove_mutation_waiter_(vthread_t thread)
{
      std::map<vthread_t,
               std::map<object_mutation_key_t, vvp_object_t> >::iterator
            thread_it = thread_mutation_objects_.find(thread);
      if (thread_it == thread_mutation_objects_.end())
            return false;

      std::vector<object_mutation_key_t> keys;
      for (std::map<object_mutation_key_t, vvp_object_t>::const_iterator
           item = thread_it->second.begin(); item != thread_it->second.end();
           ++item)
            keys.push_back(item->first);

      for (std::vector<object_mutation_key_t>::const_iterator key = keys.begin();
           key != keys.end(); ++key) {
            std::map<object_mutation_key_t, std::set<vthread_t> >::iterator
                  wait_it = object_mutation_waiters_.find(*key);
            if (wait_it == object_mutation_waiters_.end())
                  continue;
            wait_it->second.erase(thread);
            if (wait_it->second.empty())
                  object_mutation_waiters_.erase(wait_it);
      }
      thread_mutation_objects_.erase(thread_it);
      return true;
}

/*
 * The identification values of objects, for weak references. Neither map
 * holds a reference: the destructor takes the object out.
 */
struct weak_entry_t {
      uint64_t id;
      bool weak;
};
static std::map<const vvp_object*, weak_entry_t> weak_ids_;
static std::map<uint64_t, vvp_object*> weak_objects_;
static uint64_t weak_next_id_ = 0;
bool vvp_object::weak_in_use_ = false;

uint64_t vvp_object::weak_id(vvp_object*obj, bool weak)
{
      if (obj == 0)
	    return 0;
      std::map<const vvp_object*, weak_entry_t>::iterator cur = weak_ids_.find(obj);
      if (cur == weak_ids_.end()) {
	    weak_entry_t ent = { ++weak_next_id_, false };
	    cur = weak_ids_.insert(std::make_pair(obj, ent)).first;
	    weak_objects_[ent.id] = obj;
      }
      if (weak)
	    cur->second.weak = true;
      return cur->second.id;
}

vvp_object* vvp_object::weak_deref(uint64_t id)
{
      std::map<uint64_t, vvp_object*>::const_iterator cur = weak_objects_.find(id);
      return cur == weak_objects_.end() ? 0 : cur->second;
}

/*
 * An object is being destroyed: forget its identification value, which
 * clears every weak reference to it at once. If it was weakly referenced,
 * a thread may be in wait (w.get() == null), so wake the object waits.
 */
static void weak_object_died_(const vvp_object*obj)
{
      std::map<const vvp_object*, weak_entry_t>::iterator cur = weak_ids_.find(obj);
      if (cur == weak_ids_.end())
	    return;
      bool weak = cur->second.weak;
      weak_objects_.erase(cur->second.id);
      weak_ids_.erase(cur);
      if (!weak || thread_mutation_objects_.empty())
	    return;

	// ponytail: wakes every thread in an object wait, which re-evaluates
	// its condition; keep waiter lists per weak reference if this ever
	// shows in a profile.
      std::set<vthread_t> waiters;
      for (std::map<vthread_t,
		    std::map<object_mutation_key_t, vvp_object_t> >::const_iterator
		 item = thread_mutation_objects_.begin();
	   item != thread_mutation_objects_.end(); ++item)
	    waiters.insert(item->first);
      for (std::set<vthread_t>::const_iterator item = waiters.begin();
	   item != waiters.end(); ++item)
	    vthread_pin(*item);
      std::vector<vthread_t> ordered = vthread_in_wait_order(waiters);
      for (std::vector<vthread_t>::const_iterator item = ordered.begin();
	   item != ordered.end(); ++item) {
	    if (remove_mutation_waiter_(*item))
		  vthread_schedule_mutation_waiter(*item);
      }
      for (std::set<vthread_t>::const_iterator item = waiters.begin();
	   item != waiters.end(); ++item)
	    vthread_unpin(*item);
}

/*
 * Handle copies check liveness constantly, so keep a direct-mapped cache
 * in front of live_vvp_objects_. A slot holds a pointer only while that
 * pointer is registered: it is filled on registration or a successful
 * lookup and cleared on unregistration, so a hit is always exact.
 */
static const vvp_object*live_ptr_cache_[1024];

static inline unsigned live_ptr_slot_(const vvp_object*ptr)
{
      return (unsigned)((((uintptr_t)ptr >> 4) * 0x9E3779B97F4A7C15ULL) >> 54);
}

void vvp_object::register_live_ptr_(const vvp_object*ptr)
{
      if (ptr) {
            live_vvp_objects_.insert(ptr);
            live_ptr_cache_[live_ptr_slot_(ptr)] = ptr;
      }
}

void vvp_object::unregister_live_ptr_(const vvp_object*ptr)
{
      if (ptr) {
            live_vvp_objects_.erase(ptr);
            const vvp_object*&slot = live_ptr_cache_[live_ptr_slot_(ptr)];
            if (slot == ptr)
                  slot = 0;
      }
}

bool vvp_object::pointer_is_live(const vvp_object*ptr)
{
      if (!ptr)
            return false;
      const vvp_object*&slot = live_ptr_cache_[live_ptr_slot_(ptr)];
      if (slot == ptr)
            return true;
      if (!live_vvp_objects_.count(ptr))
            return false;
      slot = ptr;
      return true;
}

void vvp_object::cleanup(void)
{
}

void vvp_object::add_mutation_waiter(vthread_t thread, unsigned property,
                                     unsigned word, unsigned bit, bool active)
{
      if (!thread)
            return;
      object_mutation_key_t key = {this, property, word, bit, active};
      object_mutation_waiters_[key].insert(thread);
      vthread_note_wait_start(thread);
      thread_mutation_objects_[thread].insert(
            std::make_pair(key, vvp_object_t(this)));
}

bool vvp_object::cancel_mutation_waiter(vthread_t thread)
{
      return thread && remove_mutation_waiter_(thread);
}

void vvp_object::add_mutation_callback(void*owner,
                                       mutation_callback_t callback,
                                       unsigned property, unsigned word,
                                       unsigned bit, bool active)
{
      if (!owner || !callback)
            return;
      object_mutation_key_t key = {this, property, word, bit, active};
      object_mutation_callbacks_[key][owner] = callback;
      callback_mutation_objects_[owner].insert(
            std::make_pair(key, vvp_object_t(this)));
}

void vvp_object::cancel_mutation_callback(void*owner)
{
      std::map<void*, std::map<object_mutation_key_t, vvp_object_t> >::iterator
            owner_it = callback_mutation_objects_.find(owner);
      if (owner_it == callback_mutation_objects_.end())
            return;
      for (std::map<object_mutation_key_t, vvp_object_t>::const_iterator
           item = owner_it->second.begin(); item != owner_it->second.end();
           ++item) {
            std::map<object_mutation_key_t,
                     std::map<void*, mutation_callback_t> >::iterator
                  cb_it = object_mutation_callbacks_.find(item->first);
            if (cb_it == object_mutation_callbacks_.end())
                  continue;
            cb_it->second.erase(owner);
            if (cb_it->second.empty())
                  object_mutation_callbacks_.erase(cb_it);
      }
      callback_mutation_objects_.erase(owner_it);
}

/* Nets that observe every touch() of an object. A ref formal bound to a
   class property or unpacked-struct member (IEEE 1800-2023 13.5.2) has no
   net of its own to follow; its relay re-reads the bound member on each
   touch and forwards only a real change to the formal's event probes. */
static std::map<const vvp_object*, std::vector<vvp_net_t*> > object_touch_relays_;

void vvp_object::add_touch_relay(vvp_net_t*net)
{
      if (net)
            object_touch_relays_[this].push_back(net);
}

void vvp_object::remove_touch_relay(vvp_net_t*net)
{
      auto it = object_touch_relays_.find(this);
      if (it == object_touch_relays_.end())
            return;
      std::vector<vvp_net_t*>&nets = it->second;
      nets.erase(std::remove(nets.begin(), nets.end(), net), nets.end());
      if (nets.empty())
            object_touch_relays_.erase(it);
}

void vvp_object::touch(unsigned property, unsigned word, unsigned bit)
{
      mutation_epoch_ += 1;

      if (!object_touch_relays_.empty()) {
            auto it = object_touch_relays_.find(this);
            if (it != object_touch_relays_.end()) {
                  std::vector<vvp_net_t*> relays(it->second);
                  vvp_object_t self(this);
                  // A touch can change multiple inputs to one expression.
                  vvp_event_source_guard_s update;
                  for (vvp_net_t*net : relays)
                        vvp_send_object(vvp_net_ptr_t(net, 0), self, 0);
            }
      }

      // A wait expression may depend on a property of an object reached
      // through another class property (for example `wait(!cfg.in_reset)`).
      // The root object handle does not change when the nested property is
      // written, so a static event on that handle cannot wake the waiter.
      // Dynamic object-property waits register here and are resumed whenever
      // the observed object mutates; the wait statement then re-evaluates its
      // expression as required by IEEE 1800-2017 9.4.3.
      std::set<vthread_t> waiters;
      if (property == UINT_MAX) {
            const object_mutation_key_t first = {this, 0, 0, 0, false};
            for (std::map<object_mutation_key_t, std::set<vthread_t> >::const_iterator
                 item = object_mutation_waiters_.lower_bound(first);
                 item != object_mutation_waiters_.end()
                       && item->first.object == this; ++item)
                  if (item->first.active)
                        waiters.insert(item->second.begin(), item->second.end());
      } else {
            const object_mutation_key_t keys[] = {
                  {this, UINT_MAX, UINT_MAX, UINT_MAX, true},
                  {this, property, UINT_MAX, UINT_MAX, true},
                  {this, property, word, UINT_MAX, true},
                  {this, property, word, bit, true}
            };
            for (unsigned idx = 0 ; idx < sizeof(keys)/sizeof(keys[0]);
                 idx += 1) {
                  std::map<object_mutation_key_t, std::set<vthread_t> >::const_iterator
                        item = object_mutation_waiters_.find(keys[idx]);
                  if (item != object_mutation_waiters_.end())
                        waiters.insert(item->second.begin(), item->second.end());
            }
      }
      std::map<void*, mutation_callback_t> callbacks;
      if (property == UINT_MAX) {
            const object_mutation_key_t first = {this, 0, 0, 0, false};
            for (std::map<object_mutation_key_t,
                          std::map<void*, mutation_callback_t> >::const_iterator
                 item = object_mutation_callbacks_.lower_bound(first);
                 item != object_mutation_callbacks_.end()
                       && item->first.object == this; ++item)
                  if (item->first.active)
                        callbacks.insert(item->second.begin(), item->second.end());
      } else {
            const object_mutation_key_t keys[] = {
                  {this, UINT_MAX, UINT_MAX, UINT_MAX, true},
                  {this, property, UINT_MAX, UINT_MAX, true},
                  {this, property, word, UINT_MAX, true},
                  {this, property, word, bit, true}
            };
            for (unsigned idx = 0 ; idx < sizeof(keys)/sizeof(keys[0]);
                 idx += 1) {
                  std::map<object_mutation_key_t,
                           std::map<void*, mutation_callback_t> >::const_iterator
                        item = object_mutation_callbacks_.find(keys[idx]);
                  if (item != object_mutation_callbacks_.end())
                        callbacks.insert(item->second.begin(), item->second.end());
            }
      }
      std::vector<std::pair<void*, mutation_callback_t> > callback_list(
            callbacks.begin(), callbacks.end());

      if (!waiters.empty()) {
            /* A single wait expression may observe several class objects. Whichever
               object mutates first wakes the thread and atomically unregisters it
               from every sibling object, preventing duplicate scheduling later. */
            vvp_object_t keep_self(this);
            for (std::set<vthread_t>::const_iterator cur = waiters.begin();
                 cur != waiters.end(); ++cur)
                  vthread_pin(*cur);
            std::vector<vthread_t> ordered = vthread_in_wait_order(waiters);
            for (std::vector<vthread_t>::const_iterator cur = ordered.begin();
                 cur != ordered.end(); ++cur) {
                  vthread_t thread = *cur;
                  remove_mutation_waiter_(thread);
                  vthread_schedule_mutation_waiter(thread);
            }
            for (std::set<vthread_t>::const_iterator cur = waiters.begin();
                 cur != waiters.end(); ++cur)
                  vthread_unpin(*cur);
      }

      for (std::vector<std::pair<void*, mutation_callback_t> >::const_iterator
           item = callback_list.begin(); item != callback_list.end(); ++item)
            item->second(item->first);
}

vvp_object::~vvp_object()
{
      if (!weak_ids_.empty())
	    weak_object_died_(this);
      object_signal_aliases_.erase(this);
      object_touch_relays_.erase(this);
      unregister_live_ptr_(this);
      total_active_cnt_ -= 1;
}

void vvp_object::register_signal_alias(vvp_net_t*net, void*context)
{
      if (!net)
            return;
      static int trace_alias = -1;
      if (trace_alias < 0) {
            const char*env = getenv("IVL_OBJ_ALIAS_TRACE");
            trace_alias = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      if (trace_alias) {
            fprintf(stderr, "trace obj-alias register obj=%p net=%p ctx=%p\n",
                    (const void*)this, (void*)net, context);
      }
      object_signal_aliases_[this].insert(object_alias_key_t(net, context));
}

void vvp_object::unregister_signal_alias(vvp_net_t*net, void*context)
{
      if (!net)
            return;
      static int trace_alias = -1;
      if (trace_alias < 0) {
            const char*env = getenv("IVL_OBJ_ALIAS_TRACE");
            trace_alias = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      if (trace_alias) {
            fprintf(stderr, "trace obj-alias unregister obj=%p net=%p ctx=%p\n",
                    (const void*)this, (void*)net, context);
      }
      std::map<const vvp_object*, std::set<object_alias_key_t> >::iterator it =
            object_signal_aliases_.find(this);
      if (it == object_signal_aliases_.end())
            return;
      it->second.erase(object_alias_key_t(net, context));
      if (it->second.empty())
            object_signal_aliases_.erase(it);
}

void vvp_object::notify_signal_aliases() const
{
      static int trace_alias = -1;
      if (trace_alias < 0) {
            const char*env = getenv("IVL_OBJ_ALIAS_TRACE");
            trace_alias = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      std::map<const vvp_object*, std::set<object_alias_key_t> >::const_iterator it =
            object_signal_aliases_.find(this);
      if (it == object_signal_aliases_.end())
            return;

      if (trace_alias) {
            fprintf(stderr, "trace obj-alias notify obj=%p aliases=%zu\n",
                    (const void*)this, it->second.size());
      }
      std::vector<object_alias_key_t> aliases(it->second.begin(), it->second.end());
      vvp_object_t self(const_cast<vvp_object*>(this));
      for (std::vector<object_alias_key_t>::const_iterator cur = aliases.begin()
                 ; cur != aliases.end() ; ++cur) {
            if (!cur->first)
                  continue;
            if (trace_alias) {
                  fprintf(stderr, "trace obj-alias send obj=%p net=%p ctx=%p\n",
                          (const void*)this, (void*)cur->first, cur->second);
            }
            vvp_send_object(vvp_net_ptr_t(cur->first, 0), self,
                            static_cast<vvp_context_t>(cur->second));
      }
}

void vvp_object::notify_alias_mutation()
{
      /* Provenance-root signals need a fresh epoch so same-handle signal and
         VPI delivery is not suppressed. This deliberately does not visit the
         property mutation waiter map: a nested leaf changed, not every
         filtered property on the root object. */
      mutation_epoch_ += 1;
      notify_signal_aliases();
}

void vvp_object::shallow_copy(const vvp_object*)
{
      cerr << "XXXX shallow_copy(vvp_object_t) not implemented for " << typeid(*this).name() << endl;
      assert(0);
}

vvp_object* vvp_object::duplicate(void) const
{
      cerr << "XXXX duplicate() not implemented for " << typeid(*this).name() << endl;
      assert(0);
      return 0;
}
