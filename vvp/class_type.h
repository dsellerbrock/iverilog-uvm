#ifndef IVL_class_type_H
#define IVL_class_type_H
/*
 * Copyright (c) 2012-2025 Stephen Williams (steve@icarus.com)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version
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

# include  <cstdint>
# include  <map>
# include  <set>
# include  <string>
# include  <utility>
# include  <vector>
# include  "vpi_priv.h"
# include  "vvp_object.h"

class class_property_t;
class vvp_vector4_t;
class vvp_net_t;

/* Return a staged scalar static-property value for an ordinary signal load.
 * Static constraint-function actuals read their declaring-scope signal, while
 * randomize transactions retain new values off-signal until commit. */
bool class_static_randomize_overlay_vec4(vvp_net_t*, vvp_vector4_t&);
bool class_static_randomize_overlay_word(struct __vpiArray*, size_t,
                                         vvp_vector4_t&);
bool class_static_randomize_overlay_object(vvp_net_t*, vvp_object_t&);

/*
 * This represents the TYPE information for a class. A %new operator
 * uses this information to figure out how to construct an actual
 * instance.
 */
class class_type : public __vpiHandle {

    public:
      struct inst_x;
      typedef inst_x*inst_t;

    public:
      explicit class_type(const std::string&nam, size_t nprop);
      ~class_type() override;

	// This is the name of the class type.
      inline const std::string&class_name(void) const { return class_name_; }

	// True for the synthetic class that implements an unpacked
	// STRUCT type: struct-typed objects copy BY VALUE wherever they
	// are stored; class objects copy as handles.
      inline bool is_struct_type(void) const { return is_struct_type_; }
      inline void set_struct_type(void) { is_struct_type_ = true; }
      inline bool is_union_type(void) const { return is_union_type_; }
      inline bool is_tagged_union_type(void) const
	    { return is_union_type_ && is_tagged_union_type_; }
      inline void set_union_type(bool tagged)
	    { is_struct_type_ = true; is_union_type_ = true;
	      is_tagged_union_type_ = tagged; }
      inline const std::string&scope_path(void) const { return scope_path_; }
      vpiHandle class_typespec() const { return class_typespec_; }
      void set_class_typespec(vpiHandle typespec) { class_typespec_ = typespec; }
      void set_covgrp_decl_scope(__vpiScope*scope)
      { covgrp_decl_scope_ = scope; }
      inline __vpiScope*covgrp_decl_scope(void) const
      { return covgrp_decl_scope_; }
      inline const std::string&dispatch_prefix(void) const { return dispatch_prefix_; }
      inline const std::string&super_dispatch_prefix(void) const { return super_dispatch_prefix_; }
      inline const std::vector<std::string>&interface_dispatch_prefixes(void) const
	    { return interface_dispatch_prefixes_; }
      void set_scope_path(const std::string&path);
      void set_dispatch_prefix(const std::string&path);
      void set_super_dispatch_prefix(const std::string&path);
      void add_interface_dispatch_prefix(const std::string&path);
      bool assignment_compatible_with(const class_type*want) const;
      const class_type* runtime_super(void) const;
	// Number of properties in the class definition.
      inline size_t property_count(void) const { return properties_.size(); }
      const std::string& property_name(size_t idx) const;

	// Set the details about the property. This is used during
	// parse of the .vvp file to fill in the details of the
	// property for the class definition.
      void set_property(size_t idx, const std::string&name,
                        const std::string&type,
                        const std::vector<std::pair<int,int> >&dimensions);

      bool property_is_rand(size_t idx) const;
      bool property_is_randc(size_t idx) const;
      bool property_is_shortreal(size_t idx) const;
      bool property_is_static(size_t idx) const;
      bool property_is_const(size_t idx) const;
      bool property_is_enum(size_t idx) const;
      bool property_is_virtual_interface(size_t idx) const;
	// Resolved interface definition and modport of a virtual-interface
	// property, carried by the .class record (IEEE 1800-2017/2023
	// 37.30, 37.32). Empty for non-interface properties and for older
	// records that only carry the vif storage flag.
      const std::string& property_interface_defname(size_t idx) const;
      const std::string& property_interface_modport(size_t idx) const;
      unsigned property_qualifier(size_t idx) const;
      const std::vector<vvp_vector4_t>&property_enum_values(size_t idx) const;
      const std::vector<std::string>&property_enum_names(size_t idx) const;

	// Return the canonical declaring-scope VPI storage for a static
	// property. This resolves inherited absolute property indexes and
	// validates that deferred label resolution produced an actual signal
	// or fixed array, never the unresolved null-constant sentinel.
      vpiHandle static_property_storage(size_t idx) const;

	// Bind an absolute static-property index to the VPI handle for the
	// declaring class-scope variable (or fixed-array object). The label
	// may be forward-referenced in the VVP stream.
      void bind_static_property(size_t idx, char*storage);

	// A static random variable has one mode for the class declaration,
	// not one mode in every object. Inherited property indexes delegate
	// through runtime_super(), so base and sibling-derived objects share
	// the declaring class's state. Parameter specializations are distinct
	// class_type objects and therefore remain isolated.
      bool static_rand_mode(size_t idx) const;
      bool static_rand_mode(size_t idx, size_t leaf) const;
      bool static_rand_mode_any(size_t idx) const;
      void set_static_rand_mode(size_t idx, bool mode) const;
      void set_static_rand_mode(size_t idx, size_t leaf, bool mode) const;

	// Return the committed randc history for one scalar/aggregate leaf of
	// a static property. The history lives in the same canonical cell as
	// VALUE and rand_mode, so duplicate runtime class records and inherited
	// receivers cannot fork the cycle. Phase R1 uses leaf 0 for scalars;
	// the leaf key keeps the storage hook ready for indexed aggregate mode.
      std::vector<bool>&static_randc_history(size_t idx, size_t leaf) const;

	// Delay canonical static-value publication while an object graph is
	// being randomized. Getters see the overlay immediately, but VPI/signal
	// callbacks see only a successful final commit; rollback discards every
	// tentative value without exposing it.
      bool static_randomize_transaction_begin(size_t idx) const;
      void static_randomize_transaction_mark_dirty(size_t idx,
						    size_t leaf) const;
      void static_randomize_transaction_commit(size_t idx) const;
      void static_randomize_transaction_rollback(size_t idx) const;
      bool static_randomize_transaction_vec4(size_t idx, size_t leaf,
                                             vvp_vector4_t&value) const;
      bool static_randomize_transaction_object(size_t idx, size_t leaf,
                                               vvp_object_t&value) const;

	// Base type text (rand prefix stripped, e.g. "sb32", "o") and
	// static array element count (1 for scalars) as recorded from
	// the .class directive. Used by randomize to fill and write
	// back array-typed rand properties.
      const std::string& property_base_type(size_t idx) const;
      unsigned property_vec4_width(size_t idx) const;
      bool toggle_coverage_property(size_t idx, unsigned&width,
                                    uint64_t&count) const;
      bool toggle_coverage_layout(unsigned&width) const;
      const vvp_container_layout_s*property_container_layout(size_t idx) const
      { return properties_.at(idx).container_layout.get(); }
      const vvp_container_layout_t&property_layout(size_t idx) const
      { return properties_.at(idx).container_layout; }
      unsigned property_stream_element_width(size_t idx) const
      { return properties_.at(idx).stream_element_width; }
      bool property_stream_element_four_state(size_t idx) const
      { return properties_.at(idx).stream_element_four_state; }
      unsigned property_typespec_width(size_t idx) const;
      bool property_assoc_index_signed(size_t idx) const
      { return properties_.at(idx).assoc_index_signed; }
      vpiHandle property_typespec(size_t idx) const
      { return idx < properties_.size() ? properties_[idx].typespec : nullptr; }
      void set_property_typespec(size_t idx, vpiHandle spec)
      { properties_.at(idx).typespec = spec; }
      unsigned union_vec4_width(void) const;
      bool union_is_four_state(void) const;
      bool property_is_void(size_t idx) const;
      const class_type*property_declared_class_type(size_t idx) const;
      uint64_t property_array_size(size_t idx) const;
        // A rand dynamic array of dynamic arrays: layout D,D (rows are leaves).
      bool property_is_dyn2(size_t idx) const;
      uint64_t property_queue_max_size(size_t idx) const;
      const std::vector<std::pair<int,int> >&
            property_dimensions(size_t idx) const;

      void add_constraint(const std::string&name, const std::string&ir);
      struct constraint_dependency_t {
	    enum kind_t { PROP = 0, MEMBER = 1, ELEM = 2, SIZE = 3 };
	    unsigned kind;
	    unsigned property;
	    unsigned leaf;
	    bool operator<(const constraint_dependency_t&that) const
	    {
		  if (kind != that.kind) return kind < that.kind;
		  if (property != that.property) return property < that.property;
		  return leaf < that.leaf;
	    }
      };
      void add_constraint_state_dependency(unsigned kind, unsigned property,
		unsigned leaf);
      struct constraint_state_call_t {
	    unsigned constraint;
	    std::string label;
	    std::string method;
	    unsigned width;
	    bool is_virtual;
            std::vector<constraint_dependency_t> argument_dependencies;
      };
      void add_constraint_state_call(unsigned constraint, const std::string&label,
		const std::string&method, unsigned width, bool is_virtual);
      const std::vector<constraint_state_call_t>&constraint_state_calls() const
	    { return constraint_state_calls_; }
      size_t constraint_count() const { return constraints_.size(); }
      void set_constraint_static(size_t idx);
      bool constraint_is_static(size_t idx) const;
      bool static_constraint_mode(size_t idx) const;
      void set_static_constraint_mode(size_t idx, bool mode) const;
      const std::string& constraint_name(size_t idx) const;
      const std::string& constraint_ir(size_t idx) const;

	// This method is called after all the properties are
	// defined. This calculates information about the definition.
      void finish_setup(void);

    public:
	// Constructors and destructors for making instances.
      inst_t instance_new() const;
      void instance_delete(inst_t) const;

      void set_vec4(inst_t inst, size_t pid, const vvp_vector4_t&val, size_t idx = 0) const;
      void get_vec4(inst_t inst, size_t pid, vvp_vector4_t&val, size_t idx = 0) const;
      void set_real(inst_t inst, size_t pid, double val, size_t idx = 0) const;
      double get_real(inst_t inst, size_t pid, size_t idx = 0) const;
      void set_string(inst_t inst, size_t pid, const std::string&val, size_t idx = 0) const;
      std::string get_string(inst_t inst, size_t pid, size_t idx = 0) const;
      void set_object(inst_t inst, size_t pid, const vvp_object_t&val, size_t idx) const;
      void get_object(inst_t inst, size_t pid, vvp_object_t&val, size_t idx) const;

      void copy_property(inst_t dst, size_t idx, inst_t src) const;
      unsigned copy_common_initial_sequence(inst_t dst,
			const class_type*src_type, inst_t src) const;

    public: // VPI related methods
      int get_type_code(void) const override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;

    private:
      std::string class_name_;
      bool is_struct_type_ = false;
      bool is_union_type_ = false;
      bool is_tagged_union_type_ = false;
      std::string scope_path_;
      vpiHandle class_typespec_ = nullptr;
      // The elaborated declaration scope is instance-specific for classes
      // synthesized inside module instances. Covergroup set expressions use
      // it to capture module-scope arrays when each object is constructed.
      __vpiScope*covgrp_decl_scope_ = nullptr;
      std::string dispatch_prefix_;
      std::string super_dispatch_prefix_;
      std::vector<std::string> interface_dispatch_prefixes_;

      struct prop_t {
	    std::string name;
	    class_property_t*type;
	    unsigned qualifier = 0;
	    bool rand_flag  = false;
	    bool randc_flag = false;
	    // Declared shortreal: the double carrier narrows to binary32
	    // before storage (IEEE 1800-2017/2023 6.12).
	    bool shortreal_flag = false;
	    bool virtual_interface = false;
	    std::string interface_defname;
	    std::string interface_modport;
	    bool assoc_index_signed = false;
	    std::string base_type;
	    std::vector<vvp_vector4_t> enum_values;
	    std::vector<std::string> enum_names;
	    vpiHandle declared_class_type = 0;
	    vpiHandle typespec = 0;
	    uint64_t array_size = 1;
	    vvp_container_layout_t container_layout;
	    unsigned stream_element_width = 0;
	    bool stream_element_four_state = false;
	    std::vector<std::pair<int,int> > dimensions;
      };
      std::vector<prop_t> properties_;
      struct static_property_cell_t {
	    static_property_cell_t() : storage(0), rand_mode(true) { }
	    vpiHandle storage;
	    std::string storage_label;
	    bool rand_mode;
	    std::map<size_t, bool> rand_mode_leaves;
	    std::map<size_t, std::vector<bool> > randc_history;
	    bool randomize_transaction_active = false;
	    std::map<size_t, vvp_vector4_t> randomize_vec4;
	    std::map<size_t, double> randomize_real;
	    std::map<size_t, std::string> randomize_string;
	    std::map<size_t, vvp_object_t> randomize_object;
	    std::set<size_t> randomize_dirty;
      };
      std::vector<static_property_cell_t*> static_properties_;
      size_t instance_size_;

	// Inherited absolute pids always resolve to the declaring runtime
	// class's cell. This shares both VALUE and rand_mode across sibling
	// derived types while leaving parameter specializations isolated.
      static_property_cell_t*static_property_cell_(size_t idx) const;
      vpiHandle static_property_storage_(size_t idx) const;

      struct constraint_t {
	    std::string name;
	    std::string ir;
      };
      std::vector<constraint_t> constraints_;
      std::vector<bool> static_constraints_;
      mutable std::vector<bool> static_constraint_modes_;
      std::vector<constraint_state_call_t> constraint_state_calls_;

    public:
	// M11: one predicate record of a coverage bin.  Records with
	// the same (prop_idx, tuple) AND together; distinct tuples of
	// one prop OR together.  item_idx groups props into coverage
	// items (coverpoints, then crosses).
      struct cov_bin_t {
	    unsigned cp_idx;
	    unsigned prop_idx;   // 0xFFFFFFFF: no counter (ignore bins)
	    uint64_t lo;         // wildcard: value
	    uint64_t hi;         // wildcard: care mask
	    // kind & 7: 0=normal, 1=ignore, 2=illegal, 3=default,
	    //           4=transition step (tuple = (seq<<8)|step),
	    //           5=illegal default, 6=ignore default
	    // kind & 8: wildcard match ((v ^ lo) & hi == 0)
	    // kind & 128: exact 4-state value; lo packs 2-bit states, hi gives width/chunk.
	    // kind & 512: wide automatic bin; lo is the prefix, hi packs width and prefix bits.
	    // kind & 4096: wide inclusive range; lo indexes covgrp_wide_ranges_.
	    // kind & 8192: expanded wildcard transition array (2-state only).
	    unsigned kind = 0;
	    unsigned tuple = 0;
	    unsigned item_idx = 0;
	    unsigned trans_repeat = 0;
	    uint64_t trans_min = 1;
	    uint64_t trans_max = 1;
	    unsigned trans_alt = 0;
	    unsigned trans_alt_count = 1;
	    unsigned trans_family = 0xFFFFFFFFu;
	    uint64_t trans_base = 0;
	    unsigned guard_idx = 0xFFFFFFFFu;
      };
	static const unsigned COV_REAL_BIN = 0x100;
	static const unsigned COV_WIDE_RANGE_BIN = 0x1000;
	// Dynamic-bin kind flag: array_size encodes the per-instance
	// auto_bin_max property index plus one.
	static const unsigned COV_DYN_AUTO_BINS = 2048;
	  // A KEEP range of a fixed-size family (type_option.distribute_first
	  // with a `with` filter, #3378): values outside the family's keep
	  // ranges hit no bin, while every bin stays a bin.
	static const unsigned COV_DYN_KEEP = 8192;
	// A run-time covergroup bin `with` filter expression for the family.
	// lo_ir holds predicate IR with `i:` atoms for candidate values; the
	// COV_DYN_KEEP flag selects distribute-first keep-set mode.
	static const unsigned COV_DYN_FILTER = 16384;
	struct cov_wide_range_t {
	    unsigned width = 0;
	    std::vector<uint64_t> low;
	    std::vector<uint64_t> high;
	};
      struct cov_item_t {
	    unsigned at_least = 1;
	    unsigned weight = 1;
            unsigned type_weight = 1;
	    int type_weight_prop = -1;
	    std::string weight_ir;
	    int at_least_prop = -1;
	    std::string at_least_ir;
	    int weight_prop = -1;
	    int auto_bin_max_prop = -1;
	    std::string auto_bin_max_ir;
	    unsigned goal = 100;
	    unsigned cross_num_print_missing = 0;
	    std::string comment;
	    std::string type_comment;
	    int goal_prop = -1;
	    int comment_prop = -1;
	    bool is_cross = false;
	    std::string name;   // M12-7: coverpoint/cross label
	    int iff_src = -1;   // parent property for event-driven cross iff
	    int has_guard = -1; // unset preserves old VVP behavior
      };
      struct cov_dyn_bin_t {
	    unsigned cp_idx = 0;
	    unsigned item_idx = 0;
	    unsigned kind = 0;
	    unsigned family = 0;
	    uint64_t array_size = 0;
	    std::string name;
	    std::string lo_ir;
	    std::string hi_ir;
	    unsigned value_width = 64;
	    bool value_signed = false;
	    unsigned guard_idx = 0xFFFFFFFFu;
	    unsigned trans_seq = 0;
	    unsigned trans_term = 0;
	    unsigned trans_repeat = 0;
	    uint64_t trans_min = 1;
	    uint64_t trans_max = 1;
      };
      struct cov_cross_t {
	    unsigned family = 0;
	    unsigned item_idx = 0;
	    unsigned n_dims = 0;
	    bool retain_auto = false;
      };
      struct cov_cross_term_t {
	    unsigned family = 0;
	    unsigned dim = 0;
	    unsigned term_idx = 0;
	    unsigned kind = 0;
	    unsigned source_id = 0;
	    unsigned source_aux = 0;
      };
      struct cov_cross_bin_t {
	    unsigned family = 0;
	    unsigned kind = 0;
	    unsigned target = 0;
	    unsigned guard_idx = COV_NO_GUARD;
	    std::string name;
	    std::string select_ir;
      };
      static const unsigned COV_NO_PROP = 0xFFFFFFFFu;
	static const unsigned COV_NO_FAMILY = 0xFFFFFFFFu;
	static const unsigned COV_NO_GUARD = 0xFFFFFFFFu;
      void add_covgrp_bin(unsigned cp_idx, unsigned prop_idx, uint64_t lo, uint64_t hi,
			  unsigned kind = 0, unsigned tuple = 0,
			  unsigned item_idx = 0, unsigned trans_repeat = 0,
			  uint64_t trans_min = 1, uint64_t trans_max = 1,
			  unsigned trans_alt = 0, unsigned trans_alt_count = 1,
			  unsigned trans_family = COV_NO_FAMILY,
			  uint64_t trans_base = 0,
			  unsigned guard_idx = COV_NO_GUARD);
      void add_covgrp_item(unsigned at_least, unsigned weight, bool is_cross,
			   const std::string&name = std::string(),
			   const std::string&weight_ir = std::string(),
			   int iff_src = -1)
      { cov_item_t it;
	it.at_least = at_least;
	it.weight = weight;
        it.type_weight = weight; // compatibility for untagged older VVP

	it.weight_ir = weight_ir;
	it.is_cross = is_cross;
	it.name = name;
	it.iff_src = iff_src;
	covgrp_items_.push_back(it); }
      bool set_covgrp_item_type_weight(uint64_t idx, unsigned weight)
      { if (idx >= covgrp_items_.size()) return false;
        covgrp_items_[static_cast<size_t>(idx)].type_weight = weight;
        return true; }
      bool set_covgrp_item_type_weight_prop(uint64_t idx, int prop)
      { if (idx >= covgrp_items_.size()) return false;
        covgrp_items_[static_cast<size_t>(idx)].type_weight_prop = prop;
        return true; }
      bool set_covgrp_item_option_props(size_t idx, int at_least_prop,
					 int weight_prop)
      { if (idx >= covgrp_items_.size()) return false;
	covgrp_items_[idx].at_least_prop = at_least_prop;
	covgrp_items_[idx].weight_prop = weight_prop;
	return true; }
      bool set_covgrp_item_option_irs(size_t idx,
				      int auto_bin_max_prop,
				      const std::string&at_least_ir,
				      const std::string&auto_bin_max_ir)
      { if (idx >= covgrp_items_.size()) return false;
	 covgrp_items_[idx].auto_bin_max_prop = auto_bin_max_prop;
	 covgrp_items_[idx].at_least_ir = at_least_ir;
	 covgrp_items_[idx].auto_bin_max_ir = auto_bin_max_ir;
	 return true; }
      bool set_covgrp_item_option_values(size_t idx, int goal_prop,
					 unsigned goal, int comment_prop,
					 const std::string&comment)
	{ if (idx >= covgrp_items_.size()) return false;
	  covgrp_items_[idx].goal_prop = goal_prop;
	  covgrp_items_[idx].goal = goal;
	  covgrp_items_[idx].comment_prop = comment_prop;
	  covgrp_items_[idx].comment = comment;
	  return true; }
      bool set_covgrp_item_cross_num_print_missing(size_t idx, unsigned value)
	{ if (idx >= covgrp_items_.size()) return false;
	  covgrp_items_[idx].cross_num_print_missing = value;
	  return true; }
      bool set_covgrp_item_type_comment(size_t idx, const std::string&comment)
      { if (idx >= covgrp_items_.size()) return false;
	covgrp_items_[idx].type_comment = comment;
	return true; }
      bool set_covgrp_item_guard(size_t idx, bool has_guard)
      { if (idx >= covgrp_items_.size()) return false;
	covgrp_items_[idx].has_guard = has_guard ? 1 : 0;
	return true; }
      size_t covgrp_bin_count() const { return covgrp_bins_.size(); }
      const cov_bin_t& covgrp_bin(size_t idx) const { return covgrp_bins_[idx]; }
	size_t add_covgrp_wide_range(unsigned width,
				     const std::vector<uint64_t>&low,
				     const std::vector<uint64_t>&high);
	const cov_wide_range_t* covgrp_wide_range(size_t idx) const
	{ return idx < covgrp_wide_ranges_.size() ? &covgrp_wide_ranges_[idx] : nullptr; }
	size_t covgrp_wide_range_count() const { return covgrp_wide_ranges_.size(); }
	bool covgrp_cp_real(size_t cp) const
	{ return cp < covgrp_real_cps_.size() && covgrp_real_cps_[cp]; }
      void add_covgrp_dyn_bin(unsigned cp, unsigned item, unsigned kind,
			      unsigned family, uint64_t array_size,
			      const std::string&name,
			      const std::string&lo_ir,
			      const std::string&hi_ir,
			      unsigned value_width = 64,
			      bool value_signed = false,
			      unsigned guard_idx = COV_NO_GUARD,
			      unsigned trans_seq = 0,
			      unsigned trans_term = 0,
			      unsigned trans_repeat = 0,
			      uint64_t trans_min = 1,
			      uint64_t trans_max = 1)
      { cov_dyn_bin_t b;
	b.cp_idx = cp; b.item_idx = item; b.kind = kind; b.family = family;
	b.array_size = array_size; b.name = name; b.lo_ir = lo_ir; b.hi_ir = hi_ir;
	b.value_width = value_width; b.value_signed = value_signed;
	b.guard_idx = guard_idx;
	b.trans_seq = trans_seq; b.trans_term = trans_term;
	b.trans_repeat = trans_repeat; b.trans_min = trans_min;
	b.trans_max = trans_max;
	covgrp_dyn_bins_.push_back(b); }
      size_t covgrp_dyn_bin_count() const { return covgrp_dyn_bins_.size(); }
      const cov_dyn_bin_t& covgrp_dyn_bin(size_t idx) const
      { return covgrp_dyn_bins_[idx]; }
      void add_covgrp_cross(unsigned family, unsigned item, unsigned n_dims,
			    bool retain_auto)
      { cov_cross_t cross;
	cross.family = family; cross.item_idx = item; cross.n_dims = n_dims;
	cross.retain_auto = retain_auto;
	covgrp_crosses_.push_back(cross); }
      size_t covgrp_cross_count() const { return covgrp_crosses_.size(); }
      const cov_cross_t& covgrp_cross(size_t idx) const
      { return covgrp_crosses_[idx]; }
      void add_covgrp_cross_term(unsigned family, unsigned dim,
				 unsigned term_idx, unsigned kind,
				 unsigned source_id, unsigned source_aux)
      { cov_cross_term_t term;
	term.family = family; term.dim = dim; term.term_idx = term_idx;
	term.kind = kind; term.source_id = source_id;
	term.source_aux = source_aux;
	covgrp_cross_terms_.push_back(term); }
      size_t covgrp_cross_term_count() const
      { return covgrp_cross_terms_.size(); }
      const cov_cross_term_t& covgrp_cross_term(size_t idx) const
      { return covgrp_cross_terms_[idx]; }
      void add_covgrp_cross_bin(unsigned family, unsigned kind,
				unsigned target, unsigned guard_idx,
				const std::string&name,
				const std::string&select_ir)
      { cov_cross_bin_t bin;
	bin.family = family; bin.kind = kind; bin.target = target;
	bin.guard_idx = guard_idx;
	bin.name = name; bin.select_ir = select_ir;
	covgrp_cross_bins_.push_back(bin); }
      size_t covgrp_cross_bin_count() const
      { return covgrp_cross_bins_.size(); }
      const cov_cross_bin_t& covgrp_cross_bin(size_t idx) const
      { return covgrp_cross_bins_[idx]; }
      size_t covgrp_item_count() const { return covgrp_items_.size(); }
      const cov_item_t& covgrp_item(size_t idx) const { return covgrp_items_[idx]; }
      unsigned covgrp_item_at_least(class vvp_cobject*obj, size_t idx) const;
      unsigned covgrp_item_weight(class vvp_cobject*obj, size_t idx) const;
      unsigned covgrp_item_type_weight(size_t idx) const;
	// Initialize constant/default at_least and weight slots after constructor
	// formals are stored, so a constructor-dependent weight expression is
	// evaluated against the completed instance.
      void covgrp_init_options(class vvp_cobject*obj) const;
      bool covgrp_eval_ir(class vvp_cobject*obj, const std::string&ir,
			  uint64_t&value) const;
      bool covgrp_eval_ir(class vvp_cobject*obj, const std::string&ir,
			  uint64_t&value, unsigned&width,
			  bool&is_signed) const;
      bool covgrp_eval_ir_item(class vvp_cobject*obj, const std::string&ir,
			       uint64_t item, unsigned width,
			       bool is_signed, uint64_t&value) const;
      bool covgrp_eval_sample_ir(class vvp_cobject*obj, const std::string&ir,
				 uint64_t&value) const;
      bool covgrp_eval_sample_wide_ir(class vvp_cobject*obj,
				      const std::string&ir, uint64_t&value,
				      vvp_vector4_t&wide) const;
      bool is_covergroup() const
      { return covgrp_options_present_ || !covgrp_items_.empty() || !covgrp_bins_.empty()
	    || !covgrp_dyn_bins_.empty() || !covgrp_crosses_.empty()
	    || !covgrp_cross_terms_.empty() || !covgrp_cross_bins_.empty(); }

	// M11: TYPE-level (merged across all instances) hit counters
	// indexed by counter property, and the type coverage computed
	// from them with the same per-item weighted model as instance
	// coverage.
      void type_bump(unsigned prop) const;
      uint32_t type_count(unsigned prop) const;
      void dyn_type_bump(unsigned family, uint64_t bin) const
      { covgrp_dyn_type_counts_[std::make_pair(family, bin)] += 1; }
      uint32_t dyn_type_count(unsigned family, uint64_t bin) const
      { auto it = covgrp_dyn_type_counts_.find(std::make_pair(family, bin));
	return it == covgrp_dyn_type_counts_.end() ? 0 : it->second; }
	uint64_t dyn_type_hits(unsigned family, unsigned at_least) const
	{ uint64_t hits = 0;
	  for (auto&entry : covgrp_dyn_type_counts_)
		if (entry.first.first == family && entry.second >= at_least)
		      hits += 1;
	  return hits; }
      // IEEE 1800-2017/2023 19.11.3: unsized value bins merge by value;
      // scalar and fixed-array bins merge by name/index.
      void dyn_type_register_total(unsigned family,
                                    unsigned __int128 logical) const
      { unsigned __int128&slot = covgrp_dyn_type_totals_[family];
        if (logical > slot) slot = logical; }
      void dyn_type_register_ranges(unsigned family,
            const std::vector<std::pair<uint64_t,uint64_t>>&ranges) const;
      uint64_t dyn_type_register_auto_bin(unsigned family,
            uint64_t low, uint64_t high) const;
      uint64_t dyn_type_register_auto_bin(unsigned family,
            const std::vector<uint64_t>&low,
            const std::vector<uint64_t>&high) const;
      struct cov_cross_region_span_t {
            unsigned term;
            uint64_t lo;
            uint64_t hi;
            cov_cross_region_span_t(unsigned t = 0, uint64_t l = 0,
                  uint64_t h = 0) : term(t), lo(l), hi(h) { }
      };
      typedef std::vector<std::vector<cov_cross_region_span_t>>
            cov_cross_region_t;
      uint64_t cross_type_register_bin(unsigned family,
            const std::vector<std::pair<unsigned,uint64_t>>&name) const;
      uint64_t cross_type_register_sparse_bin(unsigned family,
            const std::vector<std::pair<unsigned,uint64_t>>&name) const;
      void cross_type_register_sparse_region(unsigned family,
            const cov_cross_region_t&region,
            const std::vector<cov_cross_region_t>&exclude =
                  std::vector<cov_cross_region_t>()) const;
      uint64_t trans_type_register_bin(unsigned family,
            const std::vector<uint64_t>&name) const;
      void cross_type_register_named(unsigned family,
            const std::vector<unsigned>&props) const;
      unsigned __int128 dyn_type_total(unsigned family) const
      { auto it = covgrp_dyn_type_totals_.find(family);
	return it == covgrp_dyn_type_totals_.end()
	      ? (unsigned __int128)0 : it->second; }
	uint64_t covgrp_trans_family_size(unsigned family) const;
	unsigned covgrp_trans_family_item(unsigned family) const;
      struct covgrp_options_t {
            // Old VVP without this record retains its previous query modes.
            bool merge_instances = true;
            bool per_instance = false;
            unsigned weight = 1, get_inst_coverage = 1;
            unsigned goal = 100;
            std::string comment;
            std::string name;
            std::string type_comment;
            int weight_prop = -1, get_inst_coverage_prop = -1;
            int per_instance_prop = -1;
            int goal_prop = -1, comment_prop = -1;
            int name_prop = -1;
      };
      void set_covgrp_options(const covgrp_options_t&options)
      { covgrp_options_ = options; covgrp_options_present_ = true; }
      const covgrp_options_t& covgrp_options() const { return covgrp_options_; }
      unsigned covgrp_type_weight() const { return covgrp_type_weight_; }
      void covgrp_type_weight(unsigned weight) { covgrp_type_weight_ = weight; }
      unsigned covgrp_weight(vvp_cobject*obj) const;
      bool covgrp_get_inst_coverage(vvp_cobject*obj) const;
      bool covgrp_per_instance(vvp_cobject*obj) const;
      double type_coverage(class vvp_cobject*context = 0,
                           bool*contributes = nullptr,
                           int selected_item = -1,
                           long double*covered_bins = nullptr,
                           long double*defined_bins = nullptr) const;

	// M11: registry of covergroup types for $get_coverage and the
	// end-of-simulation report.
      static const std::vector<const class_type*>& covgrp_registry();
      static void covgrp_register(const class_type*ct);
      static void covgrp_report(FILE*fd);
      static bool covgrp_db_save(const std::string&path, std::string&err);
      static bool covgrp_db_load(const std::string&path, std::string&err,
                                 bool&missing);
      void covgrp_db_note_sample() const
      { covgrp_sampled_ = true; covgrp_db_live_suppressed_ = false; }

	// M11-3: all live covergroup instances are registered for cumulative
	// option semantics. For event-driven class-embedded covergroups, the
	// same list is walked by %covgrp/sample/all; the parent-handle property
	// links each covergroup object to the containing object whose source and
	// guard properties the event process reads.
      void set_covgrp_parent_prop(int p) { covgrp_parent_prop_ = p; }
      int covgrp_parent_prop() const { return covgrp_parent_prop_; }
      void set_covgrp_event_prop(int p) { covgrp_event_prop_ = p; }
      int covgrp_event_prop() const { return covgrp_event_prop_; }
      void set_covgrp_event_edge(int e) { covgrp_event_edge_ = e; }
      int covgrp_event_edge() const { return covgrp_event_edge_; }
      void add_covgrp_src(int srcprop, int guardsrc)
      { covgrp_srcprops_.push_back(srcprop);
	covgrp_guardsrcs_.push_back(guardsrc);
	covgrp_sample_irs_.push_back(std::string()); }
      bool set_covgrp_sample_ir(size_t cp, const std::string&ir)
      { if (cp >= (size_t)1048576) return false;
	if (cp >= covgrp_sample_irs_.size()) covgrp_sample_irs_.resize(cp + 1);
	covgrp_sample_irs_[cp] = ir;
	return true; }
      int covgrp_srcprop(size_t cp) const
      { return cp < covgrp_srcprops_.size() ? covgrp_srcprops_[cp] : -1; }
      int covgrp_guardsrc(size_t cp) const
      { return cp < covgrp_guardsrcs_.size() ? covgrp_guardsrcs_[cp] : -1; }
      const std::string& covgrp_sample_ir(size_t cp) const
      { static const std::string empty;
	return cp < covgrp_sample_irs_.size() ? covgrp_sample_irs_[cp] : empty; }
      const std::string& covgrp_guard_ir(size_t cp) const
      { static const std::string empty;
	size_t idx = covgrp_src_count() + cp;
	return idx < covgrp_sample_irs_.size() ? covgrp_sample_irs_[idx] : empty; }
      const std::string& covgrp_item_guard_ir(size_t item) const
      { return covgrp_guard_ir(item); }
      const std::string& covgrp_bin_guard_ir(size_t gi) const
      { static const std::string empty;
	size_t idx = covgrp_src_count() + covgrp_item_count() + gi;
	return idx < covgrp_sample_irs_.size() ? covgrp_sample_irs_[idx] : empty; }
      size_t covgrp_src_count() const { return covgrp_srcprops_.size(); }
      void covgrp_live_add(class vvp_cobject*obj) const;
      void covgrp_live_remove(class vvp_cobject*obj) const;
      const std::vector<class vvp_cobject*>& covgrp_live() const
      { return covgrp_live_; }

    private:
      struct covgrp_population_t {
            unsigned __int128 weight = 0;
            long double weighted = 0;
            std::vector<unsigned __int128> item_weight;
            std::vector<long double> item_weighted;
            std::vector<bool> item_has_bins;
            std::vector<unsigned> item_at_least;
            bool has_options = false;
	    // Covered and defined bin counts (19.8 get_coverage(ref int,
	    // ref int)). Older database records omit these counts.
            long double covered = 0, defined = 0;
            std::vector<long double> item_covered, item_defined;
      };
      struct covgrp_instance_snapshot_t {
            uint64_t id = 0;
            double coverage = 0.0;
            std::string comment;
            std::map<unsigned, uint32_t> bin_counts;
            std::vector<unsigned> item_at_least;
            std::vector<unsigned> item_weight;
            std::vector<std::string> item_comments;
              // Value-keyed bin families: hits (at the item's at_least)
              // and logical size.
            std::map<unsigned, std::pair<uint64_t, unsigned __int128>> families;
      };
      uint64_t covgrp_instance_id_(class vvp_cobject*obj) const;
      covgrp_instance_snapshot_t covgrp_snapshot_(class vvp_cobject*obj,
                                                   uint64_t id,
                                                   double coverage) const;
      void covgrp_accumulate_instance_(covgrp_population_t&population,
                                       class vvp_cobject*obj) const;
      std::vector<cov_bin_t> covgrp_bins_;
	std::vector<cov_wide_range_t> covgrp_wide_ranges_;
	std::vector<bool> covgrp_real_cps_;
      std::vector<cov_dyn_bin_t> covgrp_dyn_bins_;
      std::vector<cov_cross_t> covgrp_crosses_;
      std::vector<cov_cross_term_t> covgrp_cross_terms_;
      std::vector<cov_cross_bin_t> covgrp_cross_bins_;
      std::vector<cov_item_t> covgrp_items_;
      mutable std::vector<uint32_t> type_counts_;
      mutable bool covgrp_db_loaded_ = false;
      mutable bool covgrp_sampled_ = false;
      // Loaded population is authoritative until this type is sampled again.
      mutable bool covgrp_db_live_suppressed_ = false;
      mutable std::map<std::pair<unsigned,uint64_t>,uint32_t>
	    covgrp_dyn_type_counts_;
      mutable std::map<unsigned, unsigned __int128> covgrp_dyn_type_totals_;
      mutable std::map<unsigned, std::vector<std::pair<uint64_t,uint64_t>>>
            covgrp_dyn_type_ranges_;
      mutable std::map<unsigned,
            std::map<std::pair<std::vector<uint64_t>,
                               std::vector<uint64_t>>,uint64_t>>
            covgrp_dyn_auto_type_bins_;
      mutable std::map<unsigned,std::map<std::vector<uint64_t>,uint64_t>>
            covgrp_trans_type_bins_;
      struct cov_cross_type_t {
            std::map<std::vector<std::pair<unsigned,uint64_t>>,uint64_t> bins;
            std::set<uint64_t> dense; // bins registered by a dense instance
            std::vector<cov_cross_region_t> sparse_regions;
            long double total = 0;
            std::set<unsigned> named_props;
      };
      mutable std::map<unsigned,cov_cross_type_t> covgrp_cross_type_;
      int covgrp_parent_prop_ = -1;
      int covgrp_event_prop_ = -1;
      int covgrp_event_edge_ = 0;
      std::vector<int> covgrp_srcprops_;
      std::vector<int> covgrp_guardsrcs_;
      std::vector<std::string> covgrp_sample_irs_;
      covgrp_options_t covgrp_options_;
      unsigned covgrp_type_weight_ = 1;
      bool covgrp_options_present_ = false;
      mutable covgrp_population_t covgrp_retired_population_;
      mutable std::vector<class vvp_cobject*> covgrp_live_;
      mutable std::map<const class vvp_cobject*, uint64_t> covgrp_instance_ids_;
      mutable uint64_t covgrp_next_instance_id_ = 0;
      mutable std::vector<covgrp_instance_snapshot_t> covgrp_retired_instances_;
      unsigned covgrp_decl_weight_(class vvp_cobject*obj, size_t idx) const;
      unsigned covgrp_cumulative_at_least_(size_t idx) const;
      std::string covgrp_fingerprint_() const;
};

const class_type* class_type_from_dispatch_prefix(const std::string&prefix);

#endif /* IVL_class_type_H */
