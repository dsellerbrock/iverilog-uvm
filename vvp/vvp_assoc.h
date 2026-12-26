#ifndef IVL_vvp_assoc_H
#define IVL_vvp_assoc_H
/*
 * Copyright (c) 2026 Stephen Williams (steve@icarus.com)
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

# include  <map>
# include  <iterator>
# include  <cassert>
# include  <set>
# include  <string>
# include  <utility>
# include  <vector>
# include  "vvp_net.h"
# include  "vvp_object.h"
# include  "vvp_net_sig.h"

// Render a vector value as a decimal string (defined in vpip_to_dec.cc,
// declared in vpi_priv.h). Forward-declared here so peek_entry can produce
// a printable key_text for vector-keyed associative arrays without pulling
// in the whole VPI-private header.
extern unsigned vpip_vec4_to_dec_str(const vvp_vector4_t&vec4,
				     char *buf, unsigned int nbuf,
				     int signed_flag);

class vvp_assoc_base;

  // IEEE 1800-2017/2023 7.8.5 key identity, defined in vthread.cc: an
  // unpacked-struct key compares by value, every other object by handle.
extern bool vvp_assoc_value_key(const vvp_object*key);
extern bool vvp_assoc_object_keys_equal(const vvp_object*left,
                                        const vvp_object*right);

/*
 * A stable reference to one associative-array element.
 *
 * IEEE 1800-2017/2023 13.5.2 requires an element passed by ref to remain
 * alive until the subroutine completes. Deleting that key (or the complete
 * array) detaches the reference with a private copy; a later insertion at
 * the same key is a distinct element and must not be changed through the
 * outdated reference. While attached, ordinary writes to the key remain
 * visible through this object.
 */
class vvp_assoc_element_ref : public vvp_object {
    public:
      enum kind_t { ELEM_VEC4, ELEM_REAL, ELEM_STRING, ELEM_OBJECT };

      vvp_assoc_element_ref(vvp_assoc_base*owner, const std::string&key,
                            kind_t kind, unsigned vec4_width);
      vvp_assoc_element_ref(vvp_assoc_base*owner, const vvp_object_t&key,
                            kind_t kind, unsigned vec4_width);
      vvp_assoc_element_ref(vvp_assoc_base*owner, const vvp_vector4_t&key,
                            kind_t kind, unsigned vec4_width);
      ~vvp_assoc_element_ref() override;

      void set_value(const vvp_vector4_t&value, bool notify = true);
      void get_value(vvp_vector4_t&value);
      void set_value(double value, bool notify = true);
      void get_value(double&value);
      void set_value(const std::string&value, bool notify = true);
      void get_value(std::string&value);
      void set_value(const vvp_object_t&value, bool notify = true);
      void get_value(vvp_object_t&value);
      vvp_object_t attached_owner() const;

      void shallow_copy(const vvp_object*that) override;
      vvp_object* duplicate(void) const override;

    private:
      friend class vvp_assoc_base;

      enum key_kind_t { KEY_STRING, KEY_OBJECT, KEY_VEC4 };

      void detach();
      bool matches(const std::string&key) const;
      bool matches(const vvp_object_t&key) const;
      bool matches(const vvp_vector4_t&key) const;

      vvp_assoc_base*owner_;
      key_kind_t key_kind_;
      kind_t kind_;
      bool valid_;
      std::string string_key_;
      vvp_object_t object_key_;
      vvp_vector4_t vec4_key_;
      vvp_vector4_t vec4_value_;
      double real_value_;
      std::string string_value_;
      vvp_object_t object_value_;
};

class vvp_assoc_base : public vvp_object {
    public:
      ~vvp_assoc_base() override;

      virtual size_t size() const =0;
      virtual bool exists_key(const std::string&key) const =0;
      virtual bool exists_key(const vvp_object_t&key) const =0;
      virtual bool exists_key(const vvp_vector4_t&key) const =0;
      virtual bool first_key(std::string&key) const =0;
      virtual bool first_key(vvp_object_t&key) const =0;
      virtual bool first_key(vvp_vector4_t&key,
                             bool signed_order = false) const =0;
      virtual bool last_key(std::string&key) const =0;
      virtual bool last_key(vvp_object_t&key) const =0;
      virtual bool last_key(vvp_vector4_t&key,
                            bool signed_order = false) const =0;
      virtual bool next_key(std::string&key) const =0;
      virtual bool next_key(vvp_object_t&key) const =0;
      virtual bool next_key(vvp_vector4_t&key,
                            bool signed_order = false) const =0;
      virtual bool prev_key(std::string&key) const =0;
      virtual bool prev_key(vvp_object_t&key) const =0;
      virtual bool prev_key(vvp_vector4_t&key,
                            bool signed_order = false) const =0;
      virtual void erase_key(const std::string&key) =0;
      virtual void erase_key(const vvp_object_t&key) =0;
      virtual void erase_key(const vvp_vector4_t&key) =0;

	// IEEE 1800-2017 7.9.2: aa.delete() with no arguments removes
	// ALL entries. No single-key primitive can express this; the
	// %aa/delete/all opcode calls it.
      virtual void clear() =0;

	// Capture one evaluated key as a stable ref target. Missing elements are
	// represented without inserting an entry; the first attached write creates
	// the element, matching ordinary associative-array l-value semantics.
      vvp_object_t capture_element_ref(const std::string&key,
				       vvp_assoc_element_ref::kind_t kind,
				       unsigned vec4_width);
      vvp_object_t capture_element_ref(const vvp_object_t&key,
				       vvp_assoc_element_ref::kind_t kind,
				       unsigned vec4_width);
      vvp_object_t capture_element_ref(const vvp_vector4_t&key,
				       vvp_assoc_element_ref::kind_t kind,
				       unsigned vec4_width);

	// M12 VPI: positional element peek in key order (string keys
	// first, then object keys, then vector keys — the same order
	// size() sums them).  key_text receives a printable form of
	// the key; val_kind receives 0=vec4, 1=real, 2=string,
	// 3=object.  Returns false when pos is out of range.
	// SIGNED_ORDER orders and prints vector keys as signed numbers, for
	// a signed index type (7.8.4). STRING_KEY is set for a string key,
	// whose text is returned verbatim. OBJECT_VALUE receives the payload
	// from the same entry when the map holds objects.
      virtual bool peek_entry(size_t pos, std::string&key_text,
			      vvp_vector4_t&val_vec, double&val_real,
			      std::string&val_str, int&val_kind,
			      bool signed_order = false,
			      bool*string_key = nullptr,
			      vvp_object_t*object_value = nullptr) const =0;
	  virtual bool get_vec4_bitstream(unsigned key_kind, bool signed_order,
					  vvp_vector4_t&stream) const =0;

	// Positional exact identity for equality (IEEE 1800-2017/2023
	// 11.4.5): key_kind is 0 string / 1 object / 2 vector, and the key
	// itself is returned exactly (an object key as its handle). When the
	// map holds objects, obj_val receives the value.
      virtual bool peek_entry_identity(size_t pos, int&key_kind,
				       std::string&str_key,
				       const vvp_object*&obj_key,
				       vvp_vector4_t&vec_key,
				       vvp_object_t&obj_val) const =0;

	// An explicit fallback uses the same payload tags. -1 means absent.
      virtual int peek_default(vvp_vector4_t&vec, double&real,
                               std::string&str, vvp_object_t&object) const =0;

	// M12-4 VPI: positional element WRITE, the mirror of
	// peek_entry (same key order, same val_kind tags). The entry
	// keeps its key; only the value changes, and only when
	// val_kind matches the map's value type (a vec4 write into a
	// vec4 map is resized to the stored entry's width). Returns
	// false when pos is out of range or the kind does not match
	// (object values are not writable through value puts).
      virtual bool poke_entry(size_t pos, const vvp_vector4_t&val_vec,
			      double val_real, const std::string&val_str,
			      int val_kind,
			      bool signed_order = false) =0;

	// IEEE 1800-2017 18.8 per-element mode state. Overrides are keyed by
	// the same typed key identity as the associative array and are removed
	// with the entry, so delete/reinsert creates a fresh active variable.
      bool rand_mode(const std::string&key) const;
      bool rand_mode(const vvp_object_t&key) const;
      bool rand_mode(const vvp_vector4_t&key) const;
      bool rand_mode_at(size_t position) const;
      bool rand_mode_any() const;
      void set_rand_mode(const std::string&key, bool mode);
      void set_rand_mode(const vvp_object_t&key, bool mode);
      void set_rand_mode(const vvp_vector4_t&key, bool mode);
      void set_all_rand_mode(bool mode);
      void inherit_rand_modes(const vvp_assoc_base&that);

	// Per-key randc history uses the associative array's typed key identity.
	// Deleting a key removes its cycle, while copies and canonical static
	// aliases preserve it with the value.
      const std::vector<bool>*randc_history(const std::string&key) const;
      const std::vector<bool>*randc_history(const vvp_object_t&key) const;
      const std::vector<bool>*randc_history(const vvp_vector4_t&key) const;
      const std::vector<bool>*randc_history_at(size_t position) const;
      std::vector<bool>&randc_history(const std::string&key);
      std::vector<bool>&randc_history(const vvp_object_t&key);
      std::vector<bool>&randc_history(const vvp_vector4_t&key);
      std::vector<bool>&randc_history_at(size_t position);
      void inherit_randc_histories(const vvp_assoc_base&that);

    protected:
      friend class vvp_assoc_element_ref;

      const vvp_object* object_key_(const vvp_object_t&key) const;
	// The stored key equal in value to KEY, or KEY when there is none.
      virtual const vvp_object* stored_value_key_(const vvp_object*key) const
      { return key; }
      static std::string vec4_key_(const vvp_vector4_t&key);
      void register_element_ref_(vvp_assoc_element_ref*ref);
      void unregister_element_ref_(vvp_assoc_element_ref*ref);
      void element_refs_detach_all_();
      void element_refs_remove_(const std::string&key);
      void element_refs_remove_(const vvp_object_t&key);
      void element_refs_remove_(const vvp_vector4_t&key);
      void erase_rand_mode_(const std::string&key);
      void erase_rand_mode_(const vvp_object_t&key);
      void erase_rand_mode_(const vvp_vector4_t&key);
      void clear_rand_modes_();
      void erase_randc_history_(const std::string&key);
      void erase_randc_history_(const vvp_object_t&key);
      void erase_randc_history_(const vvp_vector4_t&key);
      void clear_randc_histories_();

    private:
      bool rand_mode_default_ = true;
      std::map<std::string, bool> rand_mode_str_;
      std::map<const vvp_object*, bool> rand_mode_obj_;
      std::map<std::string, bool> rand_mode_vec_;
      std::map<std::string, std::vector<bool> > randc_history_str_;
      std::map<const vvp_object*, std::vector<bool> > randc_history_obj_;
      std::map<std::string, std::vector<bool> > randc_history_vec_;
      std::set<vvp_assoc_element_ref*> element_refs_;
};

/* An associative-array value and its per-element random modes are copied by
 * value, including when its element is itself a queue, dynamic array,
 * associative array, or synthetic unpacked
 * struct. Class objects remain handles. Keep the policy identical to other
 * object-backed containers instead of copying every vvp_object_t verbatim. */
template <class TYPE>
static inline TYPE assoc_value_copy_element_(const TYPE&value)
{
      return value;
}

static inline vvp_object_t
assoc_value_copy_element_(const vvp_object_t&value)
{
      return value.value_copy_element();
}

template <class TYPE>
static inline void assoc_rebind_container_layout_(
      TYPE&, const vvp_container_layout_t&)
{
}

static inline void assoc_rebind_container_layout_(
      vvp_object_t&value, const vvp_container_layout_t&layout)
{
      if (vvp_object*object = value.peek<vvp_object>()) {
	    if (layout && layout->kind == VVP_CONTAINER_FIXED)
		  vvp_rebind_fixed_array_value(object, layout);
	    else
		  object->set_declared_container_layout(layout);
      }
}

template <class TYPE>
static inline bool assoc_make_fixed_default_(
      TYPE&, const vvp_container_layout_t&)
{
      return false;
}

static inline bool assoc_make_fixed_default_(
      vvp_object_t&value, const vvp_container_layout_t&layout)
{
      if (!layout || layout->kind != VVP_CONTAINER_FIXED)
            return false;
      value = vvp_make_fixed_array_value(layout);
      return !value.test_nil();
}

template <class TYPE>
static inline void assoc_round_real_value_(TYPE&, bool) { }
static inline void assoc_round_real_value_(double&value, bool shortreal)
{
      if (shortreal) value = vvp_round_real_binary32(value);
}

template <class TYPE> class vvp_assoc_map : public vvp_assoc_base {
    public:
      explicit inline vvp_assoc_map(bool shortreal = false)
            : shortreal_(shortreal), has_default_(false),
            has_explicit_default_(false), default_value_(),
            vec_unsigned_index_(vec_entry_less_t(false)),
            vec_signed_index_(vec_entry_less_t(true)),
            vec_unsigned_index_built_(false), vec_signed_index_built_(false) { }
      ~vvp_assoc_map() override { element_refs_detach_all_(); }

      size_t size() const override
      { return str_map_.size() + obj_map_.size() + vec_map_.size(); }
      void clear() override
      {
            element_refs_detach_all_();
            clear_rand_modes_();
            clear_randc_histories_();
            str_map_.clear();
            obj_map_.clear();
            obj_key_refs_.clear();
            vec_unsigned_index_.clear();
            vec_signed_index_.clear();
            vec_unsigned_index_built_ = false;
            vec_signed_index_built_ = false;
            vec_map_.clear();
      }
      bool exists_key(const std::string&key) const override
      { return str_map_.find(key) != str_map_.end(); }
      bool exists_key(const vvp_object_t&key) const override
      { return obj_map_.find(object_key_(key)) != obj_map_.end(); }
      bool exists_key(const vvp_vector4_t&key) const override
      { return vec_map_.find(vec4_key_(key)) != vec_map_.end(); }
      bool first_key(std::string&key) const override
      { return first_key_(str_map_, key); }
      bool first_key(vvp_object_t&key) const override
      { return first_key_(obj_map_, key); }
      bool first_key(vvp_vector4_t&key,
                     bool signed_order = false) const override
      { return first_vec_key_(key, signed_order); }
      bool last_key(std::string&key) const override
      { return last_key_(str_map_, key); }
      bool last_key(vvp_object_t&key) const override
      { return last_key_(obj_map_, key); }
      bool last_key(vvp_vector4_t&key,
                    bool signed_order = false) const override
      { return last_vec_key_(key, signed_order); }
      bool next_key(std::string&key) const override
      { return next_key_(str_map_, key); }
      bool next_key(vvp_object_t&key) const override
      { return next_key_(obj_map_, key); }
      bool next_key(vvp_vector4_t&key,
                    bool signed_order = false) const override
      { return next_vec_key_(key, signed_order); }
      bool prev_key(std::string&key) const override
      { return prev_key_(str_map_, key); }
      bool prev_key(vvp_object_t&key) const override
      { return prev_key_(obj_map_, key); }
      bool prev_key(vvp_vector4_t&key,
                    bool signed_order = false) const override
      { return prev_vec_key_(key, signed_order); }
      void erase_key(const std::string&key) override
      {
            element_refs_remove_(key);
            erase_rand_mode_(key);
            erase_randc_history_(key);
            str_map_.erase(key);
      }
      void erase_key(const vvp_object_t&key) override
      {
            element_refs_remove_(key);
            const vvp_object*raw_key = object_key_(key);
            erase_rand_mode_(key);
            erase_randc_history_(key);
            obj_map_.erase(raw_key);
            obj_key_refs_.erase(raw_key);
      }
      void erase_key(const vvp_vector4_t&key) override
      {
            element_refs_remove_(key);
            erase_rand_mode_(key);
            erase_randc_history_(key);
            typename std::map<std::string, vec_entry_t>::iterator cur =
                  vec_map_.find(vec4_key_(key));
            if (cur == vec_map_.end())
                  return;
            if (vec_unsigned_index_built_)
                  vec_unsigned_index_.erase(&cur->second);
            if (vec_signed_index_built_)
                  vec_signed_index_.erase(&cur->second);
            vec_map_.erase(cur);
      }

      void set(const std::string&key, const TYPE&value)
      {
            TYPE stored(value);
            assoc_round_real_value_(stored, shortreal_);
            str_map_[key] = stored;
      }
      void set(const vvp_object_t&key, const TYPE&value)
      {
            const vvp_object*raw_key = object_key_(key);
            if (obj_key_refs_.find(raw_key) == obj_key_refs_.end()) {
                  vvp_object_t stored = vvp_assoc_value_key(raw_key)
                        ? key.value_copy_element() : key;
                  raw_key = stored.peek<vvp_object>();
                  obj_key_refs_[raw_key] = stored;
            }
            TYPE copy(value);
            assoc_round_real_value_(copy, shortreal_);
            obj_map_[raw_key] = copy;
      }
      void set(const vvp_vector4_t&key, const TYPE&value)
      {
            const std::string raw_key = vec4_key_(key);
            std::pair<typename std::map<std::string, vec_entry_t>::iterator,
                      bool> result = vec_map_.insert(
                            std::make_pair(raw_key, vec_entry_t()));
            vec_entry_t&entry = result.first->second;
            TYPE stored(value);
            assoc_round_real_value_(stored, shortreal_);
            entry.key = key;
            entry.value = stored;
            if (result.second) {
                  if (vec_unsigned_index_built_)
                        vec_unsigned_index_.insert(&entry);
                  if (vec_signed_index_built_)
                        vec_signed_index_.insert(&entry);
            }
      }

	// Install or replace the fallback without disturbing explicit entries.
	// Aggregate/container elements copy by value, while class handles retain
	// handle semantics, exactly as for ordinary associative-array elements.
      void set_default(const TYPE&value)
      {
            default_value_ = assoc_value_copy_element_(value);
            assoc_round_real_value_(default_value_, shortreal_);
            has_default_ = true;
            has_explicit_default_ = true;
      }

	// IEEE 1800-2017 7.9.11: assigning `'{default: value}' to an
	// associative array replaces the complete array value. Existing entries
	// disappear, while the supplied value becomes the fallback for subsequent
	// reads of absent keys. The fallback is deliberately not represented in
	// any key map, so size/exists/traversal remain entry-only operations.
      void replace_default(const TYPE&value)
      {
            clear();
            set_default(value);
      }

      bool get(const std::string&key, TYPE&value) const
      {
            typename std::map<std::string, TYPE>::const_iterator cur = str_map_.find(key);
            if (cur == str_map_.end()) {
                  if (has_default_)
                        value = default_value_;
                  else
                        return false;
            } else {
                  value = cur->second;
            }
            return true;
      }

      bool get(const vvp_object_t&key, TYPE&value) const
      {
            typename std::map<const vvp_object*, TYPE>::const_iterator cur = obj_map_.find(object_key_(key));
            if (cur == obj_map_.end()) {
                  if (has_default_)
                        value = default_value_;
                  else
                        return false;
            } else {
                  value = cur->second;
            }
            return true;
      }

      bool get(const vvp_vector4_t&key, TYPE&value) const
      {
            typename std::map<std::string, vec_entry_t>::const_iterator cur = vec_map_.find(vec4_key_(key));
            if (cur == vec_map_.end()) {
                  if (has_default_)
                        value = default_value_;
                  else
                        return false;
            } else {
                  value = cur->second.value;
            }
            return true;
      }

      void shallow_copy(const vvp_object*obj) override
      {
            const vvp_assoc_map<TYPE>*that = dynamic_cast<const vvp_assoc_map<TYPE>*>(obj);
            assert(that);
            if (that == this)
                  return;
            element_refs_detach_all_();
            const vvp_container_layout_t destination_layout =
                  declared_container_layout();
            copy_from_(*that);
              /* Assignment changes the associative-array value, never the
               * destination declaration. Do not import layout metadata from
               * the source, even when this legacy destination has none. */
            set_declared_container_layout(destination_layout);
            inherit_rand_modes(*that);
            inherit_randc_histories(*that);
            touch();
      }

      vvp_object* duplicate(void) const override
      {
            vvp_assoc_map<TYPE>*that = new vvp_assoc_map<TYPE>(shortreal_);
            that->copy_from_(*this);
            copy_declared_queue_layout_metadata_to(that);
            that->inherit_rand_modes(*this);
            that->inherit_randc_histories(*this);
            return that;
      }

    protected:
      void apply_declared_container_layout_own(
	    const vvp_container_layout_t&layout) override
      {
	    if (!layout)
		  return;
	    const bool shortreal =
		  vvp_container_layout_element_shortreal(layout.get());
	    if (shortreal_ == shortreal)
		  return;
	    shortreal_ = shortreal;
	    if (!shortreal)
		  return;
	    for (typename std::map<std::string, TYPE>::iterator cur =
		       str_map_.begin(); cur != str_map_.end(); ++cur)
		  assoc_round_real_value_(cur->second, true);
	    for (typename std::map<const vvp_object*, TYPE>::iterator cur =
		       obj_map_.begin(); cur != obj_map_.end(); ++cur)
		  assoc_round_real_value_(cur->second, true);
	    for (typename std::map<std::string, vec_entry_t>::iterator cur =
		       vec_map_.begin(); cur != vec_map_.end(); ++cur)
		  assoc_round_real_value_(cur->second.value, true);
	    if (has_default_)
		  assoc_round_real_value_(default_value_, true);
      }

      void rebind_declared_element_container_layout(
	    const vvp_container_layout_t&element_layout) override
      {
	    if (!has_default_ && assoc_make_fixed_default_(
		  default_value_, element_layout))
		  has_default_ = true;
	    for (typename std::map<std::string, TYPE>::iterator cur =
		       str_map_.begin(); cur != str_map_.end(); ++cur)
		  assoc_rebind_container_layout_(cur->second, element_layout);
	    for (typename std::map<const vvp_object*, TYPE>::iterator cur =
		       obj_map_.begin(); cur != obj_map_.end(); ++cur)
		  assoc_rebind_container_layout_(cur->second, element_layout);
	    for (typename std::map<std::string, vec_entry_t>::iterator cur =
		       vec_map_.begin(); cur != vec_map_.end(); ++cur)
		  assoc_rebind_container_layout_(cur->second.value,
					 element_layout);
	    if (has_default_)
		  assoc_rebind_container_layout_(default_value_, element_layout);
      }

    private:
      struct vec_entry_t {
            vvp_vector4_t key;
            TYPE value;
      };

      struct vec_entry_less_t {
            explicit vec_entry_less_t(bool signed_order = false)
                  : signed_order_(signed_order) { }
            bool operator()(const vec_entry_t*lhs,
                            const vec_entry_t*rhs) const
            {
                  return compare_vec_keys_(lhs->key, rhs->key,
                                           signed_order_) < 0;
            }
            bool signed_order_;
      };

      typedef std::set<const vec_entry_t*, vec_entry_less_t> vec_index_t;

      void copy_from_(const vvp_assoc_map<TYPE>&that)
      {
            vec_unsigned_index_.clear();
            vec_signed_index_.clear();
            vec_unsigned_index_built_ = false;
            vec_signed_index_built_ = false;
            str_map_ = that.str_map_;
            for (typename std::map<std::string, TYPE>::iterator cur =
                       str_map_.begin(); cur != str_map_.end(); ++cur) {
                  cur->second = assoc_value_copy_element_(cur->second);
                  assoc_round_real_value_(cur->second, shortreal_);
            }

            obj_map_ = that.obj_map_;
            obj_key_refs_ = that.obj_key_refs_;
            for (typename std::map<const vvp_object*, TYPE>::iterator cur =
                       obj_map_.begin(); cur != obj_map_.end(); ++cur) {
                  cur->second = assoc_value_copy_element_(cur->second);
                  assoc_round_real_value_(cur->second, shortreal_);
            }

            vec_map_ = that.vec_map_;
            for (typename std::map<std::string, vec_entry_t>::iterator cur =
                       vec_map_.begin(); cur != vec_map_.end(); ++cur) {
                  cur->second.value =
                        assoc_value_copy_element_(cur->second.value);
                  assoc_round_real_value_(cur->second.value, shortreal_);
            }

            has_default_ = that.has_default_;
            has_explicit_default_ = that.has_explicit_default_;
            default_value_ = assoc_value_copy_element_(that.default_value_);
            assoc_round_real_value_(default_value_, shortreal_);
      }

      static void assign_key_(std::string&dst, const std::string&src)
      { dst = src; }

	// A struct key is handed out as a copy, so the caller cannot mutate
	// the stored key in place.
      static void assign_key_(vvp_object_t&dst, const vvp_object*src)
      {
            dst = const_cast<vvp_object*>(src);
            if (vvp_assoc_value_key(src)) dst = dst.value_copy_element();
      }

      static void assign_key_(vvp_vector4_t&dst, const vec_entry_t&src)
      { dst = src.key; }

      template <class MAP, class KEY>
      static bool first_key_(const MAP&map, KEY&key)
      {
            if (map.empty())
                  return false;
            assign_key_(key, map.begin()->first);
            return true;
      }

      static int compare_vec_keys_(const vvp_vector4_t&lhs,
                                   const vvp_vector4_t&rhs,
                                   bool signed_order)
      {
            const unsigned lhs_wid = lhs.size();
            const unsigned rhs_wid = rhs.size();
            const bool lhs_negative = signed_order && lhs_wid
                  && lhs.value(lhs_wid-1) == BIT4_1;
            const bool rhs_negative = signed_order && rhs_wid
                  && rhs.value(rhs_wid-1) == BIT4_1;

              // A signed two's-complement value with its sign bit set sorts
              // before every non-negative value. Within each sign half the
              // ordinary most-significant-bit-first order is already numeric.
            if (lhs_negative != rhs_negative)
                  return lhs_negative ? -1 : 1;

            const unsigned wid = lhs_wid > rhs_wid ? lhs_wid : rhs_wid;
            for (unsigned pos = wid ; pos > 0 ; pos -= 1) {
                  const unsigned bit = pos - 1;
                  const vvp_bit4_t lhs_bit = bit < lhs_wid
                        ? lhs.value(bit)
                        : (lhs_negative ? BIT4_1 : BIT4_0);
                  const vvp_bit4_t rhs_bit = bit < rhs_wid
                        ? rhs.value(bit)
                        : (rhs_negative ? BIT4_1 : BIT4_0);
                  if (lhs_bit == rhs_bit)
                        continue;

                    // Integral keys normally contain only 0/1. Retain a
                    // deterministic total order for X/Z keys as well, matching
                    // the existing raw-key alphabet instead of treating two
                    // distinct keys as equal.
                  const char lhs_code = vvp_bit4_to_ascii(lhs_bit);
                  const char rhs_code = vvp_bit4_to_ascii(rhs_bit);
                  return lhs_code < rhs_code ? -1 : 1;
            }

              // Equal numeric keys compare equal here as well as in the map
              // identity, so traversal probes with a different width still
              // find the canonical entry.
            return 0;
      }

      const vec_index_t& vec_index_(bool signed_order) const
      {
            if (signed_order) {
                  if (!vec_signed_index_built_) {
                        for (typename std::map<std::string, vec_entry_t>::const_iterator cur =
                                   vec_map_.begin(); cur != vec_map_.end(); ++cur)
                              vec_signed_index_.insert(&cur->second);
                        vec_signed_index_built_ = true;
                  }
                  return vec_signed_index_;
            }
            if (!vec_unsigned_index_built_) {
                  for (typename std::map<std::string, vec_entry_t>::const_iterator cur =
                             vec_map_.begin(); cur != vec_map_.end(); ++cur)
                        vec_unsigned_index_.insert(&cur->second);
                  vec_unsigned_index_built_ = true;
            }
            return vec_unsigned_index_;
      }

      bool first_vec_key_(vvp_vector4_t&key, bool signed_order) const
      {
            const vec_index_t&index = vec_index_(signed_order);
            if (index.empty())
                  return false;
            assign_key_(key, **index.begin());
            return true;
      }

      template <class MAP, class KEY>
      static bool last_key_(const MAP&map, KEY&key)
      {
            if (map.empty())
                  return false;
            typename MAP::const_iterator cur = map.end();
            --cur;
            assign_key_(key, cur->first);
            return true;
      }

      bool last_vec_key_(vvp_vector4_t&key, bool signed_order) const
      {
            const vec_index_t&index = vec_index_(signed_order);
            if (index.empty())
                  return false;
            assign_key_(key, **index.rbegin());
            return true;
      }

      static bool next_key_(const std::map<std::string, TYPE>&map, std::string&key)
      {
            typename std::map<std::string, TYPE>::const_iterator cur = map.upper_bound(key);
            if (cur == map.end())
                  return false;
            key = cur->first;
            return true;
      }

      bool next_key_(const std::map<const vvp_object*, TYPE>&map, vvp_object_t&key) const
      {
            typename std::map<const vvp_object*, TYPE>::const_iterator cur =
                  map.upper_bound(object_key_(key));
            if (cur == map.end())
                  return false;
            assign_key_(key, cur->first);
            return true;
      }

      bool next_vec_key_(vvp_vector4_t&key, bool signed_order) const
      {
            const vec_index_t&index = vec_index_(signed_order);
            vec_entry_t probe;
            probe.key = key;
            typename vec_index_t::const_iterator cur = index.upper_bound(&probe);
            if (cur == index.end())
                  return false;
            assign_key_(key, **cur);
            return true;
      }

      static bool prev_key_(const std::map<std::string, TYPE>&map, std::string&key)
      {
            typename std::map<std::string, TYPE>::const_iterator cur = map.lower_bound(key);
            if (cur == map.begin())
                  return false;
            if (cur == map.end() || cur->first >= key)
                  --cur;
            key = cur->first;
            return true;
      }

      bool prev_key_(const std::map<const vvp_object*, TYPE>&map, vvp_object_t&key) const
      {
            const vvp_object*raw_key = object_key_(key);
            typename std::map<const vvp_object*, TYPE>::const_iterator cur = map.lower_bound(raw_key);
            if (cur == map.begin())
                  return false;
            if (cur == map.end() || !(cur->first < raw_key))
                  --cur;
            assign_key_(key, cur->first);
            return true;
      }

      bool prev_vec_key_(vvp_vector4_t&key, bool signed_order) const
      {
            const vec_index_t&index = vec_index_(signed_order);
            vec_entry_t probe;
            probe.key = key;
            typename vec_index_t::const_iterator cur = index.lower_bound(&probe);
            if (cur == index.begin())
                  return false;
            if (cur == index.end() ||
                compare_vec_keys_((*cur)->key, key, signed_order) >= 0)
                  --cur;
            assign_key_(key, **cur);
            return true;
      }

      bool peek_entry(size_t pos, std::string&key_text,
		      vvp_vector4_t&val_vec, double&val_real,
		      std::string&val_str, int&val_kind,
		      bool signed_order = false,
		      bool*string_key = nullptr,
		      vvp_object_t*object_value = nullptr) const override
      {
	    if (string_key) *string_key = pos < str_map_.size();
	    if (pos < str_map_.size()) {
		  typename std::map<std::string, TYPE>::const_iterator cur
			= str_map_.begin();
		  std::advance(cur, pos);
		  key_text = cur->first;
		  val_kind = assign_entry_val_(cur->second, val_vec,
					       val_real, val_str, object_value);
		  return true;
	    }
	    pos -= str_map_.size();
	    if (pos < obj_map_.size()) {
		  typename std::map<const vvp_object*, TYPE>::const_iterator cur
			= obj_map_.begin();
		  std::advance(cur, pos);
		  key_text = "<object>";
		  val_kind = assign_entry_val_(cur->second, val_vec,
					       val_real, val_str, object_value);
		  return true;
	    }
	    pos -= obj_map_.size();
	    if (pos < vec_map_.size()) {
		  const vec_entry_t&entry = vec_entry_at_(pos, signed_order);
		    // Render the stored key vector as decimal for the caller.
		  char kbuf[128];
		  unsigned cap = entry.key.size() * 30103ULL / 100000 + 3;
		  std::vector<char> wide;
		  if (cap > sizeof kbuf) wide.resize(cap);
		  char*buf = wide.empty() ? kbuf : wide.data();
		  vpip_vec4_to_dec_str(entry.key, buf, cap, signed_order);
		  key_text = buf;
		  val_kind = assign_entry_val_(entry.value, val_vec,
					       val_real, val_str, object_value);
		  return true;
	    }
	    return false;
      }

	  bool get_vec4_bitstream(unsigned key_kind, bool signed_order,
				  vvp_vector4_t&stream) const override
	  {
	    std::vector<const TYPE*> values;
	    if (key_kind == 0) {
		  for (typename std::map<std::string, TYPE>::const_iterator cur =
			     str_map_.begin(); cur != str_map_.end(); ++cur)
			values.push_back(&cur->second);
	    } else if (key_kind == 1) {
		  for (typename std::map<const vvp_object*, TYPE>::const_iterator cur =
			     obj_map_.begin(); cur != obj_map_.end(); ++cur)
			values.push_back(&cur->second);
	    } else if (key_kind == 2) {
		  const vec_index_t&index = vec_index_(signed_order);
		  for (typename vec_index_t::const_iterator cur = index.begin();
		       cur != index.end(); ++cur)
			values.push_back(&(*cur)->value);
	    } else {
		  return false;
	    }
	    return make_vec4_bitstream_(values, stream);
	  }

      bool peek_entry_identity(size_t pos, int&key_kind,
			       std::string&str_key,
			       const vvp_object*&obj_key,
			       vvp_vector4_t&vec_key,
			       vvp_object_t&obj_val) const override
      {
	    if (pos < str_map_.size()) {
		  typename std::map<std::string, TYPE>::const_iterator cur
			= str_map_.begin();
		  std::advance(cur, pos);
		  key_kind = 0;
		  str_key = cur->first;
		  assign_object_val_(cur->second, obj_val);
		  return true;
	    }
	    pos -= str_map_.size();
	    if (pos < obj_map_.size()) {
		  typename std::map<const vvp_object*, TYPE>::const_iterator cur
			= obj_map_.begin();
		  std::advance(cur, pos);
		  key_kind = 1;
		  obj_key = cur->first;
		  assign_object_val_(cur->second, obj_val);
		  return true;
	    }
	    pos -= obj_map_.size();
	    if (pos < vec_map_.size()) {
		  typename std::map<std::string, vec_entry_t>::const_iterator cur
			= vec_map_.begin();
		  std::advance(cur, pos);
		  key_kind = 2;
		  vec_key = cur->second.key;
		  assign_object_val_(cur->second.value, obj_val);
		  return true;
	    }
	    return false;
      }

      int peek_default(vvp_vector4_t&vec, double&real, std::string&str,
                       vvp_object_t&object) const override
      {
	    return has_explicit_default_ ? assign_entry_val_(
		  default_value_, vec, real, str, &object) : -1;
      }

      bool poke_entry(size_t pos, const vvp_vector4_t&val_vec,
		      double val_real, const std::string&val_str,
		      int val_kind, bool signed_order = false) override
      {
	    if (pos < str_map_.size()) {
		  typename std::map<std::string, TYPE>::iterator cur
			= str_map_.begin();
		  std::advance(cur, pos);
		            return poke_entry_val_(cur->second, val_vec,
					 val_real, val_str, val_kind);
    }
    pos -= str_map_.size();
    if (pos < obj_map_.size()) {
		  typename std::map<const vvp_object*, TYPE>::iterator cur
			= obj_map_.begin();
		  std::advance(cur, pos);
		  return poke_entry_val_(cur->second, val_vec,
					 val_real, val_str, val_kind);
    }
    pos -= obj_map_.size();
    if (pos < vec_map_.size()) {
		  vec_entry_t&entry = const_cast<vec_entry_t&>(
			vec_entry_at_(pos, signed_order));
		  return poke_entry_val_(entry.value, val_vec,
					 val_real, val_str, val_kind);
	    }
	    return false;
      }

	// The POS-th vector-keyed entry: in map order, or in signed key
	// order for a signed index type.
      const vec_entry_t& vec_entry_at_(size_t pos, bool signed_order) const
      {
	    if (!signed_order) {
		  typename std::map<std::string, vec_entry_t>::const_iterator cur
			= vec_map_.begin();
		  std::advance(cur, pos);
		  return cur->second;
	    }
	    const vec_index_t&index = vec_index_(true);
	    typename vec_index_t::const_iterator cur = index.begin();
	    std::advance(cur, pos);
	    return **cur;
      }

    private:
	// Overload set routing the stored value into the right VPI
	// payload slot; returns the val_kind tag.
      static int assign_entry_val_(const vvp_vector4_t&src2, vvp_vector4_t&vv,
				   double&, std::string&, vvp_object_t*)
      { vv = src2; return 0; }
      static bool vec4_entry_width_(const vvp_vector4_t&src, unsigned&width)
	  { width = src.size(); return true; }
      template <class VALUE>
      static bool vec4_entry_width_(const VALUE&, unsigned&)
	  { return false; }
      static void set_vec4_entry_(const vvp_vector4_t&src,
				  vvp_vector4_t&dst, unsigned offset)
	  { dst.set_vec(offset, src); }
      template <class VALUE>
      static void set_vec4_entry_(const VALUE&, vvp_vector4_t&, unsigned)
	  { }
      static bool make_vec4_bitstream_(
	    const std::vector<const TYPE*>&values, vvp_vector4_t&stream)
	  {
	    size_t total = 0;
	    for (size_t idx = 0; idx < values.size(); idx += 1) {
		  unsigned width = 0;
		  if (!vec4_entry_width_(*values[idx], width)
		      || width > UINT_MAX - total)
			return false;
		  total += width;
	    }
	    stream = vvp_vector4_t(static_cast<unsigned>(total), BIT4_0);
	    unsigned offset = stream.size();
	    for (size_t idx = 0; idx < values.size(); idx += 1) {
		  unsigned width = 0;
		  if (!vec4_entry_width_(*values[idx], width)) return false;
		  offset -= width;
		  set_vec4_entry_(*values[idx], stream, offset);
	    }
	    return true;
	  }
      static int assign_entry_val_(const double&src2, vvp_vector4_t&,
				   double&rv, std::string&, vvp_object_t*)
      { rv = src2; return 1; }
      static int assign_entry_val_(const std::string&src2, vvp_vector4_t&,
				   double&, std::string&sv, vvp_object_t*)
      { sv = src2; return 2; }
      static int assign_entry_val_(const vvp_object_t&src, vvp_vector4_t&,
				   double&, std::string&, vvp_object_t*dst)
      {
	    if (dst) *dst = src;
	    return 3;
      }
      bool poke_entry_val_(TYPE&dst, const vvp_vector4_t&vv, double rv,
			   const std::string&sv, int kind)
      {
	    if (!update_entry_val_(dst, vv, rv, sv, kind))
		  return false;
	    assoc_round_real_value_(dst, shortreal_);
	    return true;
      }
      template <class VALUE>
      static void assign_object_val_(const VALUE&, vvp_object_t&) { }
      static void assign_object_val_(const vvp_object_t&src, vvp_object_t&dst)
      { dst = src; }

	// M12-4: overload set routing a VPI put into the stored value
	// (mirrors assign_entry_val_). A vec4 store is resized to the
	// existing entry's width so a 32-bit vpiIntVal put cannot
	// widen an 8-bit element.
      static bool update_entry_val_(vvp_vector4_t&dst, const vvp_vector4_t&vv,
				    double, const std::string&, int kind)
      {
	    if (kind != 0) return false;
	    if (dst.size() > 0 && vv.size() != dst.size()) {
		  vvp_vector4_t sized (dst.size(), BIT4_0);
		  for (unsigned b = 0 ; b < dst.size() && b < vv.size() ; b += 1)
			sized.set_bit(b, vv.value(b));
		  dst = sized;
	    } else {
		  dst = vv;
	    }
	    return true;
      }
      static bool update_entry_val_(double&dst, const vvp_vector4_t&,
				    double rv, const std::string&, int kind)
      { if (kind != 1) return false; dst = rv; return true; }
      static bool update_entry_val_(std::string&dst, const vvp_vector4_t&,
				    double, const std::string&sv, int kind)
      { if (kind != 2) return false; dst = sv; return true; }
      static bool update_entry_val_(vvp_object_t&, const vvp_vector4_t&,
				    double, const std::string&, int)
      { return false; }

    protected:
      bool shortreal_;
      bool has_default_;
      bool has_explicit_default_;
      TYPE default_value_;
      std::map<std::string, TYPE> str_map_;
      // Object identity and ordering use the raw pointer, while this parallel
      // map owns one handle for every live key. Without the retained handle an
      // automatic key can be destroyed and its address reused, aliasing an
      // unrelated later key in obj_map_.
      std::map<const vvp_object*, TYPE> obj_map_;
      std::map<const vvp_object*, vvp_object_t> obj_key_refs_;

      const vvp_object* stored_value_key_(const vvp_object*key) const override
      {
	    // ponytail: linear scan; add a value-ordered index if struct-keyed
	    // maps ever get large.
            for (typename std::map<const vvp_object*, vvp_object_t>::const_iterator
                       cur = obj_key_refs_.begin(); cur != obj_key_refs_.end(); ++cur)
                  if (vvp_assoc_object_keys_equal(cur->first, key))
                        return cur->first;
            return key;
      }
      std::map<std::string, vec_entry_t> vec_map_;
      mutable vec_index_t vec_unsigned_index_;
      mutable vec_index_t vec_signed_index_;
      mutable bool vec_unsigned_index_built_;
      mutable bool vec_signed_index_built_;
};

typedef vvp_assoc_map<double> vvp_assoc_real;
typedef vvp_assoc_map<std::string> vvp_assoc_string;
typedef vvp_assoc_map<vvp_vector4_t> vvp_assoc_vec4;
typedef vvp_assoc_map<vvp_object_t> vvp_assoc_object;

#endif /* IVL_vvp_assoc_H */
