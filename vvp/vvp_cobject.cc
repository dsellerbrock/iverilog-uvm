/*
 * Copyright (c) 2012-2013 Stephen Williams (steve@icarus.com)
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

# include  "vvp_cobject.h"
# include  "class_type.h"
# include  "vvp_net.h"
# include  "vvp_net_sig.h"
# include  "event.h"
# include  "vvp_darray.h"
# include  "vvp_assoc.h"
# include  <algorithm>
# include  <atomic>
# include  <iostream>
# include  <cassert>
# include  <cstdio>

using namespace std;

static bool property_holds_object_value_(const class_type*defn, size_t pid)
{
      if (!defn || pid >= defn->property_count()) return false;
      const string&bt = defn->property_base_type(pid);
      if (bt == "o" || bt.compare(0, 3, "oc:") == 0) return true;
      return !bt.empty()
	    && (bt[0] == 'D' || bt[0] == 'Q' || bt[0] == 'M');
}

extern bool vvp_object_value_equal(const vvp_object_t&left,
                                   const vvp_object_t&right);
extern void vvp_covgrp_finalize_parent_bins(vvp_cobject*cobj);
extern void vvp_covgrp_parent_property_changed(vvp_cobject*parent,
					       unsigned property, int edge_mask);

static uint64_t next_class_object_id_()
{
      static std::atomic<uint64_t> next_id(1);
      return next_id.fetch_add(1, std::memory_order_relaxed);
}

vvp_cobject::vvp_cobject(const class_type*defn)
: defn_(defn), object_id_(next_class_object_id_()),
  properties_(defn->instance_new()),
  union_active_member_(defn->is_tagged_union_type()
		       && defn->property_count() ? 0 : -1), union_vec4_(0),
  instance_constant_initialized_(defn->property_count(), false),
  instance_constant_reassignment_reported_(defn->property_count(), false),
  rand_mode_(defn->property_count(), true),
  constraint_mode_(defn->constraint_count(), true),
  active_constraints_(defn->constraint_count())
{
      unsigned union_width = defn_->union_vec4_width();
      if (union_width)
	    union_vec4_ = new vvp_vector4_t(
		  union_width, defn_->union_is_four_state() ? BIT4_X : BIT4_0);
	// Keep every live covergroup instance registered. Event-driven sampling
	// walks the relevant type's list, and cumulative coverage needs the live
	// instances' effective option.at_least values.
	if (defn->is_covergroup())
	    defn->covgrp_live_add(this);
}

void vvp_cobject::attach_toggle_point(vvp_toggle_point*point)
{
      if (!point) return;
      for (vvp_toggle_point*cur : toggle_points_)
	    if (cur == point) return;
      toggle_points_.push_back(point);
      sample_toggle_();
}

void vvp_cobject::detach_toggle_point(vvp_toggle_point*point)
{
      for (size_t idx = 0; idx < toggle_points_.size(); idx += 1) {
	    if (toggle_points_[idx] != point) continue;
	    toggle_points_.erase(toggle_points_.begin() + idx);
	    return;
      }
}

void vvp_cobject::sample_toggle_() const
{
      if (toggle_points_.empty() || !defn_ || !defn_->is_struct_type())
	    return;
      if (defn_->is_union_type()) {
	    if (!union_vec4_) return;
	    for (vvp_toggle_point*point : toggle_points_)
		  if (point->collecting)
			point->sample_word(0, *union_vec4_);
	    return;
      }
      unsigned offset = 0;
      for (size_t pid = 0; pid < defn_->property_count(); pid += 1) {
	    unsigned width;
	    uint64_t count;
	    if (!defn_->toggle_coverage_property(pid, width, count))
		  continue;
	    for (uint64_t idx = 0; idx < count; idx += 1) {
		  vvp_vector4_t value;
		  defn_->get_vec4(properties_, pid, value, idx);
		  for (vvp_toggle_point*point : toggle_points_)
			if (point->collecting)
			      point->sample_word(offset, value);
		  offset += width;
	    }
      }
}

/*
 * M3B-5 (IEEE 1800-2017 18.13): the object's own RNG.
 *
 * xorshift64* -- one 64-bit word of state, so get_randstate() is just
 * that word printed, and set_randstate() reads it back exactly. 18.13.3
 * leaves the string's contents implementation-defined; it only has to
 * round-trip through this implementation, which the tagged prefix below
 * lets us check.
 */
static const char rng_state_tag[] = "ivl1:";

void vvp_cobject::rng_srandom(int32_t seed)
{
	// A zero state is the one xorshift64* fixed point (it would emit
	// only zeroes), and srandom(0) is perfectly legal, so fold the seed
	// through splitmix64 first. That also spreads adjacent seeds --
	// srandom(1) and srandom(2) must not give correlated streams.
      uint64_t z = (uint64_t)(uint32_t)seed + 0x9E3779B97F4A7C15ull;
      z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
      z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
      z = z ^ (z >> 31);
      rng_state_ = z ? z : 0x9E3779B97F4A7C15ull;
      rng_seeded_ = true;
}

uint32_t vvp_cobject::rng_next()
{
      if (! rng_seeded_)
	    rng_srandom(0);
      uint64_t x = rng_state_;
      x ^= x >> 12;
      x ^= x << 25;
      x ^= x >> 27;
      rng_state_ = x;
      return (uint32_t)((x * 0x2545F4914F6CDD1Dull) >> 32);
}

std::string vvp_cobject::rng_get_state() const
{
      char buf[32];
	// Report the state even if the object has never been seeded, so
	// get_randstate() then set_randstate() round-trips either way.
      uint64_t st = rng_seeded_ ? rng_state_ : 0;
      snprintf(buf, sizeof buf, "%s%016llx", rng_state_tag,
	       (unsigned long long)st);
      return std::string(buf);
}

bool vvp_cobject::rng_set_state(const std::string&state)
{
      size_t tag_len = sizeof rng_state_tag - 1;
      if (state.compare(0, tag_len, rng_state_tag) != 0)
	    return false;

      uint64_t st = 0;
      if (sscanf(state.c_str() + tag_len, "%16llx",
		 (unsigned long long*)&st) != 1)
	    return false;

	// A state of 0 means "was never seeded" (see rng_get_state), so
	// restoring it puts the object back in that state rather than
	// installing the generator's fixed point.
      if (st == 0) {
	    rng_state_ = 0;
	    rng_seeded_ = false;
	    return true;
      }
      rng_state_ = st;
      rng_seeded_ = true;
      return true;
}

bool vvp_cobject::rand_mode(size_t pid) const
{
	// A dynamic array / queue / associative array is one property slot but
	// contains independently controlled unpacked variables. The aggregate
	// helper is internal (the IEEE query form still requires one index).
      if (pid < defn_->property_count()) {
	    if (!defn_->property_dimensions(pid).empty()) {
		  uint64_t count = defn_->property_array_size(pid);
		  for (uint64_t leaf = 0; leaf < count; ++leaf)
			if (!rand_mode(pid, (size_t)leaf)) return false;
		  return true;
	    }
	    const std::string&bt = defn_->property_base_type(pid);
	    vvp_object_t obj;
	    if (property_holds_object_value_(defn_, pid))
		  const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
	    if (vvp_darray*array = obj.peek<vvp_darray>()) {
		  if (array->get_size() == 0) {
			if (defn_->property_is_static(pid))
			      return defn_->static_rand_mode(pid, 0);
			return pid < rand_mode_.size() ? rand_mode_[pid] : true;
		  }
		  for (size_t idx = 0 ; idx < array->get_size() ; idx += 1)
			if (!array->rand_mode(idx)) return false;
		  return true;
	    }
	    if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>()) {
		  if (assoc->size() == 0) {
			if (defn_->property_is_static(pid))
			      return defn_->static_rand_mode(pid, 0);
			return pid < rand_mode_.size() ? rand_mode_[pid] : true;
		  }
		  // all-enabled = !any disabled; enumerate typed keys.
		  std::string skey;
		  for (bool ok = assoc->first_key(skey); ok; ok = assoc->next_key(skey))
			if (!assoc->rand_mode(skey)) return false;
		  vvp_object_t okey;
		  for (bool ok = assoc->first_key(okey); ok; ok = assoc->next_key(okey))
			if (!assoc->rand_mode(okey)) return false;
		  vvp_vector4_t vkey;
		  for (bool ok = assoc->first_key(vkey); ok; ok = assoc->next_key(vkey))
			if (!assoc->rand_mode(vkey)) return false;
		  return true;
	    }
	    if (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q'
				 || bt[0] == 'M'))
		  return defn_->property_is_static(pid)
			? defn_->static_rand_mode(pid, 0)
			: (pid < rand_mode_.size() ? rand_mode_[pid] : true);
      }
      uint64_t count = pid < defn_->property_count()
	    ? defn_->property_array_size(pid) : 1;
      if (count < 1) count = 1;
      for (uint64_t leaf = 0 ; leaf < count ; leaf += 1)
	    if (!rand_mode(pid, (size_t)leaf)) return false;
      return true;
}

bool vvp_cobject::rand_mode(size_t pid, size_t leaf) const
{
	// Sequential dynamic containers use their current positional element
	// identity. Queue mutation hooks move this state with shifted elements.
      if (pid < defn_->property_count()
	  && defn_->property_dimensions(pid).empty()) {
	    const std::string&bt = defn_->property_base_type(pid);
	    if (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q')) {
		  vvp_object_t obj;
		  const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
		  if (vvp_darray*array = obj.peek<vvp_darray>())
			return array->rand_mode(leaf);
		  return false;
	    }
      }
      if (pid < defn_->property_count() && defn_->property_is_static(pid))
	    return defn_->static_rand_mode(pid, leaf);
      if (pid >= rand_mode_.size()) return true;
      uint64_t count = defn_->property_array_size(pid);
      if (count < 1) count = 1;
      if (leaf >= count) return false;
      std::map<randc_key_t, bool>::const_iterator it =
	    rand_mode_leaves_.find(randc_key_t(pid, leaf));
      if (it != rand_mode_leaves_.end()) return it->second;
      return rand_mode_[pid];
}

bool vvp_cobject::rand_mode_for_randomization(size_t pid, size_t leaf) const
{
      if (pid < defn_->property_count()
	  && defn_->property_dimensions(pid).empty()) {
	    const std::string&bt = defn_->property_base_type(pid);
	    if (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q')) {
		  vvp_object_t obj;
		  const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
		  if (vvp_darray*array = obj.peek<vvp_darray>())
			return leaf < array->get_size()
			      ? array->rand_mode(leaf)
			      : array->rand_mode_default();
		    // A nil container has no existing element, but solver-created
		    // elements inherit the property-wide active state.
		  return defn_->property_is_static(pid)
			? defn_->static_rand_mode(pid, 0)
			: (pid < rand_mode_.size() ? rand_mode_[pid] : true);
	    }
	    if (!bt.empty() && bt[0] == 'M') {
		  vvp_object_t obj;
		  const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
		  if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>())
			return assoc->rand_mode_at(leaf);
		  return false;
	    }
      }
      return rand_mode(pid, leaf);
}

bool vvp_cobject::rand_mode_any(size_t pid) const
{
      if (pid < defn_->property_count()) {
	    const std::string&bt = defn_->property_base_type(pid);
	    if (!defn_->property_dimensions(pid).empty()) {
		  uint64_t count = defn_->property_array_size(pid);
		  for (uint64_t leaf = 0; leaf < count; ++leaf)
			if (rand_mode(pid, (size_t)leaf)) return true;
		    // A queue element can be active even when its fixed
		    // array slot is inactive for size randomization.
		  if (!bt.empty() && bt[0] == 'Q') {
			for (uint64_t leaf = 0; leaf < count; ++leaf) {
			      vvp_object_t obj;
			      const_cast<vvp_cobject*>(this)->get_object(pid, obj, (size_t)leaf);
			      if (vvp_darray*queue = obj.peek<vvp_darray>())
				    if (queue->rand_mode_any()) return true;
			}
		  }
		  return false;
	    }
	    bool object_backed = bt == "o" || bt.compare(0, 3, "oc:") == 0
		  || (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q'
				      || bt[0] == 'M'));
	    if (object_backed) {
		  vvp_object_t obj;
		  const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
		  if (vvp_cobject*aggregate = obj.peek<vvp_cobject>()) {
			if (aggregate->get_defn()->is_struct_type()
			    && !aggregate->get_defn()->is_union_type()) {
			      const class_type*members = aggregate->get_defn();
			      for (size_t member = 0; member < members->property_count(); ++member)
				    if (members->property_is_rand(member)
					&& aggregate->rand_mode_any(member)) return true;
			      return false;
			}
		  }
		  if (vvp_darray*array = obj.peek<vvp_darray>()) {
			if (array->get_size()) return array->rand_mode_any();
			return defn_->property_is_static(pid)
			      ? defn_->static_rand_mode(pid, 0)
			      : (pid < rand_mode_.size() ? rand_mode_[pid] : true);
		  }
		  if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>()) {
			if (assoc->size()) return assoc->rand_mode_any();
			return defn_->property_is_static(pid)
			      ? defn_->static_rand_mode(pid, 0)
			      : (pid < rand_mode_.size() ? rand_mode_[pid] : true);
		  }
		  if (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q'
				      || bt[0] == 'M'))
			return defn_->property_is_static(pid)
			      ? defn_->static_rand_mode(pid, 0)
			      : (pid < rand_mode_.size() ? rand_mode_[pid] : true);
	    }
      }
      if (pid < defn_->property_count() && defn_->property_is_static(pid))
	    return defn_->static_rand_mode_any(pid);
      uint64_t count = pid < defn_->property_count()
	    ? defn_->property_array_size(pid) : 1;
      if (count < 1) count = 1;
      for (uint64_t leaf = 0 ; leaf < count ; leaf += 1)
	    if (rand_mode(pid, (size_t)leaf)) return true;
      return false;
}

static void erase_rand_mode_leaves_(
	    std::map<vvp_cobject::randc_key_t, bool>&modes, size_t pid)
{
      std::map<vvp_cobject::randc_key_t, bool>::iterator it =
	    modes.lower_bound(vvp_cobject::randc_key_t(pid, 0));
      while (it != modes.end() && it->first.pid == pid)
	    it = modes.erase(it);
}

void vvp_cobject::set_rand_mode(size_t pid, bool mode)
{
      if (pid < defn_->property_count() && defn_->property_is_static(pid)) {
	    defn_->set_static_rand_mode(pid, mode);
	} else if (pid < rand_mode_.size()) {
	    rand_mode_[pid] = mode;
	    erase_rand_mode_leaves_(rand_mode_leaves_, pid);
      }
	// Also update every element that exists now. The stored default on the
	// container makes elements created later inherit this property-wide mode.
	if (pid < defn_->property_count()
	  && defn_->property_dimensions(pid).empty()
	  && property_holds_object_value_(defn_, pid)) {
	    vvp_object_t obj;
	    get_object(pid, obj, 0);
	    if (vvp_darray*array = obj.peek<vvp_darray>())
		  array->set_all_rand_mode(mode);
	    else if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>())
		  assoc->set_all_rand_mode(mode);
	    else if (vvp_cobject*aggregate = obj.peek<vvp_cobject>()) {
		  if (aggregate->get_defn()->is_struct_type()
		      && !aggregate->get_defn()->is_union_type())
			aggregate->set_all_rand_mode(mode);
	    }
      }
	// A fixed array of queues stores each queue's element modes separately
	// from the fixed-array leaf mode. A property-wide call covers both levels.
      if (pid < defn_->property_count()
	  && !defn_->property_dimensions(pid).empty()) {
	    const std::string&bt = defn_->property_base_type(pid);
	    if (!bt.empty() && bt[0] == 'Q') {
		  uint64_t count = defn_->property_array_size(pid);
		  for (uint64_t leaf = 0; leaf < count; ++leaf) {
			vvp_object_t obj;
			get_object(pid, obj, (size_t)leaf);
			if (vvp_darray*array = obj.peek<vvp_darray>())
			      array->set_all_rand_mode(mode);
		  }
	    }
      }
}

void vvp_cobject::set_rand_mode(size_t pid, size_t leaf, bool mode)
{
	// Dynamic arrays and queues store the mode with the live container.
      if (pid < defn_->property_count()
	  && defn_->property_dimensions(pid).empty()) {
	    const std::string&bt = defn_->property_base_type(pid);
	    if (!bt.empty() && (bt[0] == 'D' || bt[0] == 'Q')) {
		  vvp_object_t obj;
		  get_object(pid, obj, 0);
		  if (vvp_darray*array = obj.peek<vvp_darray>())
			array->set_rand_mode(leaf, mode);
		  return;
	    }
      }
      if (pid < defn_->property_count() && defn_->property_is_static(pid)) {
	    defn_->set_static_rand_mode(pid, leaf, mode);
	} else {
	      if (pid >= rand_mode_.size()) return;
	      uint64_t count = defn_->property_array_size(pid);
	      if (count < 1) count = 1;
	      if (leaf >= count) return;
	      randc_key_t key(pid, leaf);
	      if (mode == rand_mode_[pid])
		    rand_mode_leaves_.erase(key);
	      else
		    rand_mode_leaves_[key] = mode;
	}
	// An indexed fixed-array selection of a queue applies to every queue
	// element in that selected word. Later queue-element calls can override
	// those per-element modes independently.
      if (pid < defn_->property_count()
	  && !defn_->property_dimensions(pid).empty()) {
	    const std::string&bt = defn_->property_base_type(pid);
	    if (!bt.empty() && bt[0] == 'Q') {
		  vvp_object_t obj;
		  get_object(pid, obj, leaf);
		  if (vvp_darray*array = obj.peek<vvp_darray>())
			array->set_all_rand_mode(mode);
	    }
      }
}

bool vvp_cobject::rand_mode(size_t pid, const std::string&key) const
{
      vvp_object_t obj;
      const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
      vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>();
      return assoc ? assoc->rand_mode(key) : false;
}

bool vvp_cobject::rand_mode(size_t pid, const vvp_object_t&key) const
{
      vvp_object_t obj;
      const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
      vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>();
      return assoc ? assoc->rand_mode(key) : false;
}

bool vvp_cobject::rand_mode(size_t pid, const vvp_vector4_t&key) const
{
      vvp_object_t obj;
      const_cast<vvp_cobject*>(this)->get_object(pid, obj, 0);
      vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>();
      return assoc ? assoc->rand_mode(key) : false;
}

void vvp_cobject::set_rand_mode(size_t pid, const std::string&key, bool mode)
{
      vvp_object_t obj;
      get_object(pid, obj, 0);
      if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>())
	    assoc->set_rand_mode(key, mode);
}

void vvp_cobject::set_rand_mode(size_t pid, const vvp_object_t&key, bool mode)
{
      vvp_object_t obj;
      get_object(pid, obj, 0);
      if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>())
	    assoc->set_rand_mode(key, mode);
}

void vvp_cobject::set_rand_mode(size_t pid, const vvp_vector4_t&key, bool mode)
{
      vvp_object_t obj;
      get_object(pid, obj, 0);
      if (vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>())
	    assoc->set_rand_mode(key, mode);
}

void vvp_cobject::set_all_rand_mode(bool mode)
{
      for (size_t i = 0 ; i < rand_mode_.size() ; i += 1) {
	    if (defn_->property_is_rand(i))
		  set_rand_mode(i, mode);
      }
}

bool vvp_cobject::constraint_mode(size_t cid) const
{
      if (defn_->constraint_is_static(cid))
	    return defn_->static_constraint_mode(cid);
      if (cid < constraint_mode_.size()) return constraint_mode_[cid];
      return true;
}

void vvp_cobject::set_constraint_mode(size_t cid, bool mode)
{
      if (defn_->constraint_is_static(cid)) {
	    defn_->set_static_constraint_mode(cid, mode);
	    return;
      }
      if (cid >= constraint_mode_.size() || constraint_mode_[cid] == mode)
            return;
      constraint_mode_[cid] = mode;
      if (mode) ++active_constraints_;
      else --active_constraints_;
}

bool vvp_cobject::has_active_constraints(void) const
{
      for (size_t cid = 0; cid < defn_->constraint_count(); ++cid)
	    if (constraint_mode(cid)) return true;
      return false;
}

// Dense randc cycle history is capped at 20 bits (128KB per property).
// Wider scalar properties can use a bounded sparse history when their full
// feasible set is exactly enumerated by the solver.
uint64_t vvp_cobject::randc_period(size_t pid, size_t leaf) const
{
      if (pid >= defn_->property_count()) return 0;
      vvp_vector4_t probe;
      const_cast<vvp_cobject*>(this)->get_vec4(pid, probe, leaf);
      unsigned w = probe.size();
      if (w == 0 || w > 20) return 0;
      return (uint64_t)1 << w;
}

const std::vector<bool>*vvp_cobject::randc_history_find_(
	    const randc_key_t&key) const
{
      size_t pid = key.pid;
      if (pid < defn_->property_count() && defn_->property_is_static(pid))
	    return &defn_->static_randc_history(pid, key.leaf);

      std::map<randc_key_t, std::vector<bool> >::const_iterator it
	    = randc_history_.dense.find(key);
	return it == randc_history_.dense.end() ? 0 : &it->second;
}

std::vector<bool>&vvp_cobject::randc_history_mutable_(const randc_key_t&key)
{
      size_t pid = key.pid;
      if (pid < defn_->property_count() && defn_->property_is_static(pid))
	    return defn_->static_randc_history(pid, key.leaf);
      return randc_history_.dense[key];
}

const std::vector<uint64_t>*vvp_cobject::randc_sparse_history_find_(
	    const randc_key_t&key) const
{
      if (key.pid < defn_->property_count()
	  && defn_->property_is_static(key.pid)) return 0;
      std::map<randc_key_t, std::vector<uint64_t> >::const_iterator it
	    = randc_history_.sparse.find(key);
      return it == randc_history_.sparse.end() ? 0 : &it->second;
}

std::vector<uint64_t>&vvp_cobject::randc_sparse_history_mutable_(
	    const randc_key_t&key)
{
      return randc_history_.sparse[key];
}

bool vvp_cobject::randc_history_full_(const std::vector<bool>&hist,
				      uint64_t period)
{
      if (period == 0 || hist.size() != period)
	    return false;
      for (size_t idx = 0 ; idx < hist.size() ; idx += 1)
	    if (!hist[idx]) return false;
      return true;
}

bool vvp_cobject::randc_container_state_(size_t pid, size_t word,
	    size_t position,
	    vvp_vector4_t&value, std::vector<bool>*&history,
	    std::vector<uint64_t>*&sparse_history) const
{
      history = 0;
      sparse_history = 0;
      if (pid >= defn_->property_count()) return false;
      vvp_object_t object;
      const_cast<vvp_cobject*>(this)->get_object(pid, object, word);
      if (vvp_darray*array = object.peek<vvp_darray>()) {
	    if (position >= array->get_size()) return false;
	    array->get_word((unsigned)position, value);
	    if (value.size() <= 20)
		  history = &array->randc_history(position);
	    else if (value.size() <= 64)
		  sparse_history = &array->randc_sparse_history(position);
	    return value.size() != 0;
      }
      if (vvp_assoc_base*assoc = object.peek<vvp_assoc_base>()) {
	    std::string key_text, string_value;
	    double real_value = 0.0;
	    int value_kind = -1;
	    if (!assoc->peek_entry(position, key_text, value, real_value,
				   string_value, value_kind)
		|| value_kind != 0)
		  return false;
	    if (value.size() <= 20)
		  history = &assoc->randc_history_at(position);
	    return value.size() != 0;
      }
      return false;
}

static bool randc_value_to_uint64_(const vvp_vector4_t&value,
	    uint64_t&actual)
{
      actual = 0;
      if (value.size() > 64) return false;
      for (unsigned bit = 0 ; bit < value.size() ; bit += 1) {
	    vvp_bit4_t digit = value.value(bit);
	    if (digit == BIT4_1)
		  actual |= (uint64_t)1 << bit;
	    else if (digit != BIT4_0)
		  return false;
      }
      return true;
}

void vvp_cobject::randc_transaction_begin()
{
	// A map frame holds one final event per pid. Merging an overlapping
	// same-object randomize would silently collapse two successful calls and
	// let the outer call re-emit the inner value because randc_seen() reads
	// only committed history. Reject that latent path until an ordered event
	// log plus transaction-local history projection is implemented.
      if (!randc_transactions_.empty()) {
	    cerr << "internal error: overlapping randc transactions for class '"
		 << defn_->class_name() << "' are not supported" << endl;
	    abort();
      }
      randc_transactions_.push_back(randc_transaction_t());
}

bool vvp_cobject::randc_transaction_commit()
{
      if (randc_transactions_.empty()) {
	    cerr << "internal error: randc transaction commit without begin"
		 << endl;
	    abort();
      }

      randc_transaction_t pending = randc_transactions_.back();
      randc_transactions_.pop_back();
      assert(randc_transactions_.empty());

      struct resolved_randc_t {
	    randc_key_t key;
	    uint64_t period;
	    uint64_t actual;
	    bool sparse = false;
	    bool permutation = false;
	    randc_pending_t pending;
	    randc_history_state_t::permutation_t permutation_state;
	    std::vector<uint64_t> sparse_history;
	    std::vector<bool>*container_history = 0;
	    std::vector<uint64_t>*container_sparse_history = 0;
      };
      std::vector<resolved_randc_t> resolved;

	// Validate and capture every actual final value before changing any
	// history bank. This makes a multi-property commit atomic even if an
	// unexpected X/Z reaches a supposedly successful solver result.
      for (std::map<randc_key_t, randc_pending_t>::const_iterator it =
		 pending.properties.begin(); it != pending.properties.end(); ++it) {
	    uint64_t period = randc_period(it->first.pid, it->first.leaf);
	    vvp_vector4_t val;
	    get_vec4(it->first.pid, val, it->first.leaf);
	    uint64_t actual = 0;
	    if (!randc_value_to_uint64_(val, actual)) {
			cerr << "warning: successful randomize produced X/Z for randc "
			     << "property '" << defn_->property_name(it->first.pid)
			     << "' leaf " << it->first.leaf
			     << "; history transaction rolled back" << endl;
			 return false;
	    }
	    bool permutation = it->second.permutation;
	    if (permutation
		  && (period != 0 || it->first.pid >= defn_->property_count()
		      || defn_->property_is_static(it->first.pid)
		      || val.size() != it->second.permutation_state.width
		      || val.size() <= 20 || val.size() > 32
		      || actual != it->second.staged_value)) {
		  cerr << "warning: successful randomize has an invalid exact wide "
		       << "randc permutation transaction for property '"
		       << defn_->property_name(it->first.pid) << "'" << endl;
		  return false;
	    }
	    bool sparse = period == 0 && !permutation;
	    if (sparse && (it->first.pid >= defn_->property_count()
		  || defn_->property_is_static(it->first.pid)
		  || val.size() <= 20 || val.size() > 64
		  || !it->second.feasible_domain
		  || it->second.feasible.empty()
		  || it->second.feasible.size() > VVP_RANDC_FEASIBLE_DOMAIN_CAP)) {
		  cerr << "warning: successful randomize has an unsupported wide "
		       << "randc history transaction for property '"
		       << defn_->property_name(it->first.pid) << "'" << endl;
		  return false;
	    }
	    if (sparse && find(it->second.feasible.begin(),
		  it->second.feasible.end(), actual) == it->second.feasible.end()) {
		  cerr << "warning: successful randomize produced a randc value "
		       << "outside its enumerated feasible set for property '"
		       << defn_->property_name(it->first.pid) << "'" << endl;
		  return false;
	    }

	    resolved_randc_t item;
	    item.key = it->first;
	    item.period = period;
	    item.actual = actual;
	    item.sparse = sparse;
	    item.permutation = permutation;
	    item.pending = it->second;
	    item.permutation_state = it->second.permutation_state;
	    resolved.push_back(item);
      }

      for (std::map<randc_transaction_t::container_key_t,
		 randc_pending_t>::const_iterator it =
		 pending.containers.begin(); it != pending.containers.end(); ++it) {
	    vvp_vector4_t val;
	    std::vector<bool>*history = 0;
	    std::vector<uint64_t>*sparse_history = 0;
	    if (!randc_container_state_(it->first.pid, it->first.word,
				it->first.position,
				val, history, sparse_history))
		  continue;
	    unsigned width = val.size();
	    if (width == 0 || width > 64) continue;
	    uint64_t actual = 0;
	    if (!randc_value_to_uint64_(val, actual)) {
		  cerr << "warning: successful randomize produced X/Z for randc "
		       << "container property '"
		       << defn_->property_name(it->first.pid) << "' element "
		       << it->first.position
		       << "; history transaction rolled back" << endl;
		  return false;
	    }
	    if (width > 20) {
		  if (!sparse_history || !it->second.feasible_domain
		      || it->second.feasible.empty()
		      || it->second.feasible.size() > 1024
		      || find(it->second.feasible.begin(),
			     it->second.feasible.end(), actual)
			 == it->second.feasible.end()) {
			cerr << "warning: successful randomize has an unsupported wide "
			     << "randc container history transaction for property '"
			     << defn_->property_name(it->first.pid) << "' element "
			     << it->first.position << endl;
			return false;
		  }
		  resolved_randc_t item;
		  item.key = randc_key_t(it->first.pid, it->first.position);
		  item.actual = actual;
		  item.sparse = true;
		  item.pending = it->second;
		  item.container_sparse_history = sparse_history;
		  resolved.push_back(item);
		  continue;
	    }
	    uint64_t period = (uint64_t)1 << width;
	    resolved_randc_t item;
	    item.key = randc_key_t(it->first.pid, it->first.position);
	    item.period = period;
	    item.actual = actual;
	    item.pending = it->second;
	    item.container_history = history;
	    resolved.push_back(item);
      }

      // Prepare bounded sparse histories before mutating any history bank.
      // This preserves the transaction's all-or-nothing commit guarantee
      // when a changing domain would exceed the sparse-history ceiling.
      for (resolved_randc_t&item : resolved) {
	    if (!item.sparse) continue;
	    const std::vector<uint64_t>*current = item.container_sparse_history
		  ? item.container_sparse_history
		  : randc_sparse_history_find_(item.key);
	    if (current) item.sparse_history = *current;
	    bool all_used = !item.pending.feasible.empty();
	    for (uint64_t value : item.pending.feasible)
		  if (find(item.sparse_history.begin(), item.sparse_history.end(),
			   value) == item.sparse_history.end()) {
			all_used = false;
			break;
		  }
	    if (item.pending.reset_cycle || all_used) {
		  for (uint64_t value : item.pending.feasible)
			while (true) {
			      std::vector<uint64_t>::iterator used =
				    find(item.sparse_history.begin(),
					 item.sparse_history.end(), value);
			      if (used == item.sparse_history.end()) break;
			      item.sparse_history.erase(used);
			}
	    }
	    if (find(item.sparse_history.begin(), item.sparse_history.end(),
		     item.actual) == item.sparse_history.end())
		  item.sparse_history.push_back(item.actual);
	    if (item.sparse_history.size() > 65536) {
		  cerr << "ERROR: sparse randc history exceeded 65536 values for "
		       << "property '" << defn_->property_name(item.key.pid)
		       << "'." << endl;
		  return false;
	    }
      }

      for (resolved_randc_t&item : resolved) {
	    if (item.permutation) {
		  randc_history_.permutations[item.key] = item.permutation_state;
		  randc_history_.sparse.erase(item.key);
		  continue;
	    }
	    randc_history_.permutations.erase(item.key);
	    if (item.sparse) {
		  std::vector<uint64_t>*destination = item.container_sparse_history
			? item.container_sparse_history
			: &randc_sparse_history_mutable_(item.key);
		  destination->swap(item.sparse_history);
		  continue;
	    }
	    std::vector<bool>&hist = item.container_history
		  ? *item.container_history : randc_history_mutable_(item.key);
	    if (hist.size() != item.period)
		  hist.assign((size_t)item.period, false);

	    bool reset = item.pending.reset_cycle
		  || randc_history_full_(hist, item.period);
	    if (reset) {
		  // A completed cycle remains visibly complete until this next
		  // successful choice. Its reset and new mark commit together.
		  for (size_t idx = 0 ; idx < hist.size() ; idx += 1)
			hist[idx] = false;
	    } else if (item.pending.feasible_domain) {
		  bool any = false;
		  bool all_used = true;
		  for (uint64_t value : item.pending.feasible) {
			if (value >= item.period) continue;
			any = true;
			if (!hist[(size_t)value]) all_used = false;
		  }
		  if (any && all_used)
			for (uint64_t value : item.pending.feasible)
			      if (value < item.period)
				    hist[(size_t)value] = false;
	    }

	    if (item.actual < item.period)
		  hist[(size_t)item.actual] = true;
      }
      return true;
}

void vvp_cobject::randc_transaction_rollback()
{
      if (randc_transactions_.empty()) {
	    cerr << "internal error: randc transaction rollback without begin"
		 << endl;
	    abort();
      }
      randc_transactions_.pop_back();
}

void vvp_cobject::randc_history_snapshot(randc_history_state_t&state) const
{
      state = randc_history_;
}

void vvp_cobject::randc_history_restore(const randc_history_state_t&state)
{
      randc_history_ = state;
}

bool vvp_cobject::randc_seen(size_t pid, uint64_t val, size_t leaf) const
{
      uint64_t period = randc_period(pid, leaf);
	  if (period == 0) {
	    const std::vector<uint64_t>*sparse =
		  randc_sparse_history_find_(randc_key_t(pid, leaf));
	    return sparse && find(sparse->begin(), sparse->end(), val)
		  != sparse->end();
	  }
      const std::vector<bool>*hist =
	    randc_history_find_(randc_key_t(pid, leaf));
      if (!hist || val >= hist->size()) return false;
	// Exhaustion is a logical new-cycle view, not a mutation. If the
	// ensuing solve fails, the committed completed cycle stays intact.
      if (randc_history_full_(*hist, period)) return false;
      return (*hist)[(size_t)val];
}

void vvp_cobject::randc_mark(size_t pid, uint64_t val, size_t leaf)
{
      uint64_t period = randc_period(pid, leaf);
      if (period == 0) return;
      if (val >= period) return;
      if (randc_transactions_.empty()) {
	    cerr << "internal error: randc mark outside randomize transaction"
		 << endl;
	    abort();
      }
      randc_pending_t staged;
      staged.staged_value = val;
      randc_transactions_.back().properties[randc_key_t(pid, leaf)] = staged;
}

// RANDOM-DIST fix #4: see the declaration in vvp_cobject.h.
void vvp_cobject::randc_mark_feasible(size_t pid, uint64_t val,
                                       const std::vector<uint64_t>&feasible,
                                       size_t leaf, bool reset_cycle)
{
      uint64_t period = randc_period(pid, leaf);
      bool sparse = period == 0;
      if (sparse) {
	    if (pid >= defn_->property_count() || defn_->property_is_static(pid)
		|| feasible.empty()
		|| feasible.size() > VVP_RANDC_FEASIBLE_DOMAIN_CAP) return;
	    vvp_vector4_t current;
	    get_vec4(pid, current, leaf);
	    if (current.size() <= 20 || current.size() > 64
		|| find(feasible.begin(), feasible.end(), val) == feasible.end())
		  return;
      } else if (val >= period) return;
      if (randc_transactions_.empty()) {
	    cerr << "internal error: constrained randc mark outside randomize "
		 << "transaction" << endl;
	    abort();
      }
      randc_pending_t staged;
      staged.staged_value = val;
      staged.feasible_domain = true;
      staged.reset_cycle = reset_cycle;
      staged.feasible = feasible;
      randc_transactions_.back().properties[randc_key_t(pid, leaf)] = staged;
}

bool vvp_cobject::randc_permutation_get(size_t pid, unsigned width,
					uint64_t*keys,
					uint64_t&next_index) const
{
      if (pid >= defn_->property_count() || defn_->property_is_static(pid)
		  || width <= 20 || width > 32) return false;
      std::map<randc_key_t, randc_history_state_t::permutation_t>::const_iterator
		it = randc_history_.permutations.find(randc_key_t(pid, 0));
      if (it == randc_history_.permutations.end()
		  || it->second.width != width) return false;
	  for (unsigned idx = 0; idx < VVP_RANDC_PERMUTATION_ROUNDS; ++idx)
		keys[idx] = it->second.keys[idx];
      next_index = it->second.next_index;
      return true;
}

void vvp_cobject::randc_mark_permutation(size_t pid, uint64_t val,
					 unsigned width,
					 const uint64_t*keys,
					 uint64_t next_index)
{
      if (pid >= defn_->property_count() || defn_->property_is_static(pid)
		  || width <= 20 || width > 32
		  || randc_transactions_.empty()) {
		cerr << "internal error: invalid wide randc permutation mark" << endl;
		abort();
      }
      randc_pending_t staged;
      staged.staged_value = val;
      staged.permutation = true;
      staged.permutation_state.width = width;
	  for (unsigned idx = 0; idx < VVP_RANDC_PERMUTATION_ROUNDS; ++idx)
		staged.permutation_state.keys[idx] = keys[idx];
      staged.permutation_state.next_index = next_index;
      randc_transactions_.back().properties[randc_key_t(pid, 0)] = staged;
}

void vvp_cobject::randc_unmark(size_t pid, uint64_t val, size_t leaf)
{
      if (randc_transactions_.empty()) {
	    cerr << "internal error: randc unmark outside randomize transaction"
		 << endl;
	    abort();
      }
      randc_transaction_t&pending = randc_transactions_.back();
      std::map<randc_key_t, randc_pending_t>::iterator it =
	    pending.properties.find(randc_key_t(pid, leaf));
      if (it != pending.properties.end() && it->second.staged_value == val)
	    pending.properties.erase(it);
}

bool vvp_cobject::randc_container_seen(size_t pid, size_t position,
	    uint64_t val, size_t word) const
{
      vvp_vector4_t value;
      std::vector<bool>*history = 0;
      std::vector<uint64_t>*sparse_history = 0;
      if (!randc_container_state_(pid, word, position, value, history,
				      sparse_history))
	    return false;
      unsigned width = value.size();
      if (width > 20 && width <= 64)
	    return sparse_history
		  && find(sparse_history->begin(), sparse_history->end(), val)
		       != sparse_history->end();
      if (width == 0 || width > 20) return false;
      uint64_t period = (uint64_t)1 << width;
      if (!history || val >= history->size()) return false;
      if (randc_history_full_(*history, period)) return false;
      return (*history)[(size_t)val];
}

void vvp_cobject::randc_container_mark(size_t pid, size_t position,
	    uint64_t val, size_t word)
{
      vvp_vector4_t value;
      std::vector<bool>*history = 0;
      std::vector<uint64_t>*sparse_history = 0;
      if (!randc_container_state_(pid, word, position, value, history,
				      sparse_history)) return;
      unsigned width = value.size();
      if (width == 0 || width > 20 || val >= ((uint64_t)1 << width)) return;
      if (randc_transactions_.empty()) {
	    cerr << "internal error: container randc mark outside randomize "
		 << "transaction" << endl;
	    abort();
      }
      randc_pending_t staged;
      staged.staged_value = val;
      randc_transactions_.back().containers[
	    randc_transaction_t::container_key_t(pid, word, position)] = staged;
}

void vvp_cobject::randc_container_mark_feasible(size_t pid, size_t position,
	    uint64_t val, const std::vector<uint64_t>&feasible, size_t word,
	    bool reset_cycle)
{
      if (pid >= defn_->property_count()) return;
      if (randc_transactions_.empty()) {
	    cerr << "internal error: constrained container randc mark outside "
		 << "randomize transaction" << endl;
	    abort();
      }
      randc_pending_t staged;
      staged.staged_value = val;
      staged.feasible_domain = true;
      staged.reset_cycle = reset_cycle;
      staged.feasible = feasible;
      // Dynamic-array solver leaves are staged before the resized array is
      // written back. Resolve the element and validate its width at commit.
      randc_transactions_.back().containers[
	    randc_transaction_t::container_key_t(pid, word, position)] = staged;
}

void vvp_cobject::randc_container_unmark(size_t pid, size_t position,
	    uint64_t val, size_t word)
{
      if (randc_transactions_.empty()) {
	    cerr << "internal error: container randc unmark outside randomize "
		 << "transaction" << endl;
	    abort();
      }
      std::map<randc_transaction_t::container_key_t,
	    randc_pending_t>&pending =
	    randc_transactions_.back().containers;
      std::map<randc_transaction_t::container_key_t,
	    randc_pending_t>::iterator it = pending.find(
		  randc_transaction_t::container_key_t(pid, word, position));
      if (it != pending.end() && it->second.staged_value == val)
	    pending.erase(it);
}

vvp_cobject::~vvp_cobject()
{
      delete frozen_props_;
	if (defn_->is_covergroup())
	    defn_->covgrp_live_remove(this);

      defn_->instance_delete(properties_);
      properties_ = 0;
      delete union_vec4_;
      union_vec4_ = 0;

	// The per-instance event vvp_net_t objects are allocated from the
	// net heap pool, which (like every other net in the design) is
	// never individually freed -- vvp_net_t::operator delete is
	// intentionally unimplemented. Dropping the map is enough; the
	// nets themselves persist for the remainder of the simulation.
      inst_events_.clear();
}

bool vvp_cobject::union_member_access_ok_(size_t pid) const
{
      if (!defn_->is_tagged_union_type()
	  || union_active_member_ == (int)pid)
	    return true;

      cerr << "runtime error: tagged union '" << defn_->class_name()
	   << "' member '" << defn_->property_name(pid)
	   << "' is inactive";
      if (union_active_member_ >= 0
	  && (size_t)union_active_member_ < defn_->property_count())
	    cerr << " (active member is '"
		 << defn_->property_name((size_t)union_active_member_) << "')";
      cerr << "." << endl;
      vpip_set_return_value(1);
      return false;
}

void vvp_cobject::activate_union_member(size_t pid)
{
      assert(defn_->is_union_type());
      assert(pid < defn_->property_count());
      if (union_active_member_ != (int)pid) {
	    union_active_member_ = (int)pid;
	    touch();
      }
}

vvp_net_t* vvp_cobject::get_inst_event(uint32_t slot)
{
      std::map<uint32_t, vvp_net_t*>::iterator it = inst_events_.find(slot);
      if (it != inst_events_.end())
	    return it->second;

      vvp_net_t*net = new vvp_net_t;
      net->fun = new vvp_named_event_dyn;
      inst_events_[slot] = net;
      return net;
}

int vvp_cobject::force_bypass = 0;

void vvp_cobject::freeze_prop(size_t pid, size_t idx, bool frozen)
{
      std::pair<size_t,size_t> key = std::make_pair(pid, idx);
      if (frozen) {
	    if (!frozen_props_)
		  frozen_props_ = new std::set<std::pair<size_t,size_t> >;
	    frozen_props_->insert(key);
      } else if (frozen_props_) {
	    frozen_props_->erase(key);
	    if (frozen_props_->empty()) { delete frozen_props_; frozen_props_ = nullptr; }
      }
}

void vvp_cobject::set_vec4(size_t pid, const vvp_vector4_t&val, size_t idx)
{
      if (prop_store_blocked_(pid, idx))
	    return;
      if (!union_member_access_ok_(pid))
	    return;
      if (defn_->is_union_type() && union_vec4_ && idx == 0
	  && defn_->property_array_size(pid) == 1
	  && defn_->property_vec4_width(pid)) {
	    // Let the declared property normalize width, signedness and
	    // two-state X/Z coercion, then copy its representation into the
	    // union's shared integral storage. A narrower unpacked-union member
	    // occupies the low bits; the remaining shared bits are zero.
	    vvp_vector4_t old_shared = *union_vec4_;
	    int old_active = union_active_member_;
	    defn_->set_vec4(properties_, pid, val, idx);
	    vvp_vector4_t member;
	    defn_->get_vec4(properties_, pid, member, idx);
	    vvp_vector4_t shared(union_vec4_->size(), BIT4_0);
	    unsigned copy_width = member.size() < shared.size()
		  ? member.size() : shared.size();
	    if (copy_width)
		  shared.set_vec(0, member.subvalue(0, copy_width));
	    *union_vec4_ = shared;
	    union_active_member_ = (int)pid;
	    sample_toggle_();
	    if (old_active != union_active_member_
	        || !old_shared.eeq(*union_vec4_))
	          touch();
	    return;
      }
      std::map<size_t, vvp_object_t>::iterator ref = ref_props_.find(pid);
      if (ref != ref_props_.end()) {
	    // Covergroup ref formals are read-only const ref arguments.
	    return;
      }
      vvp_vector4_t old;
      defn_->get_vec4(properties_, pid, old, idx);
      int old_active = union_active_member_;
      defn_->set_vec4(properties_, pid, val, idx);
      if (defn_->is_union_type())
	    union_active_member_ = (int)pid;
      vvp_vector4_t stored;
      defn_->get_vec4(properties_, pid, stored, idx);
      if (defn_->is_union_type() && old_active != union_active_member_) {
            /* Changing the active union member is itself observable even
               when this member's retained backing value is unchanged. */
            sample_toggle_();
            touch();
            return;
      }
      if (!old.eeq(stored)) {
            sample_toggle_();
            unsigned width = old.size() > stored.size()
                           ? old.size() : stored.size();
            for (unsigned bit = 0 ; bit < width ; bit += 1) {
                  vvp_bit4_t old_bit = bit < old.size()
                                     ? old.value(bit) : BIT4_0;
                  vvp_bit4_t new_bit = bit < stored.size()
                                     ? stored.value(bit) : BIT4_0;
                  if (old_bit != new_bit)
                        touch((unsigned)pid, (unsigned)idx, bit);
            }
	    int edge_mask = 0;
	    if (old.size() && stored.size()) {
		  vvp_bit4_t old_bit = old.value(0);
		  vvp_bit4_t new_bit = stored.value(0);
		  if ((old_bit == BIT4_0 && new_bit != BIT4_0)
		      || (new_bit == BIT4_1 && old_bit != BIT4_1))
			edge_mask |= 1;
		  if ((old_bit == BIT4_1 && new_bit != BIT4_1)
		      || (new_bit == BIT4_0 && old_bit != BIT4_0))
			edge_mask |= 2;
	    }
	    vvp_covgrp_parent_property_changed(this, (unsigned)pid, edge_mask);
      }
}

void vvp_cobject::get_vec4(size_t pid, vvp_vector4_t&val, size_t idx)
{
      if (!union_member_access_ok_(pid)) {
	    unsigned width = defn_->property_vec4_width(pid);
	    val = vvp_vector4_t(width ? width : 1, BIT4_X);
	    // An inactive-member read still produces a value of the requested
	    // member's type after reporting the run-time error. In particular,
	    // 2-state integral members cannot carry the X bits used for the error
	    // result; IEEE 1800 6.11.2 converts those bits to zero.
	    const string&member_type = defn_->property_base_type(pid);
	    size_t type_pos = !member_type.empty() && member_type[0] == 's'
		  ? 1 : 0;
	    if (type_pos < member_type.size()
		&& member_type[type_pos] == 'b') {
		  for (unsigned bit = 0; bit < val.size(); bit += 1)
			if (bit4_is_xz(val.value(bit)))
			      val.set_bit(bit, BIT4_0);
	    }
	    return;
      }
      std::map<size_t, vvp_object_t>::const_iterator ref = ref_props_.find(pid);
      if (ref != ref_props_.end()) {
	    unsigned width = defn_->property_vec4_width(pid);
	    vvp_lvalue_ref*actual = ref->second.peek<vvp_lvalue_ref>();
	    if (!actual || !actual->read_vec4(val))
		  val = vvp_vector4_t(width ? width : 1, BIT4_X);
	    return;
      }
      if (defn_->is_union_type() && union_vec4_ && idx == 0
	  && defn_->property_array_size(pid) == 1
	  && defn_->property_vec4_width(pid)) {
	    // Read through the declared member type so a two-state view coerces
	    // shared X/Z bits exactly as an ordinary bit/integer read would.
	    vvp_vector4_t member = union_vec4_->subvalue(
		  0, defn_->property_vec4_width(pid));
	    const string&member_type = defn_->property_base_type(pid);
	    size_t type_pos = !member_type.empty() && member_type[0] == 's'
		  ? 1 : 0;
	    if (type_pos < member_type.size()
		&& member_type[type_pos] == 'b') {
		  for (unsigned bit = 0 ; bit < member.size() ; bit += 1)
			if (bit4_is_xz(member.value(bit)))
			      member.set_bit(bit, BIT4_0);
	    }
	    defn_->set_vec4(properties_, pid, member, idx);
	    defn_->get_vec4(properties_, pid, val, idx);
	    return;
      }
      defn_->get_vec4(properties_, pid, val, idx);
}

void vvp_cobject::set_ref_binding(size_t pid, const vvp_object_t&binding)
{
      assert(pid < defn_->property_count());
      ref_props_[pid] = binding;
}

bool vvp_cobject::get_ref_binding(size_t pid, vvp_object_t&binding) const
{
      std::map<size_t, vvp_object_t>::const_iterator found =
	    ref_props_.find(pid);
      if (found == ref_props_.end()) return false;
      binding = found->second;
      return true;
}

void vvp_cobject::set_real(size_t pid, double val, size_t idx)
{
      if (prop_store_blocked_(pid, idx))
	    return;
      if (!union_member_access_ok_(pid))
	    return;
      double old = defn_->get_real(properties_, pid, idx);
      int old_active = union_active_member_;
      defn_->set_real(properties_, pid, val, idx);
      if (defn_->is_union_type())
	    union_active_member_ = (int)pid;
      double stored = defn_->get_real(properties_, pid, idx);
      if (defn_->is_union_type() && old_active != union_active_member_) {
            touch();
            return;
      }
      bool changed = old != stored;
      if (!changed) {
            uint64_t old_bits = 0, stored_bits = 0;
            memcpy(&old_bits, &old, sizeof old_bits);
            memcpy(&stored_bits, &stored, sizeof stored_bits);
            changed = old_bits != stored_bits;
      }
      if (changed) {
	    touch((unsigned)pid, (unsigned)idx);
	    vvp_covgrp_parent_property_changed(this, (unsigned)pid, 0);
      }
}

double vvp_cobject::get_real(size_t pid, size_t idx)
{
      if (!union_member_access_ok_(pid))
	    return 0.0;
      return defn_->get_real(properties_, pid, idx);
}

void vvp_cobject::set_string(size_t pid, const string&val, size_t idx)
{
      if (!union_member_access_ok_(pid))
	    return;
      string old = defn_->get_string(properties_, pid, idx);
      int old_active = union_active_member_;
      defn_->set_string(properties_, pid, val, idx);
      if (defn_->is_union_type())
	    union_active_member_ = (int)pid;
      string stored = defn_->get_string(properties_, pid, idx);
      if (defn_->is_union_type() && old_active != union_active_member_) {
            touch();
            return;
      }
      if (old != stored) {
	    touch((unsigned)pid, (unsigned)idx);
	    vvp_covgrp_parent_property_changed(this, (unsigned)pid, 0);
      }
}

string vvp_cobject::get_string(size_t pid, size_t idx)
{
      if (!union_member_access_ok_(pid))
	    return string();
      return defn_->get_string(properties_, pid, idx);
}

void vvp_cobject::set_object(size_t pid, const vvp_object_t&val, size_t idx)
{
      if (!union_member_access_ok_(pid))
	    return;
      vvp_object_t old;
      defn_->get_object(properties_, pid, old, idx);
      /* Queue, dynamic-array and associative-array properties replace their
         container object on assignment, so the old handle stays intact and
         needs no deep copy for the change check.  In-place updates (fixed
         arrays and struct objects) still require a value snapshot. */
      bool replaces_container = false;
      if (pid < defn_->property_count()) {
            const std::string&bt = defn_->property_base_type(pid);
            replaces_container = !bt.empty()
                  && (bt[0] == 'Q' || bt[0] == 'D' || bt[0] == 'M');
      }
      vvp_object_t old_copy;
      if (!replaces_container)
            old_copy = old.value_copy_element();
      int old_active = union_active_member_;
      defn_->set_object(properties_, pid, val, idx);
      if (defn_->is_union_type())
	    union_active_member_ = (int)pid;

	// A whole-container assignment creates a new set of unpacked element
	// variables. Initialize those variables from the owning property's
	// current aggregate mode; individual overrides belong to the old set.
      if (pid < defn_->property_count() && idx == 0) {
	    bool mode = defn_->property_is_static(pid)
		  ? defn_->static_rand_mode(pid, 0)
		  : (pid < rand_mode_.size() ? rand_mode_[pid] : true);
	    vvp_object_t stored;
	    defn_->get_object(properties_, pid, stored, idx);
	    if (vvp_darray*array = stored.peek<vvp_darray>())
		  array->set_all_rand_mode(mode);
	    else if (vvp_assoc_base*assoc = stored.peek<vvp_assoc_base>())
		  assoc->set_all_rand_mode(mode);
      }

	// M11-3: storing a covergroup object that has a declaration
	// sampling event into an object property links the covergroup
	// back to its containing object through the hidden parent
	// slot, so %covgrp/sample/all can read the coverpoint source
	// properties. (The resulting reference cycle is intentional:
	// coverage state persists for the whole simulation.)
	 vvp_object_t stored;
	 defn_->get_object(properties_, pid, stored, idx);
	if ((int)pid != defn_->covgrp_parent_prop())
	if (vvp_cobject*cg = stored.peek<vvp_cobject>()) {
	    int pp = cg->get_defn()->covgrp_parent_prop();
	    if (pp >= 0 && cg != this) {
		  vvp_object_t self(this);
		  cg->set_object((size_t)pp, self, 0);
		  vvp_covgrp_finalize_parent_bins(cg);
	    }
      }
      if (defn_->is_union_type() && old_active != union_active_member_) {
            touch();
            return;
      }
      if (old != stored
	  || (!replaces_container && !vvp_object_value_equal(old_copy, stored))) {
	    touch((unsigned)pid, (unsigned)idx);
	    vvp_covgrp_parent_property_changed(this, (unsigned)pid, 0);
      }
}

void vvp_cobject::peek_object_storage(size_t pid, vvp_object_t&val, size_t idx) const
{
      defn_->get_object(properties_, pid, val, idx);
}

void vvp_cobject::get_object(size_t pid, vvp_object_t&val, size_t idx)
{
      if (!union_member_access_ok_(pid)) {
	    val = vvp_object_t();
	    return;
      }
      peek_object_storage(pid, val, idx);
      if (!defn_->is_union_type() || defn_->is_tagged_union_type()
	  || idx != 0 || union_active_member_ < 0
	  || union_active_member_ == (int)pid
	  || (size_t)union_active_member_ >= defn_->property_count())
	    return;

      const class_type*target_type = defn_->property_declared_class_type(pid);
      const class_type*source_type = defn_->property_declared_class_type(
	    (size_t)union_active_member_);
      if (!target_type || !source_type || !target_type->is_struct_type()
	  || target_type->is_union_type() || !source_type->is_struct_type()
	  || source_type->is_union_type())
	    return;

      vvp_cobject*target = val.peek<vvp_cobject>();
      vvp_object_t source_value;
      defn_->get_object(properties_, (size_t)union_active_member_,
			 source_value, 0);
      vvp_cobject*source = source_value.peek<vvp_cobject>();
      if (target && source)
	    target->get_defn()->copy_common_initial_sequence(
		  target->properties_, source->get_defn(), source->properties_);
}

bool vvp_cobject::claim_instance_constant_assignment(size_t pid, bool&report)
{
      assert(pid < instance_constant_initialized_.size());
      report = false;
      if (!instance_constant_initialized_[pid]) {
	    instance_constant_initialized_[pid] = true;
	    return true;
      }

      if (!instance_constant_reassignment_reported_[pid]) {
	    instance_constant_reassignment_reported_[pid] = true;
	    report = true;
      }
      return false;
}

void vvp_cobject::shallow_copy(const vvp_object*obj)
{
      const vvp_cobject*that = dynamic_cast<const vvp_cobject*>(obj);
      assert(that);

      assert(defn_ == that->defn_);

      for (size_t idx = 0 ; idx < defn_->property_count() ; idx += 1) {
	    if (defn_->property_is_static(idx))
		  continue;
	    defn_->copy_property(properties_, idx, that->properties_);
      }
      ref_props_ = that->ref_props_;
	// IEEE 1800-2023 8.11 copies all class properties and internal object
	// state without running the constructor. Preserve which source instance
	// constants already received their one constructor assignment, while a
	// fresh destination owns its own diagnostic-suppression state.
      instance_constant_initialized_ = that->instance_constant_initialized_;
      instance_constant_reassignment_reported_.assign(
	    defn_->property_count(), false);
	// Shallow object copy includes per-object randomization control and
	// committed cycle state. Static mode/history is intentionally absent
	// here: it is already shared by declaration through class_type's
	// canonical static cell. An in-flight transaction belongs to the
	// active call and is never copied.
      rand_mode_ = that->rand_mode_;
      rand_mode_leaves_ = that->rand_mode_leaves_;
      constraint_mode_ = that->constraint_mode_;
      active_constraints_ = that->active_constraints_;
      randc_history_ = that->randc_history_;
      rng_state_ = that->rng_state_;
      rng_seeded_ = that->rng_seeded_;
	// Constructor-derived coverage topology belongs to the copied property
	// values, not to the destination's previous contents. Rebuild both caches
	// lazily so a covergroup object copy cannot retain stale dynamic ranges or
	// cross cardinalities.
      cov_dyn_states_.clear();
      cov_dyn_resolved_ = false;
      cov_cross_states_.clear();
      cov_cross_resolved_ = false;
      union_active_member_ = that->union_active_member_;
      if (union_vec4_ && that->union_vec4_)
	    *union_vec4_ = *that->union_vec4_;
      sample_toggle_();
      touch();

}
