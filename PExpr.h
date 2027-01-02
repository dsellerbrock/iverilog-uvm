#ifndef IVL_PExpr_H
#define IVL_PExpr_H
/*
 * Copyright (c) 1998-2025 Stephen Williams <steve@icarus.com>
 * Copyright CERN 2013 / Stephen Williams (steve@icarus.com)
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
# include  <vector>
# include  <valarray>
# include  <memory>
# include  <utility>
# include  "netlist.h"
# include  "verinum.h"
# include  "LineInfo.h"
# include  "Module.h"
# include  "pform_types.h"

class Design;
class PGenerate;
class LexicalScope;
class NetNet;
class PExpr;
class PBlock;
class PLet;
class NetExpr;
class NetScope;
class PPackage;
struct symbol_search_results;
struct cond_clause_t;

// Bound recursive let expansion during expression elaboration and validation.
constexpr int LET_EXPAND_DEPTH_MAX = 64;

/* Parse-form pattern tree shared by case-matches, pattern conditionals and
 * the matches predicate of a conditional expression (IEEE 1800-2017 12.6).
 * Structure children may be positional or carry their named member key. */
class PMatchPattern : public LineInfo {
    public:
      enum kind_t { CONSTANT, VARIABLE, WILDCARD, TAGGED, STRUCTURE };

      explicit PMatchPattern(kind_t kind);
      ~PMatchPattern() override;

      kind_t kind() const { return kind_; }
      PExpr* expression() const { return expression_; }
      perm_string name() const { return name_; }
      bool has_member_name() const { return has_member_name_; }
      perm_string member_name() const { return member_name_; }
      const std::vector<PMatchPattern*>& children() const { return children_; }

      void expression(PExpr*expr) { expression_ = expr; }
      void name(perm_string name) { name_ = name; }
      void member_name(perm_string name)
      { member_name_ = name; has_member_name_ = true; }
      void children(std::vector<PMatchPattern*>*children);

      void declare_implicit_nets(LexicalScope*scope, NetNet::Type type);
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const;
      void reloc_lexical_pos_bind(bool parameter_context = false);
      void dump(std::ostream&out) const;

    private:
      kind_t kind_;
      PExpr*expression_ = nullptr;
      perm_string name_;
      bool has_member_name_ = false;
      perm_string member_name_;
      std::vector<PMatchPattern*>children_;
};

/*
 * The PExpr class hierarchy supports the description of
 * expressions. The parser can generate expression objects from the
 * source, possibly reducing things that it knows how to reduce.
 */

class PExpr : public LineInfo {

    public:

	// Conservative name search supporting the IEEE 1800-2017 9.3.2
	// check in Statement::detached_fork_refs_name(). Returns true if
	// this expression MIGHT refer to `name'. An expression kind that
	// does not override this is assumed to refer to it, so a missing
	// override costs precision, never soundness.
      virtual bool refs_name(perm_string name) const;
	// Mode values used by test_width() (see below for description).
      enum width_mode_t { SIZED, UNSIZED, EXPAND, LOSSLESS, UPSIZE };

        // Flag values that can be passed to elaborate_expr().
      static const unsigned NO_FLAGS     = 0x0;
      static const unsigned NEED_CONST   = 0x1;
      static const unsigned SYS_TASK_ARG = 0x2;
      static const unsigned SYS_TASK_ARG_OUTPUT = 0x1000;
      // Permit a whole fixed unpacked array as a bit-stream cast source.
      static const unsigned BITSTREAM_CAST_ARG = 0x4000;
      // Assignment operators are forbidden in expressions within a
      // procedural continuous assignment (IEEE 1800-2017/2023 11.3.6).
      static const unsigned PROC_CONT_ASSIGN_EXPR = 0x2000;
      static const unsigned ANNOTATABLE  = 0x4;
      // Permit the symbolic unbounded value only while evaluating a value
      // parameter assignment or the argument of $isunbounded().
      static const unsigned ALLOW_UNBOUNDED = 0x8;
      // A queue/dynamic-array concatenation collection operand is converted
      // one member at a time to the destination element type. This permits
      // the member's slowest-varying array kind to differ without weakening
      // whole-container assignment checks.
      static const unsigned CONTAINER_SPLICE_ARG = 0x10;
      // A fixed-array actual passed to an unsized DPI open-array formal keeps
      // every actual unpacked range (IEEE 1800-2017/2023 35.5.6.1). Native
      // subroutine formals deliberately do not receive this relaxation.
      static const unsigned DPI_OPEN_ARRAY_ARG = 0x20;
      // Native task/function positional-array formals require equivalent
      // element types at their one permitted array-kind boundary. Keep the
      // ordinary-assignment bit/logic interoperability extension out of this
      // path.
      static const unsigned NATIVE_ARRAY_FORMAL_ARG = 0x40;
      // The optional initializer of a dynamic-array new constructor must
      // itself be an assignment-compatible array (IEEE 1800-2017/2023 7.5.1).
      // Do not apply scalar-to-element contextualization while elaborating it.
      static const unsigned DARRAY_NEW_INIT = 0x80;
      // Check array element equivalence before scalar-context conversions
      // for a fixed child of an associative-array assignment pattern.
      static const unsigned ASSOC_FIXED_PATTERN_ITEM = 0x8000;
      // Keep the member boundary when reading a packed part-select for ++/--.
      static const unsigned PACKED_PART_INCDEC = 0x10000;
      // The real conversion target is shortreal: carry a binary32 cast
      // through elaboration instead of the generic binary64 real cast.
      static const unsigned SHORTREAL_CAST = 0x20000;
      // Keep source operations in a force RHS for VPI operand traversal.
      static const unsigned VPI_FORCE_RHS = 0x40000;

	// Convert width mode to human-readable form.
      static const char*width_mode_name(width_mode_t mode);

      PExpr();
      virtual ~PExpr() override;

      // Source binding for a let reference in a clocking assertion.
      PLet* bound_let() const { return bound_let_; }
      void set_bound_let(PLet*let) { bound_let_ = let; }
      bool clocking_assertion_local() const { return clocking_assertion_local_; }
      void set_clocking_assertion_local(bool local) { clocking_assertion_local_ = local; }
      bool is_clocking_value_ref() const { return bound_let_ || clocking_assertion_local_; }
      void mark_sva_future_action_block() { sva_future_action_block_ = true; }
      bool sva_future_action_block() const { return sva_future_action_block_; }

      // Named-sequence actuals retain the lexical scope of the call site
      // while their expression tree is cloned into a declaration scope.
      bool sva_actual_scope() const { return sva_actual_scope_; }
      void sva_actual_scope(bool value) { sva_actual_scope_ = value; }
      // A whole property operand retained in a Boolean lowering.
      bool sva_property_operand() const { return sva_property_operand_; }
      void mark_sva_property_operand() { sva_property_operand_ = true; }
      const Module* sva_actual_module() const { return sva_actual_module_; }
      const PGenerate* sva_actual_generate() const
      { return sva_actual_generate_; }
      const std::vector<perm_string>& sva_actual_prefix() const
      { return sva_actual_prefix_; }
      void sva_actual_context(const Module*module, const PGenerate*generate,
			      const std::vector<perm_string>&prefix)
      {
	    sva_actual_module_ = module;
	    sva_actual_generate_ = generate;
	    sva_actual_prefix_ = prefix;
      }

      virtual void dump(std::ostream&) const;

        // This method tests whether the expression contains any identifiers
        // that have not been previously declared in the specified scope or
        // in any containing scope. Any such identifiers are added to the
        // specified scope as scalar nets of the specified type.
        //
        // This operation must be performed by the parser, to ensure that
        // subsequent declarations do not affect the decision to create an
        // implicit net.
      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type);

        // This method tests whether the expression contains any
        // references to automatically allocated variables.
      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const;

	// SystemVerilog bind directives (IEEE 1800-2017 23.11) insert
	// their port/parameter expressions into the TARGET module, where
	// they must resolve as if written at the end of the target's
	// body. This method recursively resets identifier lexical
	// positions to end-of-scope so the declaration-before-use check
	// does not reject target names declared "after" the directive's
	// own parse position (e.g. binds in a different source file).
      virtual void reloc_lexical_pos_bind(bool parameter_context = false);

	// This method tests the type and width that the expression wants
	// to be. It should be called before elaborating an expression to
	// figure out the type and width of the expression. It also figures
	// out the minimum width that can be used to evaluate the expression
	// without changing the result. This allows the expression width to
	// be pruned when not all bits of the result are used.
	//
	// Normally mode should be initialized to SIZED before starting to
	// test the width of an expression. In SIZED mode the expression
	// width will be calculated strictly according to the IEEE standard
	// rules for expression width.
	//
	// If the expression is found to contain an unsized literal number
	// and gn_strict_expr_width_flag is set, mode will be changed to
	// UNSIZED. In UNSIZED mode the expression width will be calculated
	// exactly as in SIZED mode - the change in mode simply flags that
	// the expression contains an unsized numbers.
	//
	// If the expression is found to contain an unsized literal number
	// and gn_strict_expr_width_flag is not set, mode will be changed
	// to LOSSLESS. In LOSSLESS mode the expression width will be
	// calculated as the minimum width necessary to avoid arithmetic
	// overflow or underflow.
	//
	// Once in LOSSLESS mode, if the expression is found to contain
	// an operation that coerces a vector operand to a different type
	// (signed <-> unsigned), mode will be changed to UPSIZE. UPSIZE
	// mode is the same as LOSSLESS, except that the final expression
	// width will be forced to be at least integer_width. This is
	// necessary to ensure compatibility with the IEEE standard, which
	// requires unsized numbers to be treated as having the same width
	// as an integer. The lossless width calculation is inadequate in
	// this case because coercing an operand to a different type means
	// that the expression no longer obeys the normal rules of arithmetic.
	//
	// If mode is initialized to EXPAND instead of SIZED, the expression
	// width will be calculated as the minimum width necessary to avoid
	// arithmetic overflow or underflow, even if it contains no unsized
	// literals. mode will be changed LOSSLESS or UPSIZE as described
	// above. This supports a non-standard mode of expression width
	// calculation.
	//
	// When the final value of mode is UPSIZE, the width returned by
	// this method is the calculated lossless width, but the width
	// returned by a subsequent call to the expr_width method will be
	// the final expression width.
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode);

	// After the test_width method is complete, these methods
	// return valid results.
      ivl_variable_type_t expr_type() const { return expr_type_; }
      unsigned expr_width() const           { return expr_width_; }
      unsigned min_width() const            { return min_width_; }
      bool has_sign() const                 { return signed_flag_; }

        // This method allows the expression type (signed/unsigned)
        // to be propagated down to any context-dependant operands.
      void cast_signed(bool flag) { signed_flag_ = flag; }

	// This is the more generic form of the elaborate_expr method
	// below. The plan is to replace the simpler elaborate_expr
	// method with this version, which can handle more advanced
	// types. But for now, this is only implemented in special cases.
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const;

	// Procedural elaboration of the expression. The expr_width is
	// the required width of the expression.
	//
	// The sys_task_arg flag is true if expressions are allowed to
	// be incomplete.
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid,
                                     unsigned flags) const;

	// This method elaborates the expression as gates, but
	// restricted for use as l-values of continuous assignments.
      virtual NetNet* elaborate_lnet(Design*des, NetScope*scope,
                                     bool var_allowed_in_sv) const;

	// This is similar to elaborate_lnet, except that the
	// expression is evaluated to be bi-directional. This is
	// useful for arguments to inout ports of module instances and
	// ports of tran primitives.
      virtual NetNet* elaborate_bi_net(Design*des, NetScope*scope,
                                       bool var_allowed_in_sv,
                                       net_alias_operand_t*alias = nullptr) const;
      virtual NetNet* elaborate_pass_net(Design*des, NetScope*scope,
                                        bool var_allowed_in_sv) const;

	// Expressions that can be in the l-value of procedural
	// assignments can be elaborated with this method. If the
	// is_cassign or is_force flags are true, then the set of
	// valid l-value types is slightly modified to accommodate
	// the Verilog procedural continuous assignment statements.
      virtual NetAssign_* elaborate_lval(Design*des,
					 NetScope*scope,
					 bool is_cassign,
					 bool is_force,
					 bool is_init = false,
					 bool read_only_ref = false) const;

	// This method returns true if the expression represents a
        // structural net that can have multiple drivers. This is
        // used to test whether an input port connection can be
        // collapsed to a single wire.
      virtual bool is_collapsible_net(Design*des, NetScope*scope,
                                      NetNet::PortType port_type) const;

    protected:
      unsigned fix_width_(width_mode_t mode);

	// The derived class test_width methods should fill these in.
      ivl_variable_type_t expr_type_;
      unsigned expr_width_;
      unsigned min_width_;
      bool signed_flag_;
      PLet*bound_let_ = nullptr;
      bool clocking_assertion_local_ = false;
      bool sva_actual_scope_ = false;
      bool sva_property_operand_ = false;
      bool sva_future_action_block_ = false;
      const Module*sva_actual_module_ = nullptr;
      const PGenerate*sva_actual_generate_ = nullptr;
      std::vector<perm_string>sva_actual_prefix_;

    private: // not implemented
      PExpr(const PExpr&);
      PExpr& operator= (const PExpr&);
};

// True while elaborating expressions that are part of a procedural
// statement. IEEE 1800-2017/2023 13.4 restricts function calls with output,
// inout, or non-const ref arguments to this context.
extern bool pform_procedural_expr_context;
// True while elaborating the l-value of a procedural continuous
// assignment, deassign, force, or release statement.
extern bool pform_procedural_cassign_lval;
extern bool pform_sva_action_block_active;
extern bool pform_default_argument_context;
extern bool pform_default_argument_requires_procedural_context;
// True while testing the expression operand of a type() operator.
extern bool pform_type_operator_context;

class PExprProceduralContextGuard {
    public:
      explicit PExprProceduralContextGuard(bool enable)
      : old_(pform_procedural_expr_context)
      { pform_procedural_expr_context = enable; }
      ~PExprProceduralContextGuard()
      { pform_procedural_expr_context = old_; }
    private:
      bool old_;
};

class PExprProcCassignLvalGuard {
    public:
      PExprProcCassignLvalGuard()
      : old_(pform_procedural_cassign_lval)
      { pform_procedural_cassign_lval = true; }
      ~PExprProcCassignLvalGuard()
      { pform_procedural_cassign_lval = old_; }
    private:
      bool old_;
};

// True while elaborating the right-hand side of a checker variable
// assignment. IEEE 1800-2017/2023 17.8 forbids there a function with
// output, inout, or non-const ref arguments.
extern bool pform_checker_assign_rval_context;

class PExprCheckerAssignRvalGuard {
    public:
      explicit PExprCheckerAssignRvalGuard(bool enable)
      : old_(pform_checker_assign_rval_context)
      { pform_checker_assign_rval_context = enable; }
      ~PExprCheckerAssignRvalGuard()
      { pform_checker_assign_rval_context = old_; }
    private:
      bool old_;
};

class PExprTypeOperatorContextGuard {
    public:
      PExprTypeOperatorContextGuard()
      : old_(pform_type_operator_context)
      { pform_type_operator_context = true; }
      ~PExprTypeOperatorContextGuard()
      { pform_type_operator_context = old_; }
    private:
      bool old_;
};

/* Boolean match predicate, with an optional &&& tail in a conditional
 * expression. Pattern bindings remain owned by the conditional expression's
 * implicit true-arm scope. */
class PEMatches : public PExpr {
    public:
      PEMatches(PExpr*subject, PMatchPattern*pattern,
                NetCase::TYPE case_type = NetCase::EQ);
      ~PEMatches() override;

      PExpr* subject() const { return subject_; }
      PMatchPattern* pattern() const { return pattern_; }
      NetCase::TYPE case_type() const { return case_type_; }
      void set_conditional_tail(PExpr*tail) { conditional_tail_ = tail; }
      PExpr* conditional_tail() const { return conditional_tail_; }
      /* A plain expression clause that precedes this match in a conditional
       * predicate chain, e.g. the `y' of `y &&& v matches ... ? n : -1'.
       * It is evaluated before the match, in the enclosing scope. */
      void set_prefix(PExpr*prefix) { prefix_ = prefix; }
            PExpr*prefix() const { return prefix_; }

      /* For a pattern subject that is an arbitrary expression, the subject
         is evaluated once into this temporary net.  The assignment expression
         that performs that evaluation must be evaluated before the match. */
      mutable NetNet*expr_subject_net_ = nullptr;
      mutable NetExpr*expr_subject_capture_ = nullptr;

      void dump(std::ostream&out) const override;
      void declare_implicit_nets(LexicalScope*scope,
                                 NetNet::Type type) override;
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;
      void reloc_lexical_pos_bind(bool parameter_context = false) override;
      unsigned test_width(Design*des, NetScope*scope,
                          width_mode_t&mode) override;
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              unsigned expr_wid,
                              unsigned flags) const override;

    private:
      PExpr*subject_;
      PMatchPattern*pattern_;
      NetCase::TYPE case_type_;
      PExpr*conditional_tail_ = nullptr;
      PExpr*prefix_ = nullptr;
};

/* One cond_predicate (IEEE 1800-2017/2023 12.4) with pattern clauses and
 * their ordered bindings. */
class PECondPredicate : public PExpr {
    public:
      explicit PECondPredicate(std::vector<cond_clause_t*> clauses);
      ~PECondPredicate() override;

      void dump(std::ostream&out) const override;
      bool refs_name(perm_string name) const override;
      void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;
      void reloc_lexical_pos_bind(bool parameter_context = false) override;
      unsigned test_width(Design*des, NetScope*scope, width_mode_t&mode) override;
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              unsigned expr_wid, unsigned flags) const override;

      LexicalScope* consequent_scope(LexicalScope*scope) const;
      NetScope* consequent_scope(Design*des, NetScope*scope) const;
      const std::vector<cond_clause_t*>& clauses() const { return clauses_; }

    private:
      std::vector<cond_clause_t*> clauses_;
};

std::ostream& operator << (std::ostream&, const PExpr&);

/* IEEE 1800-2017 10.9 assignment-pattern keys. A key written as an
 * expression is resolved against the target: for a structure a bare
 * identifier can name a member, while for an array it is a constant
 * declared index. Types and default are syntactically unambiguous. */
struct assignment_pattern_key_t {
      enum kind_t { EXPR, TYPE, DEFAULT };

      explicit assignment_pattern_key_t(kind_t k = EXPR)
      : kind(k), expr(nullptr), type(nullptr) { }

      kind_t kind;
      PExpr*expr;
      data_type_t*type;
};

struct assignment_pattern_item_t {
      assignment_pattern_key_t key;
      PExpr*value;
};

class PEAssignPattern : public PExpr {
    public:
      explicit PEAssignPattern();
      explicit PEAssignPattern(const std::list<PExpr*>&p);
      explicit PEAssignPattern(const std::list<std::pair<perm_string,PExpr*>>&named);
      explicit PEAssignPattern(const std::list<assignment_pattern_item_t>&keyed);
      // Replication form: '{N{elem0, elem1, ...}} — parms_ holds the base elements,
      // replication_ holds the count expression.
      explicit PEAssignPattern(PExpr*replication, const std::list<PExpr*>&p);
      ~PEAssignPattern() override;

      void dump(std::ostream&) const override;

      virtual unsigned test_width(Design*des, NetScope*scope, width_mode_t&mode) override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid,
                                     unsigned flags) const override;
      void reloc_lexical_pos_bind(bool parameter_context) override;
      const std::vector<PExpr*>& parms() const { return parms_; }
      const std::vector<perm_string>& parm_names() const { return parm_names_; }
      const std::vector<assignment_pattern_key_t>& keys() const { return keys_; }
	// Non-null when the pattern is exactly `'{default: value}'.
      PExpr* lone_default_() const;
	// Effective element list, expanding the `'{N{...}}' replication
	// form. False (diagnosed) when N is not a usable constant.
      bool expand_replication_(Design*des, NetScope*scope,
			       std::vector<PExpr*>&out) const;
      bool resolve_keyed_dimension_(Design*des, NetScope*scope,
				    const netrange_t&range,
				    ivl_type_t element_type,
				    std::vector<PExpr*>&out,
				    bool allow_unmatched = false) const;
      PExpr* replication() const { return replication_; }
    private:
	// decl_type is the DECLARED type the dims were flattened from,
	// carried along so a nested pattern can be matched against the
	// real element type (a packed struct, say) instead of against a
	// bit count. Nil keeps the pure dimension-list behaviour.
      NetExpr* elaborate_expr_packed_(Design *des, NetScope *scope,
				      ivl_variable_type_t base_type,
				      unsigned int width,
				      const netranges_t &dims,
				      unsigned int cur_dim,
				      bool need_const,
				      ivl_type_t decl_type = nullptr) const;
      NetExpr* elaborate_expr_struct_(Design *des, NetScope *scope,
				      const netstruct_t *struct_type,
				      bool need_const) const;
      NetExpr* elaborate_expr_default_(Design *des, NetScope *scope,
				       ivl_type_t type, PExpr *value,
				       bool need_const) const;
      NetExpr* elaborate_expr_array_(Design *des, NetScope *scope,
				     const netarray_t *array_type,
				     bool need_const, bool up) const;
      NetExpr* elaborate_expr_uarray_(Design *des, NetScope *scope,
				      const netuarray_t *uarray_type,
				      const netranges_t &dims,
				      unsigned int cur_dim,
				      bool need_const) const;

    private:
      std::vector<PExpr*>parms_;
      std::vector<perm_string>parm_names_; // non-empty → named member pattern
      std::vector<assignment_pattern_key_t>keys_; // non-empty → keyed pattern
      PExpr* replication_ = nullptr;       // non-null for '{N{...}} form
};

class PEConcat : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEConcat(const std::list<PExpr*>&p, PExpr*r =0);
      ~PEConcat() override;

      virtual void reloc_lexical_pos_bind(bool parameter_context) override;

      bool is_empty_concat() const { return parms_.empty() && repeat_ == 0; }

      // Read-only operand access for the streaming-concatenation
      // lowering (a multi-operand stream is parsed as a PEConcat).
      const std::vector<PExpr*>& stream_parms() const { return parms_; }
      bool has_repeat() const { return repeat_ != 0; }
      PExpr* repeat_expr() const { return repeat_; }
      void set_lvalue_pattern() { lvalue_pattern_ = true; }

      virtual void dump(std::ostream&) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

	// A surrounding string operator or cast converts an otherwise
	// self-determined all-literal concatenation to string (IEEE 1800
	// Table 6-9). Keep that context explicit instead of globally changing
	// the integral meaning of an all-literal concatenation.
      unsigned test_width_string_context(Design*des, NetScope*scope,
					 width_mode_t&mode);

      virtual NetNet* elaborate_lnet(Design*des, NetScope*scope,
                                     bool var_allowed_in_sv) const override;
      virtual NetNet* elaborate_bi_net(Design*des, NetScope*scope,
                                       bool var_allowed_in_sv,
                                       net_alias_operand_t*alias = nullptr) const override;
      virtual NetNet* elaborate_pass_net(Design*des, NetScope*scope,
                                        bool var_allowed_in_sv) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;
      virtual NetAssign_* elaborate_lval(Design*des,
					 NetScope*scope,
					 bool is_cassign,
					 bool is_force,
					 bool is_init = false,
					 bool read_only_ref = false) const override;
      virtual bool is_collapsible_net(Design*des, NetScope*scope,
                                      NetNet::PortType port_type) const override;
    private:
      unsigned test_width_(Design*des, NetScope*scope, width_mode_t&mode,
			   bool string_context);
      NetNet* elaborate_lnet_common_(Design*des, NetScope*scope,
				     bool bidirectional_flag,
				     bool var_allowed_in_sv,
				     bool pass_switch_flag = false,
                                     net_alias_operand_t*alias = nullptr) const;
    private:
      std::vector<PExpr*>parms_;
      std::valarray<width_mode_t>width_modes_;

      PExpr*repeat_;
      bool lvalue_pattern_ = false;
      NetScope*tested_scope_;
      unsigned repeat_count_;
      // Phase 63b: when a string concat has a runtime-variable
      // repeat count, test_width saves the elaborated runtime
      // expression here so the elaborate_expr stage can plumb it
      // through to NetEConcat::set_repeat_expr without re-eval.
      // mutable because elaborate_expr is a const member but needs
      // to take ownership.
      mutable NetExpr*runtime_repeat_ = nullptr;
      bool string_operand_error_reported_ = false;
      NetScope*string_operand_error_scope_ = nullptr;
};

/*
 * Event expressions are expressions that can be combined with the
 * event "or" operator. These include "posedge foo" and similar, and
 * also include named events. "edge" events are associated with an
 * expression, whereas named events simply have a name, which
 * represents an event variable.
 */
class PEEvent : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      enum edge_t {ANYEDGE, POSEDGE, NEGEDGE, EDGE, POSITIVE,
		   BLOCK_BEGIN, BLOCK_END};

	// Use this constructor to create events based on edges or levels.
	// The optional condition is the IEEE 1800 event-expression `iff'
	// guard. It is sampled only when the associated event occurs.
      PEEvent(edge_t t, PExpr*e, PExpr*condition = nullptr);

      ~PEEvent() override;

      edge_t type() const;
      PExpr* expr() const;
      PExpr* condition() const;

      virtual void dump(std::ostream&) const override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

	// An event expression is no value: one that reaches expression
	// elaboration (an argument of a function call, say) is an error.
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid, unsigned flags) const override;

    private:
      edge_t type_;
      PExpr *expr_;
      PExpr *condition_;
};

/* An event-expression list carried in an assertion argument slot. */
class PEEventList final : public PExpr {

    public:
      explicit PEEventList(std::vector<PEEvent*> events = {});
      ~PEEventList() override;

      const std::vector<PEEvent*>& events() const { return events_; }
      void append(PEEvent*event) { events_.push_back(event); }

      bool refs_name(perm_string name) const override;
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;
      void dump(std::ostream&) const override;
      unsigned test_width(Design*, NetScope*, width_mode_t&) override;
      NetExpr*elaborate_expr(Design*, NetScope*, unsigned, unsigned) const override;

    private:
      std::vector<PEEvent*> events_;
};

/* A checker always_ff input formal read whose event-control actual is not
   known until instance elaboration. Keep both the live reference and the
   Preponed-sampled form; elaboration selects the one required by 17.5. */
class PECheckerLiveSelect final : public PExpr {

    public:
      PECheckerLiveSelect(perm_string name, PExpr*live, PExpr*sampled);
      ~PECheckerLiveSelect() override;

      bool refs_name(perm_string name) const override;
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;
      void dump(std::ostream&) const override;
      unsigned test_width(Design*, NetScope*, width_mode_t&) override;
      NetExpr* elaborate_expr(Design*, NetScope*, ivl_type_t, unsigned) const override;
      NetExpr* elaborate_expr(Design*, NetScope*, unsigned, unsigned) const override;

    private:
      PExpr* selected_(NetScope*scope) const;
      perm_string name_;
      PExpr*live_;
      PExpr*sampled_;
};

/* Temporal syntax in an assertion actual or formal default. */
struct sva_property_t;
class PESvaActual final : public PExpr {
    public:
      enum syntax_t { SEQUENCE, PROPERTY };

      PESvaActual(syntax_t syntax, sva_property_t*payload, LexicalScope*scope);
      PESvaActual(const PESvaActual&source, sva_property_t*payload,
		  bool needs_formal_subst);
      ~PESvaActual() override;

      syntax_t syntax() const { return syntax_; }
      void as_property() { syntax_ = PROPERTY; }
      void mark_property_formal() { property_formal_ = true; }
      bool is_property_formal() const { return property_formal_; }
      const sva_property_t* payload() const { return payload_; }
      LexicalScope* scope() const { return scope_; }
      bool uses_local() const { return uses_local_; }
      const std::vector<perm_string>& local_names() const
	{ return local_names_; }
      void set_local_names(std::vector<perm_string> names)
	{ uses_local_ = !names.empty(); local_names_.swap(names); }
      bool needs_formal_subst() const { return needs_formal_subst_; }
      std::vector<struct sva_seq_step_t>* take_sequence();
      sva_property_t* take_property();

      bool refs_name(perm_string name) const override;
      void dump(std::ostream&) const override;
      unsigned test_width(Design*, NetScope*, width_mode_t&) override;
      NetExpr*elaborate_expr(Design*, NetScope*, unsigned, unsigned) const override;

    private:
      PESvaActual(const PESvaActual&) = delete;
      PESvaActual& operator=(const PESvaActual&) = delete;
      void diagnose_value(Design*) const;
      syntax_t syntax_;
      sva_property_t* payload_;
      LexicalScope* scope_;
      bool uses_local_ = false;
      bool property_formal_ = false;
	/* The names that made this actual a local reference: assertion
	   variables, sequence formals, or block-local objects. A formal of
	   the enclosing sequence is substituted at instantiation, so this
	   list lets the clone tell it apart from an unhoistable caller
	   local. */
      std::vector<perm_string> local_names_;
      bool needs_formal_subst_ = false;
      mutable bool diagnosed_ = false;
};

/*
 * This holds a floating point constant in the source.
 */
class PEFNumber : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEFNumber(verireal*vp, bool one_step = false);
      ~PEFNumber() override;

      const verireal& value() const;
      bool is_one_step() const;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;

      virtual void dump(std::ostream&) const override;

    private:
      verireal*value_;
      bool one_step_;
};

class PEIdent : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEIdent(perm_string, unsigned lexical_pos, bool no_implicit_sig=false);
      explicit PEIdent(PPackage*pkg, const pform_name_t&name, unsigned lexical_pos);
      explicit PEIdent(const pform_name_t&, unsigned lexical_pos);
      ~PEIdent() override;

	// Set on identifiers that came out of a CONCURRENT ASSERTION.
	// An unresolved name normally degrades to a compile-progress
	// warning so UVM-heavy code keeps building, but inside an
	// assertion that leaves a property which compiles, never
	// evaluates, and reports nothing -- the check silently does not
	// exist. Marked identifiers take the error branch instead.
      void set_strict_bind() { strict_bind_ = true; }
      bool strict_bind() const { return strict_bind_; }
      bool no_implicit_sig() const { return no_implicit_sig_; }
      void set_lookup_scope(NetScope*scope) { path_.lookup_scope = scope; }
      void set_sva_lookup_scope(LexicalScope*scope) { path_.sva_lookup_scope = scope; }

	// Set on COMPILER-GENERATED references that merely shadow a name
	// the user already wrote (the $ivl_clocking_hist_on bookkeeping
	// argument). If such a name fails to bind, the user's own
	// reference reports it; this one must stay silent rather than
	// duplicate the diagnostic.
      void set_quiet_bind() { quiet_bind_ = true; }
      bool quiet_bind() const { return quiet_bind_; }
      void set_modport_expression_access() { modport_expression_access_ = true; }
      bool modport_expression_access() const { return modport_expression_access_; }

      // Add another name to the string of hierarchy that is the
      // current identifier.
      void append_name(perm_string);

      // Add a select to the final component of the identifier. This is
      // used by recursive class-scoped carriers, which must retain their
      // specialization provenance while accepting ordinary l-value suffixes.
      void append_index(const index_component_t&);

      // Replace the msb expression of one index in the final component.
      // Used by elaboration-time rewrites that need a clone of a parsed
      // l-value to reference a snapshot temporary instead of re-evaluating
      // the original index expression.
      bool replace_last_index_msb(size_t pos, PExpr*expr);

      // Make a second reference to the same parsed path for a synthetic
      // receiver expression. The clone borrows specialization arguments;
      // the original identifier remains their owner.
      PEIdent* clone_for_reference() const;

      // Source scope of a name written in a clocking-block SVA declaration.
      void set_sva_clocking_scope(const Module::PClocking*scope)
      { sva_clocking_scope_ = scope; }
      const Module::PClocking* sva_clocking_scope() const
      { return sva_clocking_scope_; }
      const Module::PClocking* sva_clocking_input() const;

      virtual void dump(std::ostream&) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

	// Identifiers are allowed (with restrictions) is assign l-values.
      virtual NetNet* elaborate_lnet(Design*des, NetScope*scope, bool var_allowed_in_sv) const override;

      virtual NetNet* elaborate_bi_net(Design*des, NetScope*scope, bool var_allowed_in_sv, net_alias_operand_t*alias = nullptr) const override;
      virtual NetNet* elaborate_pass_net(Design*des, NetScope*scope, bool var_allowed_in_sv) const override;

	// Identifiers are also allowed as procedural assignment l-values.
      virtual NetAssign_* elaborate_lval(Design*des,
					 NetScope*scope,
					 bool is_cassign,
					 bool is_force,
					 bool is_init = false,
					 bool read_only_ref = false) const override;

	// Untimed procedural assignments can consume a run-time slice base.
	// A non-null result flag opts in and is set only for that slice shape.
      NetAssign_* elaborate_lval(Design*des, NetScope*scope,
				 bool is_cassign, bool is_force, bool is_init,
				 bool read_only_ref,
				 bool*runtime_indexed_slice) const;
      NetAssign_* elaborate_task_ref_lval(Design*, NetScope*,
					 bool read_only_ref) const;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;

	// Elaborate the PEIdent as a port to a module. This method
	// only applies to Ident expressions.
      NetNet* elaborate_subport(Design*des, NetScope*sc) const;

	// Elaborate the identifier allowing for unpacked arrays. This
	// method only applies to Ident expressions because only Ident
	// expressions can can be unpacked arrays.
      NetNet* elaborate_unpacked_net(Design*des, NetScope*sc,
				      ivl_type_t target_type = nullptr) const;

      virtual bool is_collapsible_net(Design*des, NetScope*scope,
                                      NetNet::PortType port_type) const override;

      const pform_scoped_name_t& path() const { return path_; }

      unsigned lexical_pos() const { return lexical_pos_; }

      // Non-null for a free name copied from a let body or default argument.
      // Substituted actual arguments keep their original lookup context.
      const NetScope*let_body_scope() const { return let_body_scope_; }
      void set_let_body_scope(const NetScope*scope) { let_body_scope_ = scope; }

      // Template operands do not refer to assertion locals at the use site.
      bool sva_let_free_name() const { return sva_let_free_name_; }
      void set_sva_let_free_name(bool value) { sva_let_free_name_ = value; }
      bool sva_local_ref() const { return sva_local_ref_; }
      void set_sva_local_ref(bool value) { sva_local_ref_ = value; }

	// Compiler-generated accesses to hidden properties that implement
	// a modport clocking declaration carry the declared clocking-block
	// name here. Source identifiers leave this nil.
      void set_clocking_access(perm_string name) { clocking_access_ = name; }
      perm_string clocking_access() const { return clocking_access_; }

      // Set on the clockvar l-value of a parsed synchronous drive. Other
      // procedural assignments to a clockvar are illegal (IEEE 1800-2017
      // 14.16), even though assignments to its associated signal are legal.
      void mark_clocking_drive_lval() { clocking_drive_lval_ = true; }
      bool is_clocking_drive_lval() const { return clocking_drive_lval_; }

      virtual void reloc_lexical_pos_bind(bool parameter_context) override;

      void allow_bind_parameter_reference() { bind_parameter_expr_ = true; }

      // I5 (Phase 62m): when path was parsed from `Class#(args)::var`,
      // these are the leading type arguments needed to identify the
      // parameterized-class specialization.  Without this, the
      // elaborator falls back to the unspecialized class, so static
      // property accesses target the base instead of the specialization.
      void set_leading_type_args(struct parmvalue_t*type_args)
            { leading_type_args_ = type_args; }
      const struct parmvalue_t* leading_type_args() const
            { return leading_type_args_; }
      void set_borrowed_leading_type_args(
            const struct parmvalue_t*type_args)
            { leading_type_args_ = const_cast<struct parmvalue_t*>(type_args);
              owns_leading_type_args_ = false; }
      struct parmvalue_t* take_leading_type_args()
            { struct parmvalue_t*tmp = leading_type_args_;
              leading_type_args_ = nullptr; return tmp; }
      void set_scoped_type_prefix(bool flag = true)
            { scoped_type_prefix_ = flag; }
      bool has_scoped_type_prefix() const
            { return scoped_type_prefix_; }
      // Keep the source binding until a cast, array index, or type actual
      // commits this otherwise ambiguous scoped expression to a type use.
      void set_scoped_type_binding(typedef_t*type, const PPackage*use_package)
            { scoped_type_binding_ = type; unit_type_use_package_ = use_package; }
      typedef_t* scoped_type_binding() const
            { return scoped_type_binding_; }
      void set_dotted_suffix(bool flag = true)
            { dotted_suffix_ = flag; }
      bool has_dotted_suffix() const
            { return dotted_suffix_; }

	// IEEE 1800-2017 6.23 `type()` operator support: resolve the type
	// of this identifier reference (including any indices, hierarchy
	// or member-selects) WITHOUT evaluating it -- index expressions
	// are only counted structurally, never computed. Returns 0 if the
	// identifier can't be resolved this way; the caller is responsible
	// for diagnosing that (no diagnostic is emitted here on failure,
	// so callers that tolerate a null result don't get double errors).
      ivl_type_t test_type_of_ident(Design*des, NetScope*scope) const;

      // Resolve a parsed Class::type as a type actual, never as a value's type.
      ivl_type_t resolve_scoped_type_actual(Design*des, NetScope*scope) const;

	// A string character select has integral byte type, but OpenTitan's
	// commercial-simulator DV sources use it directly in a string concat.
	// Distinguish that exact source shape from an arbitrary byte expression
	// without evaluating the index.
      bool is_string_byte_select(Design*des, NetScope*scope) const;

	// Constraint legality checks must inspect the expression after `let'
	// substitution as well as the surface call/reference. This accessor uses
	// the same cached expansion as width testing and elaboration.
      PExpr* constraint_let_substitution(Design*des, NetScope*scope) const
            { return let_substitution_(des, scope); }

    private:
      pform_scoped_name_t path_;
      unsigned lexical_pos_;
      const NetScope*let_body_scope_ = nullptr;
      bool sva_let_free_name_ = false;
      bool sva_local_ref_ = false;

	// M13: cached let-expansion for a bare let reference.
      mutable PExpr*let_subst_ = nullptr;
      mutable bool let_subst_tried_ = false;
      PExpr* let_substitution_(Design*des, NetScope*scope) const;
      bool no_implicit_sig_;
      struct parmvalue_t* leading_type_args_ = 0;
      bool owns_leading_type_args_ = true;
      bool scoped_type_prefix_ = false;
      typedef_t*scoped_type_binding_ = nullptr;
      const PPackage*unit_type_use_package_ = nullptr;
      mutable bool unit_type_use_reported_ = false;
      bool dotted_suffix_ = false;
      perm_string clocking_access_;
      const Module::PClocking*sva_clocking_scope_ = nullptr;
      bool clocking_drive_lval_ = false;
      bool modport_expression_access_ = false;
      mutable bool bare_generic_scope_error_reported_ = false;
      mutable bool scoped_lvalue_error_reported_ = false;
      mutable bool package_unit_qualifier_reported_ = false;

    private:
      bool sva_clocking_input_path(pform_name_t&path) const;

	// Common functions to calculate parts of part/bit
	// selects. These methods return true if the expressions
	// elaborate/calculate, or false if there is some sort of
	// source error.

      bool calculate_bits_(Design*, NetScope*, long&msb, bool&defined) const;

	// The calculate_parts_ method calculates the range
	// expressions of a part select for the current object. The
	// part select expressions are elaborated and evaluated, and
	// the values written to the msb/lsb arguments. If there are
	// invalid bits (xz) in either expression, then the defined
	// flag is set to *false*.
      void calculate_parts_(Design*, NetScope*, long&msb, long&lsb, bool&defined) const;
      NetExpr* calculate_up_do_base_(Design*, NetScope*, bool need_const) const;

      bool calculate_up_do_width_(Design*, NetScope*, unsigned long&wid) const;

	// Evaluate the prefix indices. All but the final index in a
	// chain of indices must be a single value and must evaluate
	// to constants at compile time. For example:
	//    [x]          - OK
	//    [1][2][x]    - OK
	//    [1][x:y]     - OK
	//    [2:0][x]     - BAD
	//    [y][x]       - BAD
	// Leave the last index for special handling.
      bool calculate_packed_indices_(Design*des, NetScope*scope, const NetNet*net,
				     std::list<long>&prefix_indices) const;

	// True when this select needs the general computed packed base
	// (a run-time index in a NON-final dimension, which the constant
	// prefix path above cannot express). False for every shape that
	// path already handles, so it stays in charge of those.
      bool packed_base_needs_expr_(Design*des, NetScope*scope,
				   const NetNet*net,
				   const std::list<index_component_t>&indices) const;

    private:

      void report_mixed_assignment_conflict_(const char*category) const;

      NetAssign_* elaborate_lval_(Design*, NetScope*, bool is_cassign,
				  bool is_force, bool is_init,
				  bool read_only_ref, bool*runtime_indexed_slice,
				  bool task_ref) const;
      NetAssign_ *elaborate_lval_array_(Design *des, NetScope *scope,
					bool is_force, NetNet *reg,
					bool*runtime_indexed_slice) const;
      NetAssign_ *elaborate_lval_var_(Design *des, NetScope *scope,
				      bool is_force, bool is_cassign,
				      NetNet *reg, ivl_type_t data_type,
				      pform_name_t tail_path,
				      const std::list<index_component_t>&base_index,
				      bool is_init, bool read_only_ref,
				      bool*runtime_indexed_slice, bool task_ref) const;
      NetAssign_*elaborate_lval_net_word_(Design*, NetScope*, NetNet*,
					  bool need_const_idx, bool is_force) const;
            bool elaborate_lval_net_bit_(Design*, NetScope*, NetAssign_*,
					   bool need_const_idx, bool is_force,
					   bool defer_mixed_check = false) const;
      bool elaborate_lval_net_part_(Design*, NetScope*, NetAssign_*,
					    bool is_force,
					    bool defer_mixed_check = false) const;
      bool elaborate_lval_net_idx_(Design*, NetScope*, NetAssign_*,
                                   index_component_t::ctype_t,
					   bool need_const_idx, bool is_force,
					   bool defer_mixed_check = false) const;
      NetAssign_*elaborate_lval_net_class_member_(Design*, NetScope*,
						   ivl_type_t root_type,
						   NetNet*,
						   pform_name_t,
						   const std::list<index_component_t>&base_index,
						   bool need_const_idx,
						   bool is_cassign,
						   bool is_init,
						   bool read_only_ref,
						   bool task_ref,
						   bool*runtime_indexed_slice = nullptr) const;
      bool elaborate_lval_net_packed_member_(Design*, NetScope*,
					     NetAssign_*,
					     pform_name_t member_path, bool is_force) const;
      NetAssign_* elaborate_lval_darray_bit_(Design*, NetScope*,
				     NetAssign_*, bool is_force,
				     bool task_ref = false) const;
      bool elaborate_lval_darray_part_(Design*, NetScope*,
				       NetAssign_*, bool is_force) const;

    private:
      NetExpr* elaborate_expr_(Design *des, NetScope *scope,
			      unsigned expr_wid, unsigned flags) const;

      NetExpr*elaborate_expr_param_or_specparam_(Design*des,
						 NetScope*scope,
						 const NetExpr*par,
						 NetScope*found_in,
						 ivl_type_t par_type,
						 unsigned expr_wid,
						 unsigned flags) const;
      NetExpr*elaborate_expr_param_(Design*des,
				    NetScope*scope,
				    const NetExpr*par,
				    const NetScope*found_in,
				    ivl_type_t par_type,
				    unsigned expr_wid,
                                    unsigned flags) const;
      NetExpr*elaborate_expr_param_bit_(Design*des,
					NetScope*scope,
					const NetExpr*par,
					const NetScope*found_in,
					ivl_type_t par_type,
                                        bool need_const) const;
	// General select on a multi-dimensional packed parameter, or any
	// select with more than one index component. Computes ONE
	// canonical flattened offset plus the addressed slice width, for
	// any mix of constant and variable indices.
      NetExpr*elaborate_expr_param_select_multi_(Design*des,
						 NetScope*scope,
						 const NetExpr*par,
						 const NetScope*found_in,
						 ivl_type_t par_type,
						 bool need_const) const;
	// Any select on an unpacked ARRAY parameter (elements are stored
	// as individual "name[i]" parameters under their declared
	// indices): resolve the element, then apply remaining indices.
      NetExpr*elaborate_expr_param_array_(Design*des,
					  NetScope*scope,
					  const NetExpr*par,
					  const NetScope*found_in,
					  ivl_type_t par_type,
					  bool need_const) const;
	// Materialize a whole, partially indexed, or sliced unpacked array
	// parameter as a typed array value. Source and target dimensions may
	// have different index bounds/directions; assignment is left-to-left.
      NetExpr*elaborate_expr_param_array_value_(Design*des,
						NetScope*scope,
						const NetScope*found_in,
						perm_string name,
						ivl_type_t par_type,
						ivl_type_t target_type,
						bool need_const) const;
	// Select packed-struct members after resolving a scalar parameter or
	// an element of an unpacked array parameter (P[i].member).
      NetExpr*elaborate_expr_param_member_(Design*des,
					   NetScope*scope,
					   const symbol_search_results&sr,
					   unsigned flags) const;
      NetExpr*elaborate_expr_param_part_(Design*des,
					 NetScope*scope,
					 const NetExpr*par,
					 const NetScope*found_in,
					 ivl_type_t par_type,
				         unsigned expr_wid) const;
      NetExpr*elaborate_expr_param_idx_up_(Design*des,
					   NetScope*scope,
					   const NetExpr*par,
					   const NetScope*found_in,
					   ivl_type_t par_type,
                                           bool need_const) const;
      NetExpr*elaborate_expr_param_idx_do_(Design*des,
					   NetScope*scope,
					   const NetExpr*par,
					   const NetScope*found_in,
					   ivl_type_t par_type,
                                           bool need_const) const;
      NetExpr*elaborate_expr_net(Design*des,
				 NetScope*scope,
				 NetNet*net,
				 NetScope*found,
				 unsigned expr_wid,
				 unsigned flags) const;
      NetExpr*elaborate_expr_net_word_(Design*des,
				       NetScope*scope,
				       NetNet*net,
				       NetScope*found,
				       unsigned expr_wid,
				       unsigned flags) const;
      NetExpr*elaborate_expr_net_part_(Design*des,
				       NetScope*scope,
				       NetESignal*net,
				       NetScope*found,
				       unsigned expr_wid,
				       unsigned flags) const;
      NetExpr*elaborate_expr_net_idx_up_(Design*des,
				         NetScope*scope,
				         NetESignal*net,
				         NetScope*found,
                                         bool need_const) const;
      NetExpr*elaborate_expr_net_idx_do_(Design*des,
				         NetScope*scope,
				         NetESignal*net,
				         NetScope*found,
                                         bool need_const) const;
      NetExpr*elaborate_expr_net_bit_(Design*des,
				      NetScope*scope,
				      NetESignal*net,
				      NetScope*found,
                                      bool need_const) const;
      NetExpr*elaborate_expr_net_bit_last_(Design*des,
					   NetScope*scope,
					   NetESignal*net,
					   NetScope*found,
					   bool need_const) const;

      NetExpr *elaborate_expr_class_field_(Design*des, NetScope*scope,
					   const symbol_search_results &sr,
					   unsigned expr_wid,
					   unsigned flags) const;

      unsigned test_width_parameter_(const NetExpr *par, width_mode_t&mode);

      ivl_type_t resolve_type_(Design *des, const symbol_search_results &sr,
			       unsigned int &index_depth,
			       ivl_type_t *final_index_type = nullptr) const;

    private:
      bool strict_bind_ = false;
      bool quiet_bind_ = false;
      bool bind_parameter_expr_ = false;

      NetNet* elaborate_lnet_common_(Design*des, NetScope*scope,
				     bool bidirectional_flag,
				     bool var_allowed_in_sv,
				     bool pass_switch_flag = false,
				     net_alias_operand_t*alias = nullptr) const;


      bool eval_part_select_(Design*des, NetScope*scope, const NetNet*sig,
			     long&midx, long&lidx) const;
};

void push_modport_expression_context(const pform_name_t&root, unsigned lexical_pos);
void pop_modport_expression_context();
const pform_name_t* modport_expression_context();
unsigned modport_expression_context_lexical_pos();

class PEMemberAccess : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEMemberAccess(PExpr*base, perm_string member_name);
      ~PEMemberAccess() override;

      PExpr* base() const { return base_; }
      PExpr* take_base()
            { PExpr*tmp = base_; base_ = nullptr; return tmp; }
      perm_string member_name() const { return member_name_; }

      virtual void dump(std::ostream&) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid,
				     unsigned flags) const override;

    private:
      PExpr*base_;
      perm_string member_name_;
};

/* IEEE 1800-2017 11.5 permits a bit or part select on a packed expression,
 * not only on a named variable. This carrier represents bases that cannot be
 * folded into a hierarchy_identifier. The parser initially uses it for
 * concatenations such as `{a,b}[9:6]`. */
class PEPostSelect : public PExpr {

    public:
      PEPostSelect(PExpr*base, const index_component_t&index);
      ~PEPostSelect() override;

      PExpr* base() const { return base_; }
      const index_component_t& index() const { return index_; }

      void dump(std::ostream&) const override;
      void declare_implicit_nets(LexicalScope*scope,
                                 NetNet::Type type) override;
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;
      void reloc_lexical_pos_bind(bool parameter_context) override;

      unsigned test_width(Design*des, NetScope*scope,
                          width_mode_t&mode) override;
      NetExpr*elaborate_expr(Design*des, NetScope*scope,
                             unsigned expr_wid,
                             unsigned flags) const override;

    private:
      PExpr*base_;
      index_component_t index_;
      long constant_base_ = 0;
};

class PENewArray : public PExpr {

    public:
      explicit PENewArray (PExpr*s, PExpr*i);
      ~PENewArray() override;

      virtual void dump(std::ostream&) const override;
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;

    private:
      PExpr*size_;
      PExpr*init_;
};

class PENewClass : public PExpr {

    public:
	// New without (or with default) constructor
      explicit PENewClass ();
	// New with constructor arguments
      explicit PENewClass (const std::list<named_pexpr_t> &p,
			   data_type_t *class_type = nullptr);

      ~PENewClass() override;

      virtual void dump(std::ostream&) const override;
	// Class objects don't have a useful width, but the expression
	// is IVL_VT_CLASS.
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
	// Note that class (new) expressions only appear in context
	// that uses this form of the elaborate_expr method. In fact,
	// the type argument is going to be a netclass_t object.
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;

    private:
      NetExpr* elaborate_expr_constructor_(Design*des, NetScope*scope,
					   const netclass_t*ctype,
					   NetExpr*obj, unsigned flags) const;

    private:
      std::vector<named_pexpr_t> parms_;
      data_type_t *class_type_;
};

class PENewCopy : public PExpr {
    public:
      explicit PENewCopy(PExpr*src);
      ~PENewCopy() override;

      virtual void dump(std::ostream&) const override;
	// Class objects don't have a useful width, but the expression
	// is IVL_VT_CLASS.
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
	// Note that class (new) expressions only appear in context
	// that uses this form of the elaborate_expr method. In fact,
	// the type argument is going to be a netclass_t object.
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;

    private:
      PExpr*src_;
};

class PENull : public PExpr {
    public:
      bool refs_name(perm_string name) const override;
      explicit PENull();
      ~PENull() override;

      virtual void dump(std::ostream&) const override;
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;
};

/*
 * Placeholder used only in unpacked-dimension declarations to preserve
 * associative-array index types through parsing.
 */
class PEAssocType : public PExpr {
    public:
      explicit PEAssocType(data_type_t*index_type);
      explicit PEAssocType(data_type_t*index_type, bool wildcard_index);
      ~PEAssocType() override;

      inline data_type_t* index_type() { return index_type_.get(); }
      inline const data_type_t* index_type() const { return index_type_.get(); }
      bool wildcard_index() const { return wildcard_index_; }

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;

    private:
      std::unique_ptr<data_type_t> index_type_;
      bool wildcard_index_;
};

class PENumber : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PENumber(verinum*vp);
      ~PENumber() override;

      const verinum& value() const;

      virtual void dump(std::ostream&) const override;
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr  *elaborate_expr(Design*des, NetScope*scope,
				       ivl_type_t type, unsigned flags) const override;
      virtual NetEConst*elaborate_expr(Design*des, NetScope*,
				       unsigned expr_wid, unsigned) const override;
      virtual NetAssign_* elaborate_lval(Design*des,
					 NetScope*scope,
					 bool is_cassign,
					 bool is_force,
					 bool is_init = false,
					 bool read_only_ref = false) const override;

    private:
      verinum*const value_;
};

/*
 * IEEE 1800-2017 6.20.2.1: `$' is a symbolic unbounded parameter
 * value, not a large number or an unknown bit vector.  Keep it distinct
 * in the parse form so ordinary expression contexts can reject it and
 * $isunbounded() can query it without evaluating a fabricated value.
 */
class PEUnbounded : public PExpr {

    public:
      PEUnbounded();
      ~PEUnbounded() override;

      void dump(std::ostream&) const override;
      unsigned test_width(Design*des, NetScope*scope,
                          width_mode_t&mode) override;

      NetExpr*elaborate_expr(Design*des, NetScope*scope,
                             ivl_type_t type, unsigned flags) const override;
      NetEConst*elaborate_expr(Design*des, NetScope*scope,
                               unsigned expr_wid,
                               unsigned flags) const override;
};

/*
 * This represents a string constant in an expression.
 *
 * The s parameter to the PEString constructor is a C string that this
 * class instance will take for its own. The caller should not delete
 * the string, the destructor will do it.
 */
class PEString : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEString(char*s);
      ~PEString() override;

      const std::string& value() const;
      const verinum& parsed_value() const;
      virtual void dump(std::ostream&) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				      ivl_type_t type, unsigned flags) const override;

      virtual NetEConst*elaborate_expr(Design*des, NetScope*,
				       unsigned expr_wid, unsigned) const override;

      NetExpr* elaborate_expr_uarray_(Design*des, NetScope*scope,
				      const netuarray_t*uarray_type,
				      const netranges_t&dims,
				      unsigned cur_dim) const;

    private:
      std::string text_;
      unsigned text_width_;
      bool text_width_valid_;
      mutable verinum parsed_value_cache_;
      mutable bool parsed_value_valid_;
};

class PETypename : public PExpr {
    public:
      explicit PETypename(data_type_t*data_type);
      ~PETypename() override;

      virtual void dump(std::ostream&) const override;
	      virtual unsigned test_width(Design*des, NetScope*scope,
					  width_mode_t&mode) override;
	      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
					     ivl_type_t type, unsigned flags) const override;
	      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
					     unsigned expr_wid, unsigned flags) const override;

	      inline data_type_t* get_type() const { return data_type_; }

    private:
      data_type_t*data_type_;
};

class PEUnary : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEUnary(char op, PExpr*ex);
      ~PEUnary() override;

      virtual void dump(std::ostream&out) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual void reloc_lexical_pos_bind(bool parameter_context) override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;

    public:
      inline char get_op() const { return op_; }
      inline PExpr*get_expr() const { return expr_; }
      void mark_concurrent_assertion_expr() { concurrent_assertion_expr_ = true; }
      bool concurrent_assertion_expr() const { return concurrent_assertion_expr_; }

    private:
      NetExpr* elaborate_expr_bits_(NetExpr*operand, unsigned expr_wid) const;

    private:
      char op_;
      PExpr*expr_;
      bool concurrent_assertion_expr_ = false;
};

class PEBinary : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      explicit PEBinary(char op, PExpr*l, PExpr*r);
      ~PEBinary() override;

      virtual void dump(std::ostream&out) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual void reloc_lexical_pos_bind(bool parameter_context) override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     unsigned expr_wid,
                                     unsigned flags) const override;

      inline char   get_op()    const { return op_; }
      void mark_constraint_implication() { constraint_implication_ = true; }
      bool is_constraint_implication() const { return constraint_implication_; }
      void mark_parenthesized() { parenthesized_ = true; }
      bool is_parenthesized() const { return parenthesized_; }
      inline PExpr* get_left()  const { return left_; }
      inline PExpr* get_right() const { return right_; }

    protected:
      char op_;
      PExpr*left_;
      PExpr*right_;
      bool constraint_implication_ = false;
      bool parenthesized_ = false;

      NetExpr*elaborate_expr_base_(Design*, NetExpr*lp, NetExpr*rp,
				   unsigned expr_wid) const;
      NetExpr*elaborate_eval_expr_base_(Design*, NetExpr*lp, NetExpr*rp,
					unsigned expr_wid) const;

      NetExpr*elaborate_expr_base_bits_(Design*, NetExpr*lp, NetExpr*rp,
                                        unsigned expr_wid) const;
      NetExpr*elaborate_expr_base_div_(Design*, NetExpr*lp, NetExpr*rp,
				       unsigned expr_wid) const;
      NetExpr*elaborate_expr_base_mult_(Design*, NetExpr*lp, NetExpr*rp,
					unsigned expr_wid) const;
      NetExpr*elaborate_expr_base_add_(Design*, NetExpr*lp, NetExpr*rp,
				       unsigned expr_wid) const;

};

/* IEEE 1800-2017 11.3.6 permits a parenthesized blocking assignment
 * wherever an expression is allowed. The expression both updates its
 * l-value and yields the assigned value. */
class PEAssignExpr : public PEBinary {

    public:
      explicit PEAssignExpr(char op, PExpr*l, PExpr*r);

      unsigned test_width(Design*des, NetScope*scope,
                          width_mode_t&mode) override;

      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              unsigned expr_wid,
                              unsigned flags) const override;
};

/*
 * Here are a few specialized classes for handling specific binary
 * operators.
 */
class PEBComp  : public PEBinary {

    public:
      explicit PEBComp(char op, PExpr*l, PExpr*r);
      ~PEBComp() override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      NetExpr* elaborate_expr(Design*des, NetScope*scope,
			      unsigned expr_wid, unsigned flags) const override;

    private:
      unsigned l_width_;
      unsigned r_width_;
};

/*
 * This derived class is for handling logical expressions: && and ||.
*/
class PEBLogic  : public PEBinary {

    public:
      explicit PEBLogic(char op, PExpr*l, PExpr*r);
      ~PEBLogic() override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      NetExpr* elaborate_expr(Design*des, NetScope*scope,
			      unsigned expr_wid, unsigned flags) const override;
};

/*
 * A couple of the binary operands have a special sub-expression rule
 * where the expression width is carried entirely by the left
 * expression, and the right operand is self-determined.
 */
class PEBLeftWidth  : public PEBinary {

    public:
      explicit PEBLeftWidth(char op, PExpr*l, PExpr*r);
      ~PEBLeftWidth() override =0;

      virtual NetExpr*elaborate_expr_leaf(Design*des, NetExpr*lp, NetExpr*rp,
					  unsigned expr_wid) const =0;

    protected:
      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid,
                                     unsigned flags) const override;
};

class PEBPower  : public PEBLeftWidth {

    public:
      explicit PEBPower(char op, PExpr*l, PExpr*r);
      ~PEBPower() override;

      NetExpr*elaborate_expr_leaf(Design*des, NetExpr*lp, NetExpr*rp,
				  unsigned expr_wid) const override;
};

class PEBShift  : public PEBLeftWidth {

    public:
      explicit PEBShift(char op, PExpr*l, PExpr*r);
      ~PEBShift() override;

      NetExpr*elaborate_expr_leaf(Design*des, NetExpr*lp, NetExpr*rp,
				  unsigned expr_wid) const override;
};

/*
 * This class supports the ternary (?:) operator. The operator takes
 * three expressions, the test, the true result and the false result.
 */
class PETernary : public PExpr {

    public:
      bool refs_name(perm_string name) const override;
      PETernary(PExpr*e, PExpr*t, PExpr*f, bool owns_predicate = false);
      ~PETernary() override;

      inline PExpr* get_cond()  const { return expr_; }
      inline PExpr* get_true()  const { return tru_; }
      inline PExpr* get_false() const { return fal_; }

      virtual void dump(std::ostream&out) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual void reloc_lexical_pos_bind(bool parameter_context) override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
		                     unsigned expr_wid,
                                     unsigned flags) const override;

	// Type-context form. Without this the base class falls back to
	// the width form with a width of 1, which strands any operand
	// that needs a TYPE rather than a width -- an assignment pattern
	// in particular.
      virtual NetExpr*elaborate_expr(Design*des, NetScope*,
				     ivl_type_t type,
				     unsigned flags) const override;

    private:
      NetScope* consequent_scope_(Design*des, NetScope*scope) const;
      NetExpr* elaborate_predicate_(Design*des, NetScope*scope,
				    unsigned flags) const;
      NetExpr* elab_and_eval_alternative_(Design*des, NetScope*scope,
					  PExpr*expr, unsigned expr_wid,
                                          unsigned flags, bool short_cct) const;

    private:
      PExpr*expr_;
      PExpr*tru_;
      PExpr*fal_;
      bool owns_predicate_;
};

/*
 * This class represents a parsed call to a function, including calls
 * to system functions. The parameters in the parms list are the
 * expressions that are passed as input to the ports of the function.
 */
class PECallFunction : public PExpr {
      friend class PCallTask;

    public:
      bool refs_name(perm_string name) const override;
      explicit PECallFunction(const pform_name_t &n, const std::vector<named_pexpr_t> &parms);
	// Call function defined in package.
      explicit PECallFunction(PPackage *pkg, const pform_name_t &n, const std::list<named_pexpr_t> &parms);

	// Used to convert a user function called as a task
      explicit PECallFunction(PPackage *pkg, const pform_name_t &n, const std::vector<named_pexpr_t> &parms);

	// Call of system function (name is not hierarchical)
      explicit PECallFunction(perm_string n, const std::vector<named_pexpr_t> &parms);
      explicit PECallFunction(perm_string n);

	// Method call on an arbitrary receiver expression, e.g.
	// f().method(args) or C#(T)::get().method(args). The receiver is
	// elaborated first and the method is dispatched against the exact
	// type of the receiver result (IEEE 1800-2017 8.10, 6.19.5).
      explicit PECallFunction(PExpr*receiver, perm_string method_name,
			      const std::list<named_pexpr_t> &parms);

	// std::list versions. Should be removed!
      explicit PECallFunction(const pform_name_t &n, const std::list<named_pexpr_t> &parms);
      explicit PECallFunction(perm_string n, const std::list<named_pexpr_t> &parms);

      ~PECallFunction() override;

      void set_leading_type_args(struct parmvalue_t*type_args)
            { leading_type_args_ = type_args; }
      void set_lexical_pos(unsigned lexical_pos)
            { lexical_pos_ = lexical_pos; }
	// Rebind a queue index `$' placeholder (parse.y) to `<base>.size',
	// either by hierarchical path or as a method of a receiver.
      void set_path_name(const pform_name_t&name)
            { path_.name = name; }
      void set_path_package(PPackage*pkg)
            { path_.package = pkg; }
      void set_lookup_scope(NetScope*scope) { path_.lookup_scope = scope; }
      void set_sva_lookup_scope(LexicalScope*scope) { path_.sva_lookup_scope = scope; }
      void set_receiver_method(PExpr*receiver, perm_string method)
            { receiver_ = receiver;
              path_.name.clear();
              path_.name.push_back(name_component_t(method)); }
      void set_queue_last_selector(const PExpr*selector)
            { queue_last_selector_ = selector; }
      void mark_queue_dollar() { queue_dollar_ = true; }
      bool is_queue_dollar() const { return queue_dollar_; }
      void capture_queue_dollar(bool flag) { capture_queue_dollar_ = flag; }
      bool capture_queue_dollar() const { return capture_queue_dollar_; }
      unsigned lexical_pos() const { return lexical_pos_; }
      const NetScope*let_body_scope() const { return let_body_scope_; }
      void set_let_body_scope(const NetScope*scope) { let_body_scope_ = scope; }
      const struct parmvalue_t* leading_type_args() const
            { return leading_type_args_; }
      void set_borrowed_leading_type_args(
            const struct parmvalue_t*type_args)
            { leading_type_args_ = const_cast<struct parmvalue_t*>(type_args);
              owns_leading_type_args_ = false; }
      void set_scoped_type_prefix(bool flag = true)
            { scoped_type_prefix_ = flag; }
      bool has_scoped_type_prefix() const
            { return scoped_type_prefix_; }

	// Constraint legality checks operate on the semantic `let' body. Keep
	// expansion ownership and caching private while exposing the result.
      PExpr* constraint_let_substitution(Design*des, NetScope*scope) const
            { return let_substitution_(des, scope); }

      const pform_scoped_name_t& path() const { return path_; }
      const std::vector<named_pexpr_t>& get_parms() const { return parms_; }
      // The parser and SVA cloner transfer their fresh temporal arguments.
      // Other arguments in a call can be borrowed.
      void own_sva_actuals();
      PExpr* receiver_expr() const { return receiver_; }
      virtual void dump(std::ostream &) const override;

      virtual void declare_implicit_nets(LexicalScope*scope, NetNet::Type type) override;

      virtual bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;

      virtual void reloc_lexical_pos_bind(bool parameter_context) override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid, unsigned flags) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

    public:
      void set_with_constraints(std::vector<PExpr*> c)
            { with_constraints_ = std::move(c); }
      const std::vector<PExpr*>& with_constraints() const
            { return with_constraints_; }
	// IEEE 1800-2017 18.7: `with (identifier_list)' makes exactly
	// these unqualified names resolve in the randomized object's scope;
	// other unqualified names retain caller-scope lookup.
      void set_randomize_with_identifiers(std::vector<perm_string> names)
	    { randomize_with_identifier_list_present_ = true;
	      randomize_with_identifiers_ = std::move(names); }
      const std::vector<perm_string>& randomize_with_identifiers() const
	    { return randomize_with_identifiers_; }
      bool has_randomize_with_identifier_list() const
	    { return randomize_with_identifier_list_present_; }

	// M9-SV: procedural sampled value functions (IEEE 1800-2017
	// 16.9.3). $past/$rose/$fell/$stable/$changed are not ordinary
	// system functions -- their value depends on a clocking event,
	// not just on their arguments. When the parser binds one of
	// these calls to a clock it synthesizes the sample and history
	// registers and leaves here the expression that reads them;
	// test_width and elaborate_expr then use that in place of the
	// call, the same way a `let' expansion substitutes.
      void set_sampled_subst(PExpr*e) { sampled_subst_ = e; }
      PExpr* sampled_subst() const { return sampled_subst_; }
      void mark_concurrent_assertion_expr() { concurrent_assertion_expr_ = true; }
      bool concurrent_assertion_expr() const { return concurrent_assertion_expr_; }
      void set_sampled_default_clock() { sampled_default_clock_ = true; }
      bool sampled_default_clock() const { return sampled_default_clock_; }
      void set_sampled_explicit_clock() { sampled_explicit_clock_ = true; }
      bool sampled_explicit_clock() const { return sampled_explicit_clock_; }
      void set_sampled_global_clock(bool flag = true)
            { sampled_global_clock_ = flag; }
      bool sampled_global_clock() const { return sampled_global_clock_; }
      void set_sampled_explicit_events(PEEventList*events)
            { sampled_explicit_events_ = events; }
      PEEventList*sampled_explicit_events() const
            { return sampled_explicit_events_; }
      void set_sampled_assertion_bound(bool flag = true)
            { sampled_assertion_bound_ = flag; }
      bool sampled_assertion_bound() const
            { return sampled_assertion_bound_; }

    private:
      const PExpr*queue_last_selector_ = nullptr;
      bool use_positional_ref_queue_receiver_() const;
      bool queue_dollar_ = false;
      bool capture_queue_dollar_ = false;
      PExpr*sampled_subst_ = nullptr;
      bool concurrent_assertion_expr_ = false;
      bool sampled_default_clock_ = false;
      bool sampled_explicit_clock_ = false;
      bool sampled_global_clock_ = false;
      PEEventList*sampled_explicit_events_ = nullptr;
      bool sampled_assertion_bound_ = false;
      pform_scoped_name_t path_;
      std::vector<named_pexpr_t> parms_;
      std::unique_ptr<std::vector<std::unique_ptr<PESvaActual>>> sva_actuals_;
      std::vector<PExpr*> with_constraints_;
      bool randomize_with_identifier_list_present_ = false;
      std::vector<perm_string> randomize_with_identifiers_;

	// M13: cached let-expansion (IEEE 1800-2017 11.13). When the
	// call name resolves to a let in scope, the substituted body is
	// built once and test_width/elaborate_expr delegate to it.
      mutable PExpr*let_subst_ = nullptr;
      mutable bool let_subst_tried_ = false;
      unsigned lexical_pos_ = UINT_MAX;
      const NetScope*let_body_scope_ = nullptr;
      PExpr* let_substitution_(Design*des, NetScope*scope) const;
      struct parmvalue_t*leading_type_args_ = 0;
      bool owns_leading_type_args_ = true;
      bool scoped_type_prefix_ = false;
      mutable bool bare_generic_scope_error_reported_ = false;
      mutable bool package_unit_call_reported_ = false;
      // Non-null for method calls on arbitrary receiver expressions.
      // In that case path_ holds only the method name.
      PExpr*receiver_ = nullptr;
        // For system functions.
      bool is_overridden_;

      bool check_call_matches_definition_(Design*des, NetScope*dscope) const;

      bool check_string_method_arity_(Design*des,
				      perm_string method_name) const;


      NetExpr* cast_to_width_(NetExpr*expr, unsigned wid) const;

      NetExpr* elaborate_expr_(Design *des, NetScope *scope,
			       unsigned flags) const;

      NetExpr* elaborate_expr_method_(Design*des, NetScope*scope,
				      symbol_search_results&search_results)
				      const;
      NetExpr* elaborate_expr_method_par_(Design*des, NetScope*scope,
					  const symbol_search_results&search_results)
					  const;

	// Shared dispatch of a method call against an elaborated receiver
	// expression and its exact result type. Used both by the
	// search-result driven path and by receiver-based calls.
      NetExpr* elaborate_method_dispatch_(Design*des, NetScope*scope,
					  NetExpr*sub_expr,
					  ivl_type_t target_type,
					  bool target_indexed,
					  perm_string method_name,
					  const pform_name_t&use_path,
					  bool explicit_super) const;
      NetExpr* elaborate_receiver_method_(Design*des, NetScope*scope,
					  unsigned flags) const;

      NetExpr* elaborate_sfunc_(Design*des, NetScope*scope,
                                unsigned expr_wid,
                                unsigned flags) const;
      NetExpr* elaborate_access_func_(Design*des, NetScope*scope, ivl_nature_t)
                                      const;
      unsigned test_width_sfunc_(Design*des, NetScope*scope,
			         width_mode_t&mode);
      unsigned test_width_method_(Design*des, NetScope*scope,
				  const symbol_search_results&search_results,
				  width_mode_t&mode);

      NetExpr*elaborate_base_(Design*des, NetScope*scope, NetScope*dscope,
			      unsigned flags,
			      const netclass_t*interface_type = nullptr) const;

      unsigned elaborate_arguments_(Design*des, NetScope*scope,
                                    const NetFuncDef*def, bool need_const,
                                    std::vector<NetExpr*>&parms,
                                    unsigned parm_off,
                                    const std::vector<pform_tf_port_t>*prototype_ports = nullptr) const;
};

/*
 * Support the SystemVerilog cast to size.
 */
class PECastSize  : public PExpr {

    public:
      explicit PECastSize(PExpr*size, PExpr*base);
      ~PECastSize() override;

      void dump(std::ostream &out) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid,
                                     unsigned flags) const override;

      virtual bool has_aa_term(Design *des, NetScope *scope, bool event_context = false) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      PExpr* cast_size() const { return size_; }
      PExpr* cast_base() const { return base_; }

    private:
      PExpr* size_;
      PExpr* base_;
};

/*
 * Support the SystemVerilog cast to a different type.
 */
class PECastType  : public PExpr {

    public:
      explicit PECastType(data_type_t*target, PExpr*base,
			  bool truncate_real_to_integral = false);
      ~PECastType() override;

      void dump(std::ostream &out) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     ivl_type_t type, unsigned flags) const override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid, unsigned flags) const override;

      virtual bool has_aa_term(Design *des, NetScope *scope, bool event_context = false) const override;

      virtual unsigned test_width(Design*des, NetScope*scope,
				  width_mode_t&mode) override;

      // Streaming-concatenation support: resolve and expose the cast
      // target type, and the base expression, so a stream operand of
      // the form queue_type'(...) can be classified and elaborated.
      ivl_type_t resolve_target_type(Design*des, NetScope*scope) const;
      data_type_t* cast_target() const { return target_; }
      PExpr* cast_base() const { return base_; }
      bool tolerance_range() const { return tolerance_range_; }
      void set_tolerance_range() { tolerance_range_ = true; }
      bool truncate_real_to_integral() const
            { return truncate_real_to_integral_; }
      void set_property_formal_actual()
      {
	    property_formal_actual_ = true;
	    property_formal_actual_error_reported_.reset(new bool(false));
      }
      void copy_property_formal_actual(const PECastType& source)
      {
	    property_formal_actual_ = source.property_formal_actual_;
	    property_formal_actual_error_reported_ =
		  source.property_formal_actual_error_reported_;
      }
      bool report_property_formal_actual_error() const
      {
	    if (!property_formal_actual_error_reported_
		|| *property_formal_actual_error_reported_)
		  return false;
	    *property_formal_actual_error_reported_ = true;
	    return true;
      }

    private:
      data_type_t* target_;
      mutable ivl_type_t target_type_;
      mutable const NetScope* positional_cast_error_scope_ = nullptr;
      PExpr* base_;
      bool truncate_real_to_integral_;
      bool property_formal_actual_ = false;
      std::shared_ptr<bool> property_formal_actual_error_reported_;
      bool tolerance_range_ = false;
};

/*
 * Support the SystemVerilog sign cast.
 */
class PECastSign : public PExpr {

    public:
      explicit PECastSign(bool signed_flag, PExpr *base);
      ~PECastSign() override = default;

      void dump(std::ostream &out) const override;

      NetExpr* elaborate_expr(Design *des, NetScope *scope,
			      unsigned expr_wid, unsigned flags) const override;

      virtual bool has_aa_term(Design *des, NetScope *scope, bool event_context = false) const override;

      unsigned test_width(Design *des, NetScope *scope, width_mode_t &mode) override;

      PExpr* cast_base() const { return base_.get(); }

    private:
      std::unique_ptr<PExpr> base_;
};

/*
 * Represents one element in an "inside" expression range list.
 * Either a single value (is_range=false, lo=nullptr, hi=value) or
 * a range [lo:hi] (is_range=true).
 */
struct inside_range_t {
    PExpr* lo;
    PExpr* hi;
    bool is_range;
    // C7 (Phase 62b): dist weight expression.  Non-null only for `dist`-form
    // ranges that carry an explicit weight (`val := w` or `val :/ w`).
    // Weight is null for plain `inside { ... }` ranges and for an unweighted
    // dist item (whose runtime default is `:= 1`).
    PExpr* weight = nullptr;
    // True only for the IEEE 1800-2023 `default :/ weight` dist item.
    bool is_default = false;
    // C7: true if the weight was specified with `:/` (one aggregate range
    // weight) rather than `:=` (that weight for every range member). Only
    // meaningful when weight!=null; an unweighted integral item defaults to
    // `:= 1` in IEEE 1800-2023 18.5.3.
    bool weight_is_divided = false;
};

/*
 * SystemVerilog streaming-concatenation operator (IEEE 1800-2017
 * 11.4.14).
 *   {<<N {e1, e2, ...}}  — pack with N-bit chunk-reverse of the whole
 *                          concatenated stream.  N=1: full bit-reverse.
 *   {>>N {e1, e2, ...}}  — pack in stream (concatenation) order.
 * The slice size may be a constant expression (resolved at elaboration
 * so parameters work) or a type (slice = the type's packed width, e.g.
 * {<< byte {...}}); both null means slice 1.
 *
 * As an assignment target (11.4.14.4) the parser rewrites
 *   {op N {l1, l2, ...}} = rhs;
 * into
 *   {l1, l2, ...} = {op N {rhs}};   // PEStreaming with lval_context
 * The lval_context form implements the unpack width rules: it is an
 * error when the source stream has fewer bits than the target, and
 * when the source is wider the target takes the leading (left-most)
 * bits of the reordered stream — see the "hello world" example in
 * 11.4.14.4.
 */
class PEStreaming : public PExpr {
    public:
      enum direction_t { DIR_LSHIFT, DIR_RSHIFT };
      PEStreaming(direction_t dir, PExpr*slice_expr, data_type_t*slice_type,
                  PExpr*inner, bool lval_context,
                  bool ranged_lval_context = false)
      : dir_(dir), slice_expr_(slice_expr), slice_type_(slice_type),
        inner_(inner), lval_context_(lval_context),
        ranged_lval_context_(ranged_lval_context) {}
      ~PEStreaming() override
          { delete inner_; delete slice_expr_; delete slice_type_; }
      direction_t get_dir() const { return dir_; }
      PExpr* get_inner() const { return inner_; }
      PExpr* get_slice_expr() const { return slice_expr_; }
      const data_type_t* get_slice_type() const { return slice_type_; }
      bool is_lval_context() const { return lval_context_; }
      bool is_ranged_lval_context() const { return ranged_lval_context_; }
      // Release ownership of inner_ so a parse-time rewrite can
      // reparent the expression without a double-delete when the
      // PEStreaming is itself destroyed.
      PExpr* release_inner() { PExpr*r = inner_; inner_ = nullptr; return r; }
      void dump(std::ostream& out) const override {
            out << "{" << (dir_ == DIR_LSHIFT ? "<<" : ">>");
            if (slice_expr_) { out << " "; slice_expr_->dump(out); }
            out << "{";
            inner_->dump(out);
            out << "}}";
      }
      unsigned test_width(Design* des, NetScope* scope,
                          width_mode_t& mode) override;
      NetExpr* elaborate_expr(Design* des, NetScope* scope,
                              ivl_type_t type, unsigned flags) const override;
      NetExpr* elaborate_expr(Design* des, NetScope* scope,
                              unsigned expr_wid, unsigned flags) const override;
      // Unpack elaboration (11.4.14.3): the streaming concatenation was
      // the target of an assignment and lv_width is the total width of
      // the (rewritten) l-value concatenation.
      NetExpr* elaborate_unpack(Design* des, NetScope* scope,
                                unsigned lv_width) const;
      // Pack as assignment source (11.4.14): left-align the stream in
      // the lv_width-bit target (error if the target is narrower).
      NetExpr* elaborate_pack_into(Design* des, NetScope* scope,
                                   unsigned lv_width) const;
      // Dynamic-size streaming (11.4.14.4): true when any operand is a
      // queue, dynamic array, or string (directly or via a cast to
      // such a type), so the stream width is a runtime value.
      bool stream_is_dynamic(Design*des, NetScope*scope) const;
      // Build the runtime stream expression: an internal system
      // function "$ivl_stream$pack$<l|r>$<slice>" whose arguments are
      // the elaborated operands.  rtype non-null gives a typed
      // (container or string) result; otherwise the result is a
      // vector of expr_wid bits (aligned at runtime).
      NetExpr* elaborate_stream_sfunc(Design*des, NetScope*scope,
                                      ivl_type_t rtype,
                                      unsigned expr_wid,
                                      ivl_type_t access_class = nullptr) const;
    private:
      void collect_operands_(std::vector<PExpr*>&ops) const;
      unsigned resolve_slice_(Design* des, NetScope* scope) const;
      NetExpr* reorder_stream_(NetExpr*body, unsigned wid,
                               unsigned slice, bool invert) const;
    private:
      direction_t dir_;
      PExpr* slice_expr_;
      data_type_t* slice_type_;
      PExpr* inner_;
      bool lval_context_;
      bool ranged_lval_context_;
};

/* One streaming operand with the IEEE 1800-2023 11.4.14.4
 * `with [array_range_expression]' suffix.  This parse node deliberately
 * owns an arbitrary expression operand; legality is decided only after its
 * unpacked-array type is known during elaboration. */
class PEStreamWith : public PExpr {
    public:
      PEStreamWith(PExpr*base, ivl_stream_range_t kind,
                   PExpr*first, PExpr*second)
      : base_(base), kind_(kind), first_(first), second_(second) {}
      ~PEStreamWith() override
          { delete base_; delete first_; delete second_; }

      PExpr* base() const { return base_; }
      ivl_stream_range_t range_kind() const { return kind_; }
      PExpr* range_first() const { return first_; }
      PExpr* range_second() const { return second_; }

      void dump(std::ostream&out) const override;
      void declare_implicit_nets(LexicalScope*scope,
                                 NetNet::Type type) override;
      bool has_aa_term(Design*des, NetScope*scope, bool event_context = false) const override;
      void reloc_lexical_pos_bind(bool parameter_context) override;
      unsigned test_width(Design*des, NetScope*scope,
                          width_mode_t&mode) override;
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              unsigned expr_wid,
                              unsigned flags) const override;
      NetAssign_* elaborate_lval(Design*des, NetScope*scope,
                                 bool is_cassign, bool is_force,
                                 bool is_init = false,
                                 bool read_only_ref = false) const override;

    private:
      PExpr*base_;
      ivl_stream_range_t kind_;
      PExpr*first_;
      PExpr*second_;
};

/*
 * I4 (Phase 62c): wraps a soft constraint expression.  Constraint solving
 * applies it as a soft assertion (default weight 1) rather than a hard
 * conjunct — Z3 satisfies it when feasible but allows violation if other
 * hard constraints conflict.  Plain elaboration just delegates to the
 * inner expression so non-constraint contexts ignore the soft flag.
 */
/* unique {...} constraint (IEEE 1800-2017 18.5.5): the listed scalar
 * variables and array elements must take pairwise distinct values. The
 * constraint-IR emitter expands each unpacked-array operand to its
 * elements and emits pairwise (ne ...) terms. Only meaningful inside a
 * constraint block; ordinary expression elaboration folds it to 1. */
class PEUnique : public PExpr {
    public:
      explicit PEUnique(std::list<PExpr*>*items) : items_(items) {}
      ~PEUnique() override {
	    if (items_) {
		  for (PExpr*e : *items_) delete e;
		  delete items_;
	    }
      }
      const std::list<PExpr*>& items() const {
	    static const std::list<PExpr*> empty;
	    return items_ ? *items_ : empty;
      }
      void dump(std::ostream& out) const override {
	    out << "unique {...}";
      }
      unsigned test_width(Design*, NetScope*, width_mode_t&) override {
	    expr_type_ = IVL_VT_BOOL;
	    expr_width_ = 1;
	    min_width_ = 1;
	    signed_flag_ = false;
	    return 1;
      }
    private:
      std::list<PExpr*>*items_;
};

class PESoft : public PExpr {
    public:
      explicit PESoft(PExpr* inner) : inner_(inner) {}
      ~PESoft() override { delete inner_; }
      PExpr* get_inner() const { return inner_; }
      void dump(std::ostream& out) const override {
            out << "(soft "; inner_->dump(out); out << ")";
      }
      unsigned test_width(Design*des, NetScope*scope, width_mode_t&mode) override {
            return inner_->test_width(des, scope, mode);
      }
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              ivl_type_t type, unsigned flags) const override {
            return inner_->elaborate_expr(des, scope, type, flags);
      }
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              unsigned w, unsigned flags) const override {
            return inner_->elaborate_expr(des, scope, w, flags);
      }
    private:
      PExpr* inner_;
};

/*
 * M3B-3: `disable soft <variable>;' inside a constraint block (IEEE
 * 1800-2017 18.5.14.1). Removes any soft constraint on the given
 * variable for this randomize() call. Only meaningful in constraint IR
 * emission, where it lowers to `(disable-soft <var>)'; in any other
 * elaboration context it delegates to the inner variable expression.
 */
class PEDisableSoft : public PExpr {
    public:
      explicit PEDisableSoft(PExpr* inner) : inner_(inner) {}
      ~PEDisableSoft() override { delete inner_; }
      PExpr* get_inner() const { return inner_; }
      void dump(std::ostream& out) const override {
            out << "(disable-soft "; inner_->dump(out); out << ")";
      }
      unsigned test_width(Design*des, NetScope*scope, width_mode_t&mode) override {
            return inner_->test_width(des, scope, mode);
      }
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              ivl_type_t type, unsigned flags) const override {
            return inner_->elaborate_expr(des, scope, type, flags);
      }
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
                              unsigned w, unsigned flags) const override {
            return inner_->elaborate_expr(des, scope, w, flags);
      }
    private:
      PExpr* inner_;
};

/*
 * Represents conditional constraint forms inside constraint blocks
 * (IEEE 1800-2017 18.5.6 implication with a constraint set,
 * 18.5.7 if-else constraints):
 *   cond -> { items... }
 *   if (cond) { items... } [ else { items... } ]
 * The item lists are constraint expressions that apply only when the
 * condition holds (resp. fails). Only meaningful in constraint IR
 * generation; ordinary expression elaboration reports an error.
 */
class PEConstraintIf : public PExpr {
    public:
      PEConstraintIf(PExpr*cond, std::list<PExpr*>*then_items,
		     std::list<PExpr*>*else_items);
      ~PEConstraintIf() override;

      void mark_constraint_implication() { constraint_implication_ = true; }
      bool is_constraint_implication() const { return constraint_implication_; }
      PExpr* get_cond() const { return cond_; }
      const std::list<PExpr*>& then_items() const { return then_items_; }
      const std::list<PExpr*>& else_items() const { return else_items_; }

      void dump(std::ostream&out) const override;
      unsigned test_width(Design*des, NetScope*scope,
			  width_mode_t&mode) override;
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
			      unsigned w, unsigned flags) const override;

    private:
      PExpr*cond_;
      bool constraint_implication_ = false;
      std::list<PExpr*> then_items_;
      std::list<PExpr*> else_items_;
};

/*
 * Represents an iterative constraint (IEEE 1800-2017 18.5.8):
 *   foreach (array_name[i]) { items... }
 * Only meaningful in constraint IR generation.
 */
class PEConstraintForeach : public PExpr {
    public:
      PEConstraintForeach(perm_string array_name,
			  std::list<perm_string>*loop_vars,
			  std::list<PExpr*>*items);
      PEConstraintForeach(const pform_name_t&source_path,
			  std::list<perm_string>*loop_vars,
			  std::list<PExpr*>*items);
	// `foreach (array_name[prefix_names].member_name[loop_vars])':
	// IEEE 1800-2017 18.5.8 extended to a hierarchical target,
	// analogous to the plain-statement foreach of the same shape
	// (Statement.h PForeach). Unlike `loop_vars', `prefix_names' are
	// NOT fresh declarations -- each names an ALREADY-DECLARED
	// variable that selects one element of `array_name' along that
	// dimension, before `member_name's own dimension is iterated.
	// (Grammar note: the prefix positions are parsed through the
	// same `loop_variables' nonterminal as an ordinary loop-variable
	// list, not `expression' -- a bare identifier there is
	// indistinguishable from a loop-variable declaration with one
	// token of lookahead, so a dedicated `expression' alternative
	// only ever loses that reduce/reduce race and is simply never
	// reached; see ledger G65's identical finding for the
	// plain-statement form.)
      PEConstraintForeach(perm_string array_name,
			  std::list<perm_string>*prefix_names,
			  perm_string member_name,
			  std::list<perm_string>*loop_vars,
			  std::list<PExpr*>*items);
      ~PEConstraintForeach() override;

      void set_lexical_pos(unsigned pos) { lexical_pos_ = pos; }
      unsigned lexical_pos() const { return lexical_pos_; }
      perm_string array_name() const { return array_name_; }
      const std::vector<perm_string>& source_path() const { return source_path_; }
      bool has_hierarchical_target() const
            { return !prefix_names_.empty() || !member_name_.nil(); }
      const std::vector<perm_string>& prefix_names() const { return prefix_names_; }
      perm_string member_name() const { return member_name_; }
      const std::vector<perm_string>& loop_vars() const { return loop_vars_; }
      const std::list<PExpr*>& items() const { return items_; }

      void dump(std::ostream&out) const override;
      unsigned test_width(Design*des, NetScope*scope,
			  width_mode_t&mode) override;
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
			      unsigned w, unsigned flags) const override;

    private:
      unsigned lexical_pos_ = 0;
      perm_string array_name_;
      std::vector<perm_string> source_path_;
      std::vector<perm_string> prefix_names_;
      perm_string member_name_;
      std::vector<perm_string> loop_vars_;
      std::list<PExpr*> items_;
};

/*
 * Represents a constraint ordering directive (IEEE 1800-2017 18.5.10):
 *   solve a, b before c, d;
 * Only meaningful in constraint IR generation.
 */
class PEConstraintOrder : public PExpr {
    public:
      PEConstraintOrder(std::list<PExpr*>*before_list,
			std::list<PExpr*>*after_list);
      ~PEConstraintOrder() override;

      const std::list<PExpr*>& before_items() const { return before_; }
      const std::list<PExpr*>& after_items() const { return after_; }

      void dump(std::ostream&out) const override;
      unsigned test_width(Design*des, NetScope*scope,
			  width_mode_t&mode) override;
      NetExpr* elaborate_expr(Design*des, NetScope*scope,
			      unsigned w, unsigned flags) const override;

    private:
      std::list<PExpr*> before_;
      std::list<PExpr*> after_;
};

/*
 * Represents the SystemVerilog "inside" expression:
 *   expr inside {[lo:hi], val, ...}
 */
class PEInside : public PExpr {
    public:
      PEInside(PExpr* expr, std::list<inside_range_t>* ranges,
	       bool is_dist = false);
      ~PEInside() override;

      PExpr* get_expr() const { return expr_; }
      const std::vector<inside_range_t>& get_ranges() const { return ranges_; }
      void set_case_context_width(unsigned width) { case_context_width_ = width; }

      // C7: PEInside doubles as the `dist` lowering target. Preserve the
	// source operator explicitly: an unweighted dist list is still dist,
	// and inferring it from optional range weights loses that distinction.
	bool is_dist() const { return is_dist_; }

      void dump(std::ostream& out) const override;
      unsigned test_width(Design* des, NetScope* scope,
                          width_mode_t& mode) override;
      NetExpr* elaborate_expr(Design* des, NetScope* scope,
                              ivl_type_t type, unsigned flags) const override;
      NetExpr* elaborate_expr(Design* des, NetScope* scope,
                              unsigned expr_wid, unsigned flags) const override;
    private:
      PExpr* expr_;
      std::vector<inside_range_t> ranges_;
      bool is_dist_;
      unsigned case_context_width_ = 0;
};

/*
 * This class is used for error recovery. All methods do nothing and return
 * null or default values.
 */
class PEVoid : public PExpr {

    public:
      explicit PEVoid();
      ~PEVoid() override;

      virtual NetExpr*elaborate_expr(Design*des, NetScope*scope,
				     unsigned expr_wid,
                                     unsigned flags) const override;
};

/*
 * IEEE 1800-2017 6.23 type-operator support shared by expression and
 * statement elaboration. A type() operand is represented by a PETypename
 * that wraps a type_reference_t; matching elaborates the referenced types
 * without evaluating either source expression.
 */
const type_reference_t* type_operator_reference(const PExpr*expr);
bool elaborate_type_operator_match(Design*des, NetScope*scope,
				   const PExpr*left, const PExpr*right,
				   const LineInfo&loc, bool&match);

#endif /* IVL_PExpr_H */
