#ifndef IVL_PGate_H
#define IVL_PGate_H
/*
 * Copyright (c) 1998-2026 Stephen Williams (steve@icarus.com)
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

# include  "StringHeap.h"
# include  "named.h"
# include  "PNamedItem.h"
# include  "PDelays.h"
# include  "netlist.h"
# include  <map>
# include  <list>
# include  <vector>
# include  <string>
class PExpr;
class PUdp;
class Module;

/* A bind-to-instance directive is inserted into the target module
 * definition, then filtered against each elaborated instance of that
 * definition. Preserve the parsed path (including selects) so array and
 * generate indices are compared structurally instead of as flattened text.
 * Filter objects are shared by every bound instantiation from one directive.
 * Absolute paths keep designwide match state, while relative paths keep
 * match and diagnostic state for each elaborated declaration-scope
 * occurrence. */
struct bind_instance_filter_t : public LineInfo {
      enum mode_t { DEFINITION, ABSOLUTE, RELATIVE };

      bind_instance_filter_t()
      : mode(ABSOLUTE), origin(0), origin_generate(0),
        relative_base_generate(0), activated(true), matched(false),
        invalid(false), shape_matched(false), unselected_array(false)
      { }

      mode_t mode;
      pform_name_t path;
      const Module*origin;
      const PGenerate*origin_generate;
        // The first path component can resolve in an enclosing generate or
        // module scope. Keep that lexical base separate from the scope whose
        // elaborated occurrences activate the directive.
      const PGenerate*relative_base_generate;
        // Module/generate-contained directives are activated only after
        // their containing scope has itself been elaborated. This keeps an
        // excluded owner from mutating unrelated design roots.
      mutable bool activated;
      mutable bool matched;
      mutable bool invalid;
      mutable bool shape_matched;
      mutable bool unselected_array;
        // Relative directives occur once per elaborated declaration scope.
        // Keep their state per occurrence so one valid parameter
        // specialization cannot hide an invalid or missing sibling.
      mutable std::set<const NetScope*>matched_origins;
      mutable std::set<const NetScope*>invalid_origins;
      mutable std::set<const NetScope*>shape_matched_origins;
      mutable std::set<const NetScope*>unselected_array_origins;
      mutable std::multimap<const NetScope*,const NetScope*>
            relative_base_owners;
        // An absolute path is also evaluated once per elaborated declaration
        // scope. Different owners may legally select different designwide
        // targets; only an actual overlap introduces a duplicate name.
      mutable std::set<const NetScope*>absolute_owners;
      mutable std::set<const NetScope*>duplicate_targets;
        // Scope filtering is first performed during scope elaboration. Cache
        // that decision so the signal and statement passes neither
        // reevaluate select expressions nor repeat diagnostics.
      mutable std::set<const NetScope*>evaluated_targets;
      mutable std::set<const NetScope*>selected_targets;
        // The declaration-scope occurrence that selected each accepted target.
        // Bind instantiations resolve their cell through this occurrence's
        // configuration mapping.
      mutable std::map<const NetScope*,const NetScope*>selected_owners;
};

/*
 * A PGate represents a Verilog gate. The gate has a name and other
 * properties, and a set of pins that connect to wires. It is known at
 * the time a gate is constructed how many pins the gate has.
 *
 * This pins of a gate are connected to expressions. The elaboration
 * step will need to convert expressions to a network of gates in
 * order to elaborate expression inputs, but that can easily be done.
 *
 * The PGate base class also carries the strength0 and strength1
 * strengths for those gates where the driver[s] can be described by a
 * single strength pair. There is a strength of the 0 drive, and a
 * strength of the 1 drive.
 */
class PGate : public PNamedItem {

    public:
      explicit PGate(perm_string name, std::list<PExpr*>*pins,
		     const std::list<PExpr*>*del);

      explicit PGate(perm_string name, std::list<PExpr*>*pins,
		     PExpr*del);

      explicit PGate(perm_string name, std::list<PExpr*>*pins);

      virtual ~PGate() override;

      void set_ranges(std::list<pform_range_t>*ranges);
      bool is_array() const { return ranges_ != 0; }
      size_t array_rank() const { return ranges_ ? ranges_->size() : 0; }

      perm_string get_name() const { return name_; }

	// This evaluates the delays as far as possible, but returns
	// an expression, and do not signal errors.
      void eval_delays(Design*des, NetScope*scope,
		       NetExpr*&rise_time,
		       NetExpr*&fall_time,
		       NetExpr*&decay_time,
		       PDelays::mode_t mode = PDelays::EXPRESSIONS) const;

      unsigned delay_count() const;
	/* The delay expression IDX as written, or nil. */
      PExpr* delay_expr(unsigned idx) const { return delay_.delay_expr(idx); }

      unsigned pin_count() const { return pins_.size(); }
      PExpr*pin(unsigned idx) const { return pins_[idx]; }

      ivl_drive_t strength0() const;
      ivl_drive_t strength1() const;

      bool strength_specified() const;
      void strength_specified(bool);

      void strength0(ivl_drive_t);
      void strength1(ivl_drive_t);

      std::map<perm_string,PExpr*> attributes;

      virtual void dump(std::ostream&out, unsigned ind =4) const;
      virtual void elaborate(Design*des, NetScope*scope) const;
      virtual void elaborate_scope(Design*des, NetScope*sc) const;
      virtual bool elaborate_sig(Design*des, NetScope*scope) const;

      SymbolType symbol_type() const override;

    protected:
      const std::vector<PExpr*>& get_pins() const { return pins_; }
      const std::list<pform_range_t>*get_ranges() const { return ranges_; }

      unsigned calculate_array_size_(Design*, NetScope*,
				     long&high, long&low) const;

      void dump_pins(std::ostream&out) const;
      void dump_delays(std::ostream&out) const;
      void dump_ranges(std::ostream&out) const;

    private:
      perm_string name_;
      PDelays delay_;
      std::vector<PExpr*>pins_;

      std::list<pform_range_t>*ranges_;

      ivl_drive_t str0_, str1_;
      bool strength_specified_;

      void set_pins_(std::list<PExpr*>*pins);

    private: // not implemented
      PGate(const PGate&);
      PGate& operator= (const PGate&);
};

/* A continuous assignment has a single output and a single input. The
   input is passed directly to the output. This is different from a
   BUF because elaboration may need to turn this into a vector of
   gates. */
class PGAssign  : public PGate {

    public:
      explicit PGAssign(std::list<PExpr*>*pins);
      explicit PGAssign(std::list<PExpr*>*pins, std::list<PExpr*>*dels);
      ~PGAssign() override;

      void dump(std::ostream&out, unsigned ind =4) const override;
      virtual void elaborate(Design*des, NetScope*scope) const override;

	// True for a net declaration assignment (vpiNetDeclAssign, 37.47).
      bool net_decl_assign = false;

    private:
	// The delays as written, elaborated quietly for vpiDelay (37.47);
	// empty unless every one of them can be.
      std::vector<NetExpr*> vpi_delays_(Design*des, NetScope*scope) const;
      void elaborate_unpacked_array_(Design*des, NetScope*scope, NetNet*lval,
				     NetExpr*rise_time, NetExpr*fall_time,
				     NetExpr*decay_time, bool sample_delay) const;
};


/*
 * A net alias (IEEE 1800-2017 23.3.1): `alias a = b = c;'. Every pin names a
 * whole net of the same width; elaboration joins them with always-on
 * bidirectional switches so they behave as one net.
 */
class PGAlias  : public PGate {

    public:
      explicit PGAlias(std::list<PExpr*>*pins);
      ~PGAlias() override;

      void dump(std::ostream&out, unsigned ind =4) const override;
      virtual void elaborate(Design*des, NetScope*scope) const override;
};


/*
 * The Builtin class is specifically a gate with one of the builtin
 * types. The parser recognizes these types during parse. These types
 * have special properties that allow them to be treated specially.
 *
 * A PGBuiltin can be grouped into an array of devices. If this is
 * done, the msb_ and lsb_ are set to the indices of the array
 * range. Elaboration causes a gate to be created for each element of
 * the array, and a name will be generated for each gate.
 */
class PGBuiltin  : public PGate {

    public:
      enum Type { AND, NAND, OR, NOR, XOR, XNOR, BUF, BUFIF0, BUFIF1,
		  NOT, NOTIF0, NOTIF1, PULLDOWN, PULLUP, NMOS, RNMOS,
		  PMOS, RPMOS, CMOS, RCMOS, TRAN, RTRAN, TRANIF0,
		  TRANIF1, RTRANIF0, RTRANIF1 };

    public:
      explicit PGBuiltin(Type t, perm_string name,
			 std::list<PExpr*>*pins,
			 const std::list<PExpr*>*del);
      explicit PGBuiltin(Type t, perm_string name,
			 std::list<PExpr*>*pins,
			 PExpr*del);
      ~PGBuiltin() override;

      Type type() const { return type_; }
      const char * gate_name() const;

      virtual void dump(std::ostream&out, unsigned ind =4) const override;
      virtual void elaborate(Design*, NetScope*scope) const override;

    private:
      void calculate_gate_and_lval_count_(unsigned&gate_count,
                                          unsigned&lval_count) const;

      NetNode* create_gate_for_output_(Design*, NetScope*,
				       perm_string gate_name,
				       unsigned instance_width) const;

      bool check_delay_count(Design*des) const;

      Type type_;
};

/*
 * This kind of gate is an instantiation of a module. The stored type
 * is the name of a module definition somewhere in the pform. This
 * type also handles UDP devices, because it is generally not known at
 * parse time whether a name belongs to a module or a UDP.
 */
class PGModule  : public PGate {

    public:
	// The name is the *instance* name of the gate.

	// If the binding of ports is by position, this constructor
	// builds everything all at once.
      explicit PGModule(perm_string type, perm_string name,
			std::list<PExpr*>*pins);

	// If the binding of ports is by name, this constructor takes
	// the bindings and stores them for later elaboration.
      explicit PGModule(perm_string type, perm_string name,
			named_pexpr_t *pins, unsigned npins);

	// If the module type is known by design, then use this
	// constructor.
      explicit PGModule(Module*type, perm_string name);

      ~PGModule() override;

	// Parameter overrides can come as an ordered list, or a set
	// of named expressions.
      void set_parameters(std::list<PExpr*>*o);
      void set_parameters(named_pexpr_t *pa, unsigned npa);

      virtual void dump(std::ostream&out, unsigned ind =4) const override;
      virtual void elaborate(Design*, NetScope*scope) const override;
      virtual void elaborate_scope(Design*des, NetScope*sc) const override;
      virtual bool elaborate_sig(Design*des, NetScope*scope) const override;

	// This returns the module name of this module. It is a
	// permallocated string.
      perm_string get_type() const;

      // Checker port lists use named_pexpr_t entries for named connections.
      bool has_duplicate_wildcard_port_connections() const;
	// Instantiation-site attributes keep their source locations so the
	// deferred VPI evaluation can report the instance origin.
      void set_instantiation_attributes(const std::list<named_pexpr_t>*attr);
      const std::map<perm_string,named_pexpr_t>& instantiation_attributes() const
	{ return inst_attributes_; }
      void mark_no_port_list() { no_port_list_ = true; }
      void mark_drive_strength() { drive_strength_specified_ = true; }
	// Resolve one formal port's actual connection without diagnostics.
	// Used for early interface member type discovery before full port
	// binding in elaborate_mod_.  The returned pointer is borrowed.
      bool early_port_actual(const Module*rmod, unsigned pidx,
			     const PExpr*&actual, bool&implicit) const;

	// Bind this instance to a declaration selected at parse time (a
	// local or imported package checker).
      void set_bound_type(Module*type) { bound_type_ = type; }
      Module* bound_type() const { return bound_type_; }
      void set_lexical_pos(unsigned pos) { lexical_pos_ = pos; }
      unsigned get_lexical_pos() const { return lexical_pos_; }

	// When this instantiation was created by a bind directive that
	// targets specific instances (bind top.u1 ... / bind mod : u1,
	// u2 ...), these structured filters restrict which instances of
	// the containing module elaborate the bound instance. An empty
	// filter (the ordinary bind-to-definition form) applies everywhere.
      void set_bind_instance_filter(
            const std::vector<bind_instance_filter_t*>&filter)
      { bind_filter_ = filter; }
      void mark_bind_instance() { is_bind_instance_ = true; }
      bool is_bind_instance() const { return is_bind_instance_; }
      void disable_bind_instance() { bind_disabled_ = true; }

    private:
      Module*bound_type_;
      unsigned lexical_pos_ = 0;
      std::vector<bind_instance_filter_t*> bind_filter_;
      bool bind_filter_ok_(Design*des, NetScope*sc) const;
      const NetScope* bind_selected_owner_(const NetScope*sc) const;
      bool is_bind_instance_;
      bool bind_disabled_;
      mutable std::set<const NetScope*> bind_rejected_scopes_;
      mutable std::set<const NetScope*> bind_elaborated_scopes_;
      mutable std::set<const NetScope*> bind_overlap_reported_scopes_;
      perm_string type_;
      std::list<PExpr*>*overrides_;
      named_pexpr_t *pins_;
      unsigned npins_;
      bool no_port_list_;
      bool drive_strength_specified_ = false;
      std::map<perm_string,named_pexpr_t> inst_attributes_;

	// These members support parameter override by name
      named_pexpr_t *parms_;
      unsigned nparms_;

      friend class delayed_elaborate_scope_mod_instances;
      void elaborate_mod_(Design*, Module*mod, NetScope*scope) const;
      void elaborate_udp_(Design*, PUdp  *udp, NetScope*scope) const;
      void elaborate_scope_mod_(Design*des, Module*mod, NetScope*sc) const;
      void elaborate_scope_mod_instances_(Design*des, Module*mod, NetScope*sc) const;
      bool elaborate_sig_mod_(Design*des, NetScope*scope, const Module*mod) const;
      void note_variable_array_port_actuals_(NetScope*scope,
					    const Module*mod, NetScope*instance) const;
	// Not currently used.
#if 0
      bool elaborate_sig_udp_(Design*des, NetScope*scope, PUdp*udp) const;
#endif

      NetNet*resize_net_to_port_(Design*des, NetScope*scope,
				 NetNet*sig, unsigned port_wid,
				 NetNet::PortType dir, bool as_signed) const;
};

#endif /* IVL_PGate_H */
