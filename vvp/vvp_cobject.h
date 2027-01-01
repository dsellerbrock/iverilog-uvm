#ifndef IVL_vvp_cobject_H
#define IVL_vvp_cobject_H
/*
 * Copyright (c) 2012-2025 Stephen Williams (steve@icarus.com)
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

# include  <string>
# include  <stdint.h>
# include  <map>
# include  <set>
# include  <vector>
# include  <utility>
# include  "vvp_object.h"
# include  "class_type.h"

class vvp_vector4_t;

/* shortcut: 2,048 feasible scalar randc values, raise with bounded resource evidence. */
static const uint64_t VVP_RANDC_FEASIBLE_DOMAIN_CAP = 2048;
static const unsigned VVP_RANDC_PERMUTATION_ROUNDS = 8;

// A constructor-resolved dynamic coverage-bin family. Plain range and set
// covergroup expressions are immutable after the covergroup object is built,
// so sampling and coverage queries share this per-instance cache.
struct covgrp_dyn_state_t {
      const class_type::cov_dyn_bin_t*meta = 0;
      std::vector<std::pair<uint64_t,uint64_t>> ranges;
      struct wildcard_seg_t {
	    uint64_t value = 0;
	    uint64_t mask = 0;
	    unsigned __int128 count = 0;
	    unsigned __int128 prefix = 0;
      };
      std::vector<wildcard_seg_t> wildcard;
	// Numeric ignore/illegal ranges carved from this fixed family. Kept
	// separately from live bin indexes so a selector over a partly carved
	// bin does not select a removed value.
      std::vector<std::pair<uint64_t,uint64_t>> carved_values;
      struct auto_bin_t {
	    uint64_t low = 0;
	    uint64_t high = 0;
	    std::vector<std::pair<uint64_t,uint64_t>> values;
	    std::vector<uint64_t> wide_low;
	    std::vector<uint64_t> wide_high;
      };
      std::vector<auto_bin_t> auto_bins;
      std::vector<uint64_t> type_bins;
      unsigned __int128 total = 0;
      uint64_t array_size = 0;
	// A fixed-size array whose ignore/illegal values empty some bins
	// entirely (IEEE 1800-2023 19.5.5): the indexes of the bins left, as
	// spans. The others are no bins; every bin keeps its index.
      bool carved = false;
      std::vector<std::pair<uint64_t,uint64_t>> live;
	// The values a distribute-first `with` filter keeps (COV_DYN_KEEP);
	// only these count in their bins.
      bool has_keep = false;
      std::vector<std::pair<uint64_t,uint64_t>> keep;
	// A construction-time `with` filter expression for this family,
	// evaluated over the resolved range sequence. KEEP mode evaluates it
	// as a distribute-first keep set instead of a filter-first sequence.
      std::string filter_ir;
      bool filter_distribute_first = false;
      bool is_auto_bins = false;
      bool is_wide_auto_bins = false;
      bool valid = true;
};

struct covgrp_dyn_trans_state_t {
      const class_type::cov_dyn_bin_t*meta = 0;
      std::vector<class_type::cov_bin_t> records;
      std::vector<uint64_t> type_bins;
      bool valid = true;
};

// One postfix operation of a named cross bin's selector.
struct covgrp_cross_select_op_t {
      char op = 0;
      unsigned dim = 0;
      unsigned term = 0;
      unsigned prop = 0;
      uint64_t required = 1;
      bool matches_all = false;
      std::vector<unsigned> value_widths;
      std::vector<std::pair<uint64_t,uint64_t>> ranges;
};

// One per-instance logical choice for a dimension of a dynamic cross. Fixed
// and transition terms contribute one choice; a constructor-dependent family
// contributes one choice for each logical bin resolved for this object.
struct covgrp_cross_choice_t {
      unsigned term_idx = 0;
      unsigned kind = 0;
      unsigned source_id = 0;
      unsigned source_aux = 0;
      unsigned cp_idx = 0;
      uint64_t logical_idx = 0;
      std::vector<const class_type::cov_bin_t*> records;
	// In a sparse cross, one choice stands for every logical bin of its
	// dynamic family: these are their logical identities (values for an
	// unsized array, indexes otherwise). Empty for an ordinary choice.
      std::vector<std::pair<uint64_t,uint64_t>> spans;
};

// A CrossQueueType set of a sparse cross: how many distinct value tuples
// select each (choice, identity) tuple.
typedef std::map<std::vector<std::pair<unsigned,uint64_t>>,uint64_t>
      covgrp_cross_sparse_set_t;

// A named bin of a sparse cross, evaluated per hit tuple. SETS holds its
// CrossQueueType sets by property (#3363).
struct covgrp_cross_sparse_bin_t {
      const class_type::cov_cross_bin_t*meta = 0;
      std::vector<covgrp_cross_select_op_t> select;
      std::map<unsigned,covgrp_cross_sparse_set_t> sets;
};

// A routed logical cross tuple. Normal named bins may overlap, so one route
// can bump several property counters. Illegal/ignore routing has already
// removed the automatic bin when this cache is built.
struct covgrp_cross_route_t {
      std::vector<unsigned> choices;
      std::vector<unsigned> targets;
      std::vector<unsigned> illegal_targets;
      uint64_t auto_bin = UINT64_MAX;
};

// Constructor-dependent cross topology. It is deliberately object-owned:
// both the logical family cardinalities and named-bin selection can differ
// between two instances of the same covergroup type.
struct covgrp_cross_state_t {
      const class_type::cov_cross_t*meta = 0;
      std::vector<std::vector<covgrp_cross_choice_t>> dimensions;
      std::vector<covgrp_cross_route_t> routes;
      std::vector<unsigned> named_props;
      uint64_t auto_total = 0;
      std::vector<uint64_t> type_bins; // local automatic index -> type identity
      bool enabled = false;
	// A cross over 65536 logical tuples (IEEE 1800-2023 19.6 sets no
	// limit, #3303) keeps no routes: hit tuples are routed per sample and
	// counted under their IEEE 19.11.3 name's type-level id, so neither
	// the number of tuples nor of hits per sample is bounded (#3363).
	// sparse_total is the number of automatic bins (it can pass 2^64).
      bool sparse = false;
      std::vector<covgrp_cross_sparse_bin_t> sparse_bins;
      struct auto_region_t {
	    class_type::cov_cross_region_t region;
	    std::vector<class_type::cov_cross_region_t> exclude;
      };
      std::vector<auto_region_t> sparse_regions;
      long double sparse_total = 0;
};

class vvp_cobject : public vvp_object {

    public:
      struct randc_key_t {
	    size_t pid;
	    size_t leaf;

	    randc_key_t(size_t pid_arg = 0, size_t leaf_arg = 0)
	    : pid(pid_arg), leaf(leaf_arg) { }

	    bool operator<(const randc_key_t&that) const
	    {
		  return pid < that.pid || (pid == that.pid && leaf < that.leaf);
	    }
      };
      struct randc_history_state_t {
	    struct permutation_t {
		  unsigned width = 0;
		  uint64_t keys[VVP_RANDC_PERMUTATION_ROUNDS] = {};
		  uint64_t next_index = 0;
	    };
	    std::map<randc_key_t, std::vector<bool> > dense;
	    std::map<randc_key_t, std::vector<uint64_t> > sparse;
	    std::map<randc_key_t, permutation_t> permutations;
      };

      explicit vvp_cobject(const class_type*defn);
      ~vvp_cobject() override;

      uint64_t object_id() const { return object_id_; }

      void set_vec4(size_t pid, const vvp_vector4_t&val, size_t idx = 0);
      void get_vec4(size_t pid, vvp_vector4_t&val, size_t idx = 0);
      void attach_toggle_point(vvp_toggle_point*point);
      void detach_toggle_point(vvp_toggle_point*point);
      void sample_toggle_() const;

	// IEEE 1800-2023 10.6.2: a forced member of an unpacked struct
	// variable ignores ordinary stores until it is released. Only the
	// force machinery writes it, raising force_bypass around the store.
      void freeze_prop(size_t pid, bool frozen) { freeze_prop(pid, 0, frozen); }
      void freeze_prop(size_t pid, size_t idx, bool frozen);
      static int force_bypass;

	// A covergroup ref constructor formal keeps the binding captured by
	// its generated constructor wrapper instead of a construction-time value.
      void set_ref_binding(size_t pid, const vvp_object_t&binding);
      bool get_ref_binding(size_t pid, vvp_object_t&binding) const;

      void set_real(size_t pid, double val, size_t idx = 0);
      double get_real(size_t pid, size_t idx = 0);

      void set_string(size_t pid, const std::string&val, size_t idx = 0);
      std::string get_string(size_t pid, size_t idx = 0);

      void set_object(size_t pid, const vvp_object_t&val, size_t idx);
      void get_object(size_t pid, vvp_object_t&val, size_t idx);
      // Read the existing object storage without copying the common initial
      // sequence of an inactive untagged union member.
      void peek_object_storage(size_t pid, vvp_object_t&val, size_t idx) const;

      // IEEE 1800-2017/2023 8.19: an authorized constructor assignment
      // may initialize a non-static instance constant exactly once on each
      // object. REPORT is true only for the first duplicate claim so
      // concurrent detached branches cannot flood the diagnostic stream.
      bool claim_instance_constant_assignment(size_t pid, bool&report);

      int union_active_member(void) const { return union_active_member_; }
      void activate_union_member(size_t pid);

	// Per-instance dynamic named event storage (IEEE 1800-2017 15.5).
	// A non-static class `event` property is backed by its own
	// vvp_net_t (a vvp_named_event_dyn functor), allocated lazily and
	// keyed by the compiler-assigned global event slot, so a trigger on
	// one object's event wakes only that object's waiters. Returns the
	// per-instance event net, creating it on first use.
      class vvp_net_t* get_inst_event(uint32_t slot);

      void shallow_copy(const vvp_object*that) override;

      const class_type* get_defn() const { return defn_; }

      bool rand_mode(size_t pid) const;
      bool rand_mode(size_t pid, size_t leaf) const;
      bool rand_mode_for_randomization(size_t pid, size_t leaf) const;
      bool rand_mode_any(size_t pid) const;
      void set_rand_mode(size_t pid, bool mode);
      void set_rand_mode(size_t pid, size_t leaf, bool mode);
      bool rand_mode(size_t pid, const std::string&key) const;
      bool rand_mode(size_t pid, const vvp_object_t&key) const;
      bool rand_mode(size_t pid, const vvp_vector4_t&key) const;
      void set_rand_mode(size_t pid, const std::string&key, bool mode);
      void set_rand_mode(size_t pid, const vvp_object_t&key, bool mode);
      void set_rand_mode(size_t pid, const vvp_vector4_t&key, bool mode);
      void set_all_rand_mode(bool mode);

      bool constraint_mode(size_t cid) const;
      void set_constraint_mode(size_t cid, bool mode);
      bool has_active_constraints(void) const;

      // R1: randc changes are transactional. Each randomize entry pushes
      // a frame; tentative choices only replace the staged entry in that
      // frame. Success commits the ACTUAL final property value, while
      // failure discards the frame. Overlapping entries on the SAME object
      // are not representable by this one-event-per-pid frame yet and fail
      // loudly at begin(); source-level pre/post_randomize reentrancy remains
      // legal because those hooks execute outside the runtime solve frame.
      void randc_transaction_begin();
      bool randc_transaction_commit();
      void randc_transaction_rollback();

      // An outer recursive randomize call journals committed instance
      // history before visiting this object. Child solves may commit locally
      // so later aliases see their choices, but an eventual ancestor failure
      // restores this exact baseline together with the object values.
      void randc_history_snapshot(randc_history_state_t&state) const;
      void randc_history_restore(const randc_history_state_t&state);

      bool randc_seen(size_t pid, uint64_t val, size_t leaf = 0) const;
      void randc_mark(size_t pid, uint64_t val, size_t leaf = 0);
      uint64_t randc_period(size_t pid, size_t leaf = 0) const;

      // RANDOM-DIST fix #4 (18.4.2): cyclic tracking scoped to an explicit
      // feasible-value set, for a `randc` property that also carries an
      // explicit constraint. `randc_mark` above judges "all used" over the
      // property's WHOLE encoding space, which never fires when the legal
      // set is a strict subset (an infeasible encoding sits unmarked
      // forever) -- so cycling would silently stall after one pass instead
      // of repeating. `randc_mark_feasible` judges "all used" only over
      // the given feasible set. These calls stage domain information;
      // committed history changes only in randc_transaction_commit().
      // `reset_cycle' stages a solver-proven exhausted constrained cycle.
      // `randc_unmark` retracts a tentative pre-fill when the solver
      // replaces it with a constrained choice.
      void randc_mark_feasible(size_t pid, uint64_t val,
                                const std::vector<uint64_t>&feasible,
                                size_t leaf = 0, bool reset_cycle = false);
	  bool randc_permutation_get(size_t pid, unsigned width,
				     uint64_t*keys,
			     uint64_t&next_index) const;
	  void randc_mark_permutation(size_t pid, uint64_t val,
			       unsigned width, const uint64_t*keys,
			       uint64_t next_index);
      void randc_unmark(size_t pid, uint64_t val, size_t leaf = 0);

	// Dynamic-array, queue, and associative-array elements keep their
	// committed histories inside the container so typed keys and queue
	// mutation preserve variable identity. The transaction still belongs to
	// the enclosing class randomize call; `position' is stable for that
	// solve and is translated to the container's typed history at commit.
      bool randc_container_seen(size_t pid, size_t position, uint64_t val,
				 size_t word = 0) const;
      void randc_container_mark(size_t pid, size_t position, uint64_t val,
				 size_t word = 0);
      void randc_container_mark_feasible(
	    size_t pid, size_t position, uint64_t val,
	    const std::vector<uint64_t>&feasible, size_t word = 0,
	    bool reset_cycle = false);
      void randc_container_unmark(size_t pid, size_t position, uint64_t val,
				   size_t word = 0);

	// M11: covergroup transition-bin progress state — active-
	// position masks keyed by (prop_idx << 8) | seq_id.
      uint64_t cov_trans_mask(uint64_t key) const {
	    auto it = cov_trans_.find(key);
	    return (it == cov_trans_.end()) ? 0 : it->second;
      }
      void set_cov_trans_mask(uint64_t key, uint64_t mask) {
	    cov_trans_[key] = mask;
      }
	struct cov_trans_state_t {
	      unsigned term = 0;
	      unsigned forbid_term = 0;
	      uint64_t count = 0;
	      uint64_t prefix = 0;
	      uint64_t word = 0;
	      bool waiting = false;
	      bool operator<(const cov_trans_state_t&that) const {
		    if (term != that.term) return term < that.term;
		    if (forbid_term != that.forbid_term)
			  return forbid_term < that.forbid_term;
		    if (count != that.count) return count < that.count;
		    if (prefix != that.prefix) return prefix < that.prefix;
		    if (word != that.word) return word < that.word;
		    return waiting < that.waiting;
	      }
	};
	std::vector<cov_trans_state_t>& cov_trans_states(uint64_t key)
	{ return cov_trans_states_[key]; }
	// Per-instance counters for constructor-dependent bin families.
      uint32_t cov_dyn_count(unsigned family, uint64_t bin) const
      { auto it = cov_dyn_counts_.find(std::make_pair(family, bin));
	return it == cov_dyn_counts_.end() ? 0 : it->second; }
      void cov_dyn_bump(unsigned family, uint64_t bin, uint64_t type_bin)
      { cov_dyn_counts_[std::make_pair(family, bin)] += 1;
	defn_->dyn_type_bump(family, type_bin); }
      void cov_dyn_bump(unsigned family, uint64_t bin)
      { cov_dyn_bump(family, bin, bin); }
      void cov_default_array_bump(unsigned family, const std::string&value)
      { cov_default_array_counts_[std::make_pair(family, value)] += 1; }
      bool cov_dyn_warn_once(unsigned family)
      { return cov_dyn_warned_.insert(std::make_pair(family, true)).second; }
      bool cov_dyn_resolved() const { return cov_dyn_resolved_; }
      const std::map<unsigned,covgrp_dyn_state_t>& cov_dyn_states() const
      { return cov_dyn_states_; }
      void cov_dyn_resolve(std::map<unsigned,covgrp_dyn_state_t>&states,
			   bool complete = true)
	{ cov_dyn_states_.swap(states); cov_dyn_resolved_ = complete;
	  cov_cross_states_.clear(); cov_cross_resolved_ = false; }
      const std::map<unsigned,covgrp_dyn_trans_state_t>& cov_dyn_trans_states() const
      { return cov_dyn_trans_states_; }
      void cov_dyn_trans_resolve(
            std::map<unsigned,covgrp_dyn_trans_state_t>&states)
      { cov_dyn_trans_states_.swap(states); }
      uint64_t cov_dyn_hits(unsigned family, unsigned at_least) const
      { uint64_t hits = 0;
	for (auto&entry : cov_dyn_counts_)
	      if (entry.first.first == family && entry.second >= at_least)
		    hits += 1;
	return hits; }
	// Per-instance constructor-dependent cross topology. Rebuilding the
	// dynamic-family cache invalidates this derived cache (above), including
	// the provisional setp state before the enclosing object is linked.
      bool cov_cross_resolved() const { return cov_cross_resolved_; }
      const std::map<unsigned,covgrp_cross_state_t>& cov_cross_states() const
      { return cov_cross_states_; }
      void cov_cross_resolve(std::map<unsigned,covgrp_cross_state_t>&states,
			     bool complete = true)
      { cov_cross_states_.swap(states); cov_cross_resolved_ = complete; }
      bool cov_cross_warn_once(unsigned family)
      { return cov_cross_warned_.insert(std::make_pair(family, true)).second; }
	// M11: covergroup start()/stop() sampling enable.
      bool cov_enabled() const { return cov_enabled_; }
      void set_cov_enabled(bool f) { cov_enabled_ = f; }
      bool covgrp_event_pending() const { return covgrp_event_pending_; }
      void set_covgrp_event_pending(bool f) { covgrp_event_pending_ = f; }
      bool cov_item_enabled(unsigned item) const
      { auto it = cov_item_enabled_.find(item);
	return it == cov_item_enabled_.end() || it->second; }
      void set_cov_item_enabled(unsigned item, bool enabled)
      { cov_item_enabled_[item] = enabled; }

	// M3B-5/R3 (IEEE 1800-2017 18.13): the object's own random number
	// generator. srandom()/set_randstate() had elaborated to a no-op,
	// so seeding did nothing and no seeded flow was reproducible.
	//
	// The generator is a 64-bit xorshift64* -- small, deterministic,
	// and trivially serializable, which is what get_randstate() needs
	// (18.13.3 leaves the string's contents implementation-defined).
	//
	// R3 (18.13.1, RANDOM STABILITY): every object is seeded at
	// construction (of_NEW_COBJ, vvp/vthread.cc), from the next value
	// of the constructing thread's own generator -- rng_srandom() is
	// called there right after the object is built. srandom()/
	// set_randstate() still work exactly as before, explicitly
	// overwriting that derived seed. See the R3 ROADMAP row and the
	// block comment above thread_rng_srandom_() in vvp/vthread.cc for
	// the full derivation.
      void rng_srandom(int32_t seed);
      std::string rng_get_state() const;
	// False if the string is not one this implementation wrote.
      bool rng_set_state(const std::string&state);
      bool rng_seeded() const { return rng_seeded_; }
      uint32_t rng_next();

    private:
      const class_type* defn_;
      std::vector<vvp_toggle_point*> toggle_points_;
	// Stable for the lifetime of this dynamic class object; exposed through
	// the IEEE vpiObjId property.
      uint64_t object_id_;
	// For now, only support 32bit bool signed properties.
      class_type::inst_t properties_;
      std::map<size_t, vvp_object_t> ref_props_;
      int union_active_member_;
      std::set<std::pair<size_t,size_t> >*frozen_props_ = nullptr;
      bool prop_store_blocked_(size_t pid, size_t idx) const
      { return frozen_props_ && !force_bypass
		&& frozen_props_->count(std::make_pair(pid, idx)); }
      vvp_vector4_t*union_vec4_;
      std::vector<bool> instance_constant_initialized_;
      std::vector<bool> instance_constant_reassignment_reported_;
      std::vector<bool> rand_mode_;
      std::map<randc_key_t, bool> rand_mode_leaves_;
      std::vector<bool> constraint_mode_;
      size_t active_constraints_;
      randc_history_state_t randc_history_;
      struct randc_pending_t {
	    uint64_t staged_value = 0;
	    bool feasible_domain = false;
	    bool reset_cycle = false;
	    bool permutation = false;
	    randc_history_state_t::permutation_t permutation_state;
	    std::vector<uint64_t> feasible;
      };
      struct randc_transaction_t {
	    std::map<randc_key_t, randc_pending_t> properties;
	    struct container_key_t {
		  size_t pid;
		  size_t word;
		  size_t position;
		  container_key_t(size_t p = 0, size_t w = 0, size_t n = 0)
		  : pid(p), word(w), position(n) { }
		  bool operator<(const container_key_t&that) const
		  {
			return pid < that.pid
			      || (pid == that.pid && (word < that.word
			      || (word == that.word && position < that.position)));
		  }
	    };
	    std::map<container_key_t, randc_pending_t> containers;
      };
      std::vector<randc_transaction_t> randc_transactions_;

      const std::vector<bool>*randc_history_find_(const randc_key_t&key) const;
      std::vector<bool>&randc_history_mutable_(const randc_key_t&key);
      const std::vector<uint64_t>*randc_sparse_history_find_(
	    const randc_key_t&key) const;
      std::vector<uint64_t>&randc_sparse_history_mutable_(
	    const randc_key_t&key);
      static bool randc_history_full_(const std::vector<bool>&hist,
				       uint64_t period);
      bool randc_container_state_(size_t pid, size_t word, size_t position,
				  vvp_vector4_t&value,
				  std::vector<bool>*&history,
				  std::vector<uint64_t>*&sparse_history) const;
      std::map<uint64_t, uint64_t> cov_trans_;
	std::map<uint64_t, std::vector<cov_trans_state_t>> cov_trans_states_;
	std::map<std::pair<unsigned,uint64_t>,uint32_t> cov_dyn_counts_;
	std::map<std::pair<unsigned,std::string>,uint32_t> cov_default_array_counts_;
	std::map<unsigned,covgrp_dyn_trans_state_t> cov_dyn_trans_states_;
      std::map<unsigned,bool> cov_dyn_warned_;
      std::map<unsigned,covgrp_dyn_state_t> cov_dyn_states_;
      bool cov_dyn_resolved_ = false;
      std::map<unsigned,bool> cov_cross_warned_;
      std::map<unsigned,covgrp_cross_state_t> cov_cross_states_;
      bool cov_cross_resolved_ = false;
      bool cov_enabled_ = true;
      bool covgrp_event_pending_ = false;
      std::map<unsigned, bool> cov_item_enabled_;
	// Lazily-allocated per-instance event nets, keyed by event slot.
      std::map<uint32_t, class vvp_net_t*> inst_events_;
	// M3B-5: per-object RNG state (see rng_* above).
      uint64_t rng_state_ = 0;
      bool rng_seeded_ = false;

      bool union_member_access_ok_(size_t pid) const;
};

// Raw per-instance score, independent of get_inst_coverage mode selection.
/* Hits and logical size of a value-keyed bin family in one instance. */
bool vvp_covgrp_dyn_family_count(vvp_cobject*cobj, unsigned family,
				 unsigned at_least, uint64_t&hits,
				 unsigned __int128&total);
double vvp_covgrp_instance_coverage(vvp_cobject*obj,
		bool*contributes = nullptr, int selected_item = -1,
		long double*covered_bins = nullptr,
		long double*defined_bins = nullptr);

#endif /* IVL_vvp_cobject_H */
