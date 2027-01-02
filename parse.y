
%{
/*
 * Copyright (c) 1998-2026 Stephen Williams (steve@icarus.com)
 * Copyright CERN 2012-2013 / Stephen Williams (steve@icarus.com)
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

# include "config.h"

# include  <climits>
# include  <cstdarg>
# include  "parse_misc.h"
# include  "parse_api.h"
# include  "compiler.h"
# include  "pform.h"
# include  "PConfig.h"
# include  "PClass.h"
# include  "Statement.h"
# include  "PSpec.h"
# include  "PTimingCheck.h"
# include  "pform_types.h"
# include  "PPackage.h"
# include  <stack>
# include  <set>
# include  <map>
# include  <cstring>
# include  <sstream>
# include  <memory>
# include  <iterator>

using namespace std;

extern Statement* pform_coverage_source_statement(Statement*, bool);

static Statement* coverage_source_statement(Statement*stmt, bool supported)
{
      return pform_coverage_source_statement(stmt, supported);
}

/* Count reductions inside assertion actions, including those in nested
   procedural statements. Immediate assertions do not change this count. */
static unsigned sva_concurrent_count = 0;
static void sva_check_action(const struct vlltype&loc, unsigned before, bool restricted)
{
      if (restricted && before != sva_concurrent_count)
            yyerror(loc, "error: concurrent assertion in assertion action block.");
      ++sva_concurrent_count;
}

  /* Every package-qualified reference (pkg::name ...) is built as one of
     these three node types, in many grammar rules, and every rule names
     the node. Checking here covers them all: a name declared in an
     anonymous program is accessible only from programs (IEEE 1800 24.6). */
static void FILE_NAME(PEIdent*tmp, const struct vlltype&where)
{
      FILE_NAME(static_cast<LineInfo*>(tmp), where);
      if (!tmp->path().name.empty())
	    pform_check_programwide_ref(where, tmp->path().package,
					tmp->path().name.front().name);
}

static void FILE_NAME(PECallFunction*tmp, const struct vlltype&where)
{
      FILE_NAME(static_cast<LineInfo*>(tmp), where);
      if (!tmp->path().name.empty())
	    pform_check_programwide_ref(where, tmp->path().package,
					tmp->path().name.front().name);
}

static void FILE_NAME(PEConstraintForeach*tmp, const struct vlltype&where)
{
      FILE_NAME(static_cast<LineInfo*>(tmp), where);
      tmp->set_lexical_pos(where.lexical_pos);
}

static void FILE_NAME(PCallTask*tmp, const struct vlltype&where)
{
      FILE_NAME(static_cast<LineInfo*>(tmp), where);
      if (!tmp->path().empty())
	    pform_check_programwide_ref(where, tmp->package(),
					tmp->path().front().name);
}

/* IEEE 1800-2017/2023 7.10.1: `$' in a queue index or slice bound is the
   last index, so any integral index expression may hold it. A `$' outside
   the forms with their own rules below parses as `<placeholder>.size() - 1'.
   When the enclosing index reduces, every placeholder between its brackets
   (by token ordinal, which the lexer keeps in the column fields) is bound to
   that queue. Inner brackets reduce first, so each `$' binds to its
   innermost index. An unbound placeholder is reported at elaboration. */
struct queue_last_placeholder_t {
      PECallFunction*size_call;
      PEBinary*last;
      int ordinal;
};
static std::vector<queue_last_placeholder_t> queue_last_placeholders;

static PExpr* make_queue_last_placeholder_(const struct vlltype&loc)
{
      pform_name_t name;
      name.push_back(name_component_t(lex_strings.make("$")));
      name.push_back(name_component_t(lex_strings.make("size")));
      std::vector<named_pexpr_t> no_args;
      PECallFunction*size_call = new PECallFunction(name, no_args);
      size_call->mark_queue_dollar();
      FILE_NAME(static_cast<LineInfo*>(size_call), loc);
      PENumber*one = new PENumber(new verinum((uint64_t)1, integer_width));
      FILE_NAME(one, loc);
      PEBinary*last = new PEBinary('-', size_call, one);
      FILE_NAME(last, loc);
      queue_last_placeholders.push_back({size_call, last, loc.first_column});
      return last;
}

/* A bare '$' in an always range denotes an unbounded maximum. The
   expression grammar represents it as a queue-last placeholder. */
static bool take_always_dollar_(PExpr*bound)
{
      for (auto it = queue_last_placeholders.begin();
	   it != queue_last_placeholders.end(); ++it) {
	    if (it->last == bound) {
		  queue_last_placeholders.erase(it);
		  return true;
	    }
      }
      return false;
}

static sva_property_t* make_always_range_(const struct vlltype&loc,
		bool strong, PExpr*lo, PExpr*hi, sva_property_t*sub)
{
      std::shared_ptr<PExpr> lower(lo), upper(hi);
      bool lo_dollar = take_always_dollar_(lo);
      bool hi_dollar = take_always_dollar_(hi);
      bool invalid_dollar = lo_dollar || (strong && hi_dollar);
      if (invalid_dollar)
	    yyerror(loc, lo_dollar
		    ? "error: the minimum of an always range cannot be '$' (IEEE 1800 16.12.11)."
		    : "error: s_always requires a bounded range (IEEE 1800 16.12.11).");
      if (!lo || !hi || invalid_dollar) {
	    pform_sva_destroy_property(sub);
	    return nullptr;
      }
      /* Keep the literal value for the lowerings that still read the
	 resolved window, and the expression for the instance-time evaluator. */
      long mm = -1, nn = -1;
      unsigned long long lo_v = 0, hi_v = 0;
      bool lo_neg = false, hi_neg = false;
      bool lo_known = lo && pform_sva_const_bound(lo, lo_v, lo_neg);
      bool hi_known = !hi_dollar && hi && pform_sva_const_bound(hi, hi_v, hi_neg);
      if (!invalid_dollar && ((lo_known && lo_neg)
					      || (hi_known && hi_neg))) {
		    yyerror(loc, "error: always range bounds must be non-negative "
			    "(IEEE 1800-2017/2023 16.12.11).");
		    pform_sva_destroy_property(sub);
		    return nullptr;
	      }
      if (!invalid_dollar && lo_known && hi_known && lo_v > hi_v) {
	    yyerror(loc, "error: the minimum of an always range must not "
		    "exceed its maximum (IEEE 1800-2017/2023 16.12.11).");
	    pform_sva_destroy_property(sub);
	    return nullptr;
      }
      if (lo_known && lo_v <= (unsigned long long)LONG_MAX)
	    mm = (long)lo_v;
      else if (lo_known)
	    mm = LONG_MAX;
      if (hi_known && hi_v <= (unsigned long long)LONG_MAX)
	    nn = (long)hi_v;
      else if (hi_known)
	    nn = LONG_MAX;
      sva_property_t*prop = pform_sva_unprop(loc, 12, sub, mm, nn, strong);
      if (prop) {
	    prop->always_lo = lower;
	    if (!hi_dollar) prop->always_hi = upper;
      }
      return prop;
}

/* Read a literal eventually range bound, including a negated literal. */
static bool eventually_range_literal_(const PExpr*expr, long&value)
{
      if (const PENumber*num = dynamic_cast<const PENumber*>(expr)) {
	    value = num->value().as_long();
	    return true;
      }
      const PEUnary*neg = dynamic_cast<const PEUnary*>(expr);
      if (neg && neg->get_op() == '-')
	    if (const PENumber*num = dynamic_cast<const PENumber*>(neg->get_expr())) {
		  value = -num->value().as_long();
		  return true;
	    }
      return false;
}

/* IEEE 1800-2017/2023 16.12.13: eventually[m:n] has a bounded range;
   s_eventually[m:$] keeps its real lower bound on the unbounded path. */
static sva_property_t* make_eventually_range_(const struct vlltype&loc,
		bool strong, PExpr*lo, PExpr*hi, sva_property_t*sub)
{
      std::shared_ptr<PExpr> lower(lo), upper(hi);
      bool lo_dollar = take_always_dollar_(lo);
      bool hi_dollar = take_always_dollar_(hi);
      long mm = 0, nn = 0;
      bool lo_known = !lo_dollar && eventually_range_literal_(lo, mm);
      bool hi_known = !hi_dollar && eventually_range_literal_(hi, nn);
      if (!lo_known) mm = 0;
      if (!hi_known) nn = mm;
      bool bad = false;
      if (lo_dollar) {
	    yyerror(loc, "error: the minimum of an eventually range cannot be "
		    "'$' (IEEE 1800 16.12.11, 16.12.13).");
	    bad = true;
      } else if ((lo_known && mm < 0) || (hi_known && nn < 0)) {
	    yyerror(loc, "error: eventually range bounds must be non-negative "
		    "(IEEE 1800 16.12.11, 16.12.13).");
	    bad = true;
      } else if (lo_known && hi_known && !hi_dollar && mm > nn) {
	    yyerror(loc, "error: the minimum of an eventually range must not "
		    "exceed its maximum (IEEE 1800 16.12.11, 16.12.13).");
	    bad = true;
      } else if (hi_dollar) {
	    if (!strong) {
		  yyerror(loc, "error: `eventually' requires a bounded range; "
			  "`$' is not allowed (IEEE 1800 16.12.13).");
		  bad = true;
	    }
      }
      if (bad) {
	    pform_sva_destroy_property(sub);
	    return nullptr;
      }
      if (hi_dollar) {
	    sva_property_t*prop = pform_sva_unprop(
		  loc, 11, sub, lo_known ? mm : 0, -1, 1);
	    if (prop)
		  prop->always_lo = lower;
	    return prop;
      }
      sva_property_t*prop = pform_sva_unprop(loc, 13, sub, mm, nn, strong);
      if (prop) {
	    prop->always_lo = lower;
	    prop->always_hi = upper;
      }
      return prop;
}

/* A slice upper bound that is exactly `$ - e' keeps the SEL_PART_LAST form,
   which evaluates the receiver once and treats e as an unsigned offset
   from the last index. Returns e, or null for any other bound (including
   `$-a+b', which is ($-a)+b and takes the general path). */
static PExpr* take_last_minus_offset_(PExpr*bound)
{
      PEBinary*minus = dynamic_cast<PEBinary*>(bound);
      if (!minus || minus->get_op() != '-')
	    return nullptr;
      for (size_t idx = 0 ; idx < queue_last_placeholders.size() ; idx += 1) {
	    if (queue_last_placeholders[idx].last != minus->get_left())
		  continue;
	    queue_last_placeholders.erase(queue_last_placeholders.begin() + idx);
	    return minus->get_right();
      }
      return nullptr;
}

/* Placeholders bound to a hierarchical BASE, kept until a package scope
   prefix (pkg::q[...]) has had the chance to qualify them. */
struct queue_last_bound_t {
      PECallFunction*size_call;
      int ordinal;
      const pform_name_t*base;
};
static std::vector<queue_last_bound_t> queue_last_bound;

/* The size() path is a copy of the indexed prefix. A `[$]' already in that
   prefix is a SEL_BIT_LAST selector, which a method-call path cannot
   carry; make it the explicit index `<prefix>.size() - 1'. */
static void materialize_last_selects_(pform_name_t&name,
				      const struct vlltype&loc)
{
      for (pform_name_t::iterator comp = name.begin()
		 ; comp != name.end() ; ++comp) {
	    for (std::list<index_component_t>::iterator idx = comp->index.begin()
		       ; idx != comp->index.end() ; ++idx) {
		  if (idx->sel != index_component_t::SEL_BIT_LAST)
			continue;
		  pform_name_t prefix(name.begin(), comp);
		  name_component_t head(comp->name);
		  head.index.assign(comp->index.begin(), idx);
		  prefix.push_back(head);
		  materialize_last_selects_(prefix, loc);
		  prefix.push_back(name_component_t(lex_strings.make("size")));
		  std::vector<named_pexpr_t> no_args;
		  PECallFunction*size_call = new PECallFunction(prefix, no_args);
		  FILE_NAME(static_cast<LineInfo*>(size_call), loc);
		  PENumber*one = new PENumber(
			new verinum((uint64_t)1, integer_width));
		  FILE_NAME(one, loc);
		  PEBinary*last = new PEBinary('-', size_call, one);
		  FILE_NAME(last, loc);
		  idx->sel = index_component_t::SEL_BIT;
		  idx->msb = last;
		  idx->lsb = 0;
	    }
      }
}

/* Give the placeholders bound to NAME within SPAN the package of a
   pkg::name prefix, and forget the bindings that can no longer be
   qualified. */
static void qualify_queue_last_placeholders_(PPackage*pkg,
					     const pform_name_t*name,
					     const struct vlltype&span)
{
      size_t idx = 0;
      while (idx < queue_last_bound.size()) {
	    queue_last_bound_t&cur = queue_last_bound[idx];
	    if (cur.ordinal > span.last_column) {
		  idx += 1;
		  continue;
	    }
	    if (cur.base == name && cur.ordinal > span.first_column)
		  cur.size_call->set_path_package(pkg);
	    queue_last_bound.erase(queue_last_bound.begin() + idx);
      }
}

/* Bind the placeholders between OPEN and CLOSE to BASE.size(), where BASE
   is a hierarchical path or, when null, the RECEIVER expression. */
static void bind_queue_last_placeholders_(const pform_name_t*base,
					  PEIdent*receiver,
					  const struct vlltype&open,
					  const struct vlltype&close,
					  const PExpr*selector = nullptr)
{
      size_t idx = 0;
      while (idx < queue_last_placeholders.size()) {
	    queue_last_placeholder_t&cur = queue_last_placeholders[idx];
	    if (cur.ordinal <= open.first_column
		|| cur.ordinal >= close.last_column) {
		  idx += 1;
		  continue;
	    }
	    if (base) {
		  pform_name_t name(*base);
		  materialize_last_selects_(name, open);
		  name.push_back(name_component_t(lex_strings.make("size")));
		  cur.size_call->set_path_name(name);
		  queue_last_bound.push_back({cur.size_call, cur.ordinal, base});
	    } else {
		  cur.size_call->set_receiver_method(
			receiver->clone_for_reference(),
			lex_strings.make("size"));
	    }
	    cur.size_call->set_queue_last_selector(selector);
	    queue_last_placeholders.erase(queue_last_placeholders.begin() + idx);
      }
}

class PSpecPath;

extern void lex_end_table();

static data_type_t* param_data_type = 0;
static bool param_is_local = false;
static bool param_is_type = false;

extern void pform_tag_fsm_parameters(int type_end, int list_begin, int list_end);
extern void pform_finish_fsm_pragmas(int module_end);

/* An explicit parameter declaration in an ANSI parameter port list may
   continue through several comma-separated parameter assignments. */
static struct {
      int type_end, begin, end;
} fsm_parameter_port_decl;

static void finish_fsm_parameter_port_decl()
{
      if (fsm_parameter_port_decl.type_end)
	    pform_tag_fsm_parameters(fsm_parameter_port_decl.type_end,
	                             fsm_parameter_port_decl.begin,
	                             fsm_parameter_port_decl.end);
      fsm_parameter_port_decl = {};
}
static bool checker_initial_context = false;
static type_parameter_restriction_t param_type_restriction =
	type_parameter_restriction_t::NONE;
static bool in_gen_region = false;
static std::list<pform_range_t>* specparam_active_range = 0;

static void sva_destroy_parser_match_items_(
	std::vector<sva_match_item_t>*items)
{
	if (!items) return;
	for (size_t i = 0; i < items->size(); i += 1) {
	      delete (*items)[i].lv_rhs;
	      delete (*items)[i].call;
	}
	delete items;
}

/* IEEE 1800-2017/2023 16.10: increment and decrement match items read
 * their destination and store the updated local value in source order. */
static void sva_set_match_item_incdec_(
	sva_match_item_t&item, const struct vlltype&loc,
	const char*name, char op, bool require_declared)
{
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make(name);
	PExpr*lval = new PEIdent(item.lv_name, loc.lexical_pos);
	PExpr*one = new PENumber(new verinum(1));
	FILE_NAME(lval, loc);
	FILE_NAME(one, loc);
	item.lv_rhs = pform_sva_coerce_local_assignment(
	      loc, name, new PEBinary(op, lval, one), require_declared);
}

static std::vector<sva_seq_step_t>* sva_boolean_sequence_(PExpr*expr)
{
      auto*steps = new std::vector<sva_seq_step_t>(1);
      steps->front().expr = expr;
      steps->front().sva_bool_atom = true;
      return steps;
}

/* #3902: mark a Boolean-atom chain that a temporal or repetition form
   has rewritten, so the expect property spec only exposes a plain
   Boolean property_expr. */
static void sva_clear_bool_atoms_(std::vector<sva_seq_step_t>*steps)
{
      if (!steps) return;
      for (sva_seq_step_t&step : *steps)
	    step.sva_bool_atom = false;
}

/* IEEE 1800-2017/2023 16.10: "The subsequence to which a local variable
 * assignment is attached shall not admit an empty match", as `b[*0:1]' does
 * while `a ##1 b[*0:1]' does not. Only a lone boolean repeated from zero
 * with no leading delay (rep_kind 1..3 hold the constant lower bound), or
 * a whole group repeated from zero, is certain to admit one; a
 * parameter-dependent bound (rep_kind 4) is left alone. */
static void sva_check_local_assignment_subsequence_(
	const struct vlltype&loc, const std::vector<sva_seq_step_t>&steps,
	bool local_assignment)
{
	if (!local_assignment || steps.empty()) return;
	const sva_seq_step_t&first = steps.front();
	bool empty = false;
	if (steps.size() == 1 && first.delay_lo == 0 && first.delay_hi == 0
	    && !first.grouped_repeat)
	      empty = first.rep_kind >= 1 && first.rep_kind <= 3
		    && first.rep_lo == 0;
	if (first.group_repeat_start && steps.back().group_repeat_end
	    && first.group_repeat_lo == 0 && first.delay_lo == 0
	    && first.delay_hi == 0)
	      empty = true;
	if (empty)
	      yyerror(loc, "error: A local variable assignment cannot be "
		      "attached to a subsequence that admits an empty match "
		      "(IEEE 1800-2017/2023 16.10).");
}

static bool sva_items_assign_local_(const std::vector<sva_match_item_t>&items)
{
	for (size_t i = 0; i < items.size(); i += 1)
	      if (items[i].kind == sva_match_item_t::LOCAL_ASSIGNMENT)
		    return true;
	return false;
}

static void sva_mark_first_match_(std::vector<sva_seq_step_t>&steps)
{
	  bool nested = false;
	  for (size_t i = 0 ; i < steps.size() ; i += 1)
		nested = nested || steps[i].fm;
	  unsigned group = nested ? 0 : pform_sva_new_first_match_group_id();
	  if (!steps.empty()) {
		steps[0].fm_first_delay_lo = steps[0].delay_lo;
		steps[0].fm_first_delay_hi = steps[0].delay_hi;
	  }
	  for (size_t i = 0 ; i < steps.size() ; i += 1) {
		steps[i].fm = true;
		steps[i].fm_group = group;
	  }
}

/* #3904 (IEEE 1800-2017 37.52 / 1800-2023 37.54): attach a captured
   VPI property graph operator to the first step of the sequence it
   subsumes.  The graph is captured BEFORE `pform_sva_repeat'/
   `pform_sva_goto_repeat' consume the bounds or expand exact
   repetition, and attached AFTER, so the expansion clones plain steps
   and the graph text is not duplicated onto them. */
static void sva_attach_graph_(std::vector<sva_seq_step_t>*steps,
			      const std::string&graph)
{
	if (graph.empty() || !steps || steps->empty())
		    return;
	(*steps)[0].vpi_graph = graph;
	(*steps)[0].vpi_graph_span = (unsigned)steps->size();
}

static void sva_attach_source_graph_(std::vector<sva_seq_step_t>*steps,
				     const std::string&graph)
{
	if (graph.empty() || !steps || steps->empty())
		    return;
	(*steps)[0].sva_delay_op = graph;
	(*steps)[0].sva_delay_span = (unsigned)steps->size();
}

static void sva_check_first_match_lvalues_(
	const struct vlltype&loc, const std::vector<sva_seq_step_t>&steps)
{
	for (size_t i = 0; i < steps.size(); i += 1)
	      for (size_t j = 0; j < steps[i].items.size(); j += 1) {
		    const sva_match_item_t&item = steps[i].items[j];
		    if (item.kind == sva_match_item_t::LOCAL_ASSIGNMENT
			&& item.lv_rhs)
			  pform_sva_match_lvalue_declared(loc, item.lv_name);
	      }
}

/* IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3903): capture a plain cycle
   delay operator and its source operands BEFORE the bounds are folded
   into the execution chain, then apply the delay exactly as these
   productions always did and nest the captured text on the chain it
   covers. Repetition and combinator forms never reach these helpers, so
   they stay distinct from plain delays. */
static void sva_apply_bin_delay_(const struct vlltype&loc,
				 std::vector<sva_seq_step_t>*left,
				 std::vector<sva_seq_step_t>*right,
				 PExpr*lo, PExpr*hi, bool unbounded_hi)
{
	sva_clear_bool_atoms_(left);
	sva_clear_bool_atoms_(right);
	std::string graph;
	pform_sva_capture_delay(*left, graph, false, lo, hi, unbounded_hi,
				*right);
	if (unbounded_hi) {
	      sva_seq_step_t&f0 = (*right)[0];
	      long lov = 0;
	      if (lo && pform_sva_const_long(lo, lov)
		  && f0.delay_lo == 0 && f0.delay_hi == 0) {
		    f0.delay_lo = lov;
		    f0.delay_hi = -1;
	      } else if (f0.delay_lo != -3) {
		    f0.delay_lo = -2; f0.delay_hi = -2;
	      }
	      /* The unbounded action only reads the bound; the range and
		 exact helpers below consume it. */
	      if (lo) delete lo;
	} else if (hi)
	      pform_sva_range_delay(loc, (*right)[0], lo, hi);
	else
	      pform_sva_single_delay(loc, (*right)[0], lo);
	left->insert(left->end(), right->begin(), right->end());
	delete right;
	pform_sva_attach_delay(*left, graph);
}

/* The leading-delay forms: `##d s' with no operand in front of it. */
static sva_concat_delay_t* sva_make_concat_delay_(PExpr*lo, PExpr*hi,
						  bool exact, bool unbounded_hi)
{
      sva_concat_delay_t*d = new sva_concat_delay_t;
      d->lo = lo;
      d->hi = hi;
      d->exact = exact;
      d->unbounded_hi = unbounded_hi;
      return d;
}

static void sva_apply_unary_delay_(const struct vlltype&loc,
				   std::vector<sva_seq_step_t>*tail,
				   PExpr*lo, PExpr*hi, bool unbounded_hi)
{
	sva_clear_bool_atoms_(tail);
	std::vector<sva_seq_step_t> none;
	std::string graph;
	pform_sva_capture_delay(none, graph, true, lo, hi, unbounded_hi,
				*tail);
	if (unbounded_hi) {
	      sva_seq_step_t&f0 = (*tail)[0];
	      long lov = 0;
	      if (lo && pform_sva_const_long(lo, lov)
		  && f0.delay_lo == 0 && f0.delay_hi == 0) {
		    f0.delay_lo = lov;
		    f0.delay_hi = -1;
	      } else if (f0.delay_lo != -3) {
		    f0.delay_lo = -2; f0.delay_hi = -2;
	      }
	      if (lo) delete lo;
	} else if (hi)
	      pform_sva_range_delay(loc, (*tail)[0], lo, hi);
	else
	      pform_sva_single_delay(loc, (*tail)[0], lo);
	pform_sva_attach_delay(*tail, graph);
}

/* IEEE 1800-2017/2023 19.5: an unlabeled coverpoint over one variable is
 * named after that variable. Keep the existing internal fallback for
 * expressions that do not name a single variable. */
static perm_string pform_coverpoint_implicit_name_(PExpr*expr)
{
	  PEIdent*ident = dynamic_cast<PEIdent*>(expr);
	  if (ident && !ident->path().name.empty())
		return ident->path().name.back().name;
	  return perm_string::literal("cp");
}

/* IEEE 1800-2017/2023 35.5.2 restricts pure functions to nonvoid
 * declarations with input-only formals. */
static void pform_check_pure_dpi_function_(const struct vlltype&loc,
					   bool is_pure,
					   data_type_t*return_type,
					   const vector<pform_tf_port_t>*ports)
{
	  if (!is_pure)
		return;

	  bool invalid = dynamic_cast<const void_type_t*>(return_type) != 0;
	  for (size_t idx = 0; ports && idx < ports->size(); idx += 1) {
		PWire*port = ports->at(idx).port;
		if (port && (port->get_port_type() == NetNet::POUTPUT
			     || port->get_port_type() == NetNet::PINOUT))
		      invalid = true;
	  }
	  if (invalid)
		yyerror(loc, "error: A pure DPI function must be nonvoid and have no output or inout arguments (IEEE 1800-2017/2023 35.5.2).");
}

/* IEEE 1800-2017/2023 35.5.4 requires a diagnostic for the deprecated
 * DPI spec string and specifies the compatibility information it contains. */
/* IEEE 1800-2017/2023 10.9 Syntax 10-5 and Annex A.6.7.1 require at least
 * one member expression in an assignment pattern. Keep the memberless node
 * so parsing can recover, but diagnose the replicated '{N{}} form. A plain
 * memberless '{} is accepted for compatibility with stock UVM. */
static void pform_check_empty_assignment_pattern_(const struct vlltype&loc)
{
      if (generation_flag < GN_VER2017)
	    return;
      if (gn_commercial_unsafe_flag) {
	    yywarn(loc, "warning: An assignment pattern must have at least one "
		   "member (IEEE 1800-2017/2023 10.9); accepted only under "
		   "-gcommercial-unsafe.");
	    return;
      }
      yyerror(loc, "error: An assignment pattern must have at least one "
	      "member (IEEE 1800-2017/2023 10.9).");
}

static void pform_check_deprecated_dpi_spec_(const struct vlltype&loc,
					     const char*spec)
{
	  if (spec && strcmp(spec, "DPI") == 0) {
		cerr << loc << ": warning: \"DPI\" is deprecated and should be replaced "
			  "with \"DPI-C\". Use of the \"DPI-C\" string may require "
			  "changes in the DPI application's C code. (IEEE 1800-2017/2023 35.5.4)."
		     << endl;
		warn_count += 1;
	  }
}

/* IEEE 1800-2017/2023 35.4 requires every declaration of a linkage name
 * to use the same DPI version string syntax. */
static map<string, pair<bool, string> > dpi_linkage_versions_;
static void pform_check_dpi_linkage_version_(const struct vlltype&loc,
					     const char*name,
					     const char*spec)
{
	  if (!name || !spec) return;
	  bool legacy = strcmp(spec, "DPI") == 0;
	  map<string, pair<bool, string> >::iterator it =
		dpi_linkage_versions_.find(name);
	  if (it == dpi_linkage_versions_.end()) {
		dpi_linkage_versions_[name] = make_pair(legacy, string(spec));
		return;
	  }
	  if (it->second.first != legacy)
		yyerror(loc, "error: DPI linkage identifier '%s' uses both \"%s\" "
			"and \"%s\" version string syntax (IEEE 1800-2017/2023 35.4).",
			name, it->second.second.c_str(), spec);
}

/* IEEE 1800-2023 8.3 note 25 limits dynamic method override specifiers to
 * methods declared in non-interface classes. */
static void pform_check_method_override_interface_class_(const struct vlltype&loc)
{
	  for (LexicalScope* scope = pform_peek_scope(); scope;
	       scope = scope->parent_scope()) {
		PClass* class_scope = dynamic_cast<PClass*>(scope);
		if (!class_scope)
		      continue;
		if (class_scope->type && class_scope->type->interface_class)
		      yyerror(loc, "error: Method override specifiers are not allowed in an interface class (IEEE 1800-2023 8.3).");
		break;
	  }
}

/* IEEE 1800-2017/2023 35.5.4 requires each DPI import linkage name,
 * including the default SystemVerilog name, to be a C identifier. */
static void pform_check_dpi_import_c_identifier_(const struct vlltype&loc,
						 const char*name)
{
	  if (!name || !((*name >= 'A' && *name <= 'Z')
			 || (*name >= 'a' && *name <= 'z') || *name == '_')) {
		yyerror(loc, "error: DPI import linkage identifier '%s' does not "
			"conform to C identifier syntax (IEEE 1800-2017/2023 35.5.4).",
			name ? name : "");
		return;
	  }
	  for (const char*ch = name + 1; *ch; ++ch) {
		if (!((*ch >= 'A' && *ch <= 'Z') || (*ch >= 'a' && *ch <= 'z')
		      || (*ch >= '0' && *ch <= '9') || *ch == '_')) {
		      yyerror(loc, "error: DPI import linkage identifier '%s' does not "
			      "conform to C identifier syntax (IEEE 1800-2017/2023 35.5.4).",
			      name);
		      return;
		}
	  }
}

/* Port declaration lists use this structure for context. */
static struct {
      NetNet::Type port_net_type;
      NetNet::PortType port_type;
      data_type_t* data_type;
      nettype_t* user_nettype;
      bool interconnect;
      bool is_const;
      bool is_ref_static;
      bool event_type;
      Module::port_t::AssertionKind assertion_kind;
} port_declaration_context = {
	NetNet::NONE, NetNet::NOT_A_PORT, 0, nullptr, false, false, false, false,
	Module::port_t::AssertionKind::NONE
};

/* Modport port declaration lists use this structure for context. */
enum modport_port_type_t { MP_NONE, MP_SIMPLE, MP_TF, MP_CLOCKING };
static struct {
      modport_port_type_t type;
      union {
	    NetNet::PortType direction;
	    bool is_import;
      };
} last_modport_port = { MP_NONE, {NetNet::NOT_A_PORT}};

/* The task and function rules need to briefly hold the pointer to the
   task/function that is currently in progress. */
static PTask* current_task = 0;
static PFunction* current_function = 0;

static unsigned unnamed_tf_port_index;

static void start_tf_port_list()
{
      port_declaration_context.port_type = gn_system_verilog()
	    ? NetNet::PINPUT : NetNet::PIMPLICIT;
      port_declaration_context.data_type = nullptr;
      port_declaration_context.is_const = false;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = false;
      unnamed_tf_port_index = 0;
}

static bool in_tf_prototype()
{
      if (pform_in_modport_tf_prototype())
	    return true;
      const PTaskFunc*tf = current_function
	    ? static_cast<PTaskFunc*>(current_function) : current_task;
      if (!tf)
	    return false;
      return tf->is_extern_prototype() || tf->is_extern_forkjoin_task()
	    || tf->is_pure_method() || tf->is_dpi_import()
	    || (tf->is_extern_method_declaration()
		&& tf->pscope_name() != perm_string::literal("new"));
}

static std::vector<pform_tf_port_t>*make_unnamed_tf_port(
      const YYLTYPE&loc,
      pform_tf_port_direction_t spec = {NetNet::PIMPLICIT, false, false},
      data_type_t*type = nullptr,
      bool is_event = false)
{
      if (!in_tf_prototype())
	    yyerror(loc, "error: Missing task/function port name.");

      if (spec.direction == NetNet::PIMPLICIT) {
	    spec.direction = port_declaration_context.port_type;
	    spec.is_const = port_declaration_context.is_const;
	    spec.is_ref_static = port_declaration_context.is_ref_static;
	    if (!type && !is_event) {
		  type = port_declaration_context.data_type;
		  is_event = port_declaration_context.event_type;
	    }
      }
      if (spec.direction == NetNet::PIMPLICIT)
	    spec.direction = NetNet::PINPUT;
      if (is_event && spec.direction != NetNet::PINPUT) {
	    yyerror(loc, "error: An event task/function formal must have input direction.");
	    spec = {NetNet::PINPUT, false, false};
      }
      if (!type && !is_event) {
	    type = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	    FILE_NAME(type, loc);
      }
      port_declaration_context.port_type = spec.direction;
      port_declaration_context.data_type = type;
      port_declaration_context.is_const = spec.is_const;
      port_declaration_context.is_ref_static = spec.is_ref_static;
      port_declaration_context.event_type = is_event;

      // Even an escaped source identifier cannot contain a space.
      std::string name = "$ivl tf arg " + std::to_string(unnamed_tf_port_index++);
      auto*ports = new std::list<pform_port_t>;
      ports->emplace_back(pform_ident_t{lex_strings.make(name.c_str()),
				       loc.lexical_pos}, nullptr, nullptr);
      auto*result = pform_make_task_ports(loc, spec.direction, type, ports,
					 false, spec.is_const, spec.is_ref_static,
					 is_event);
      result->front().unnamed = true;
      return result;
}

static std::vector<pform_tf_port_t>*append_tf_ports(
      std::vector<pform_tf_port_t>*ports, std::vector<pform_tf_port_t>*more)
{
      if (!ports)
	    return more;
      if (more) {
	    ports->insert(ports->end(), more->begin(), more->end());
	    delete more;
      }
      return ports;
}

static PFunction* pending_cross_outer_function_ = nullptr;
static typedef_t* pending_cross_value_typedef_ = nullptr;
static typedef_t* pending_cross_queue_typedef_ = nullptr;
static bool pending_cross_scope_active_ = false;

/* I1 (Phase 62g): accumulator for cross declarations seen during the
   current covergroup parse.  cross_item rules append here; the enclosing
   covergroup action moves them to the pform_covergroup_t.  Non-static
   so pform_pclass.cc can drain it. */
std::vector<class_type_t::pform_cross_t> pending_crosses_;
/* M11: accumulators for covergroup-level and coverpoint-level option
   assignments (option.name = expr / type_option.name = expr) and for
   named cross-body bins.  Drained by the enclosing grammar actions. */
std::map<perm_string, PExpr*> pending_cg_options_;
static std::map<perm_string, PExpr*> pending_cp_options_;
static std::vector<class_type_t::pform_cross_t::cross_bin_t> pending_cross_bins_;
static uint64_t pending_cross_expr_serial_ = 0;
static uint64_t pending_cross_scope_serial_ = 0;
static struct_type_t* pending_cross_value_type_ = nullptr;
static std::vector<perm_string>* pending_cg_ctor_names_ = nullptr;
static std::vector<data_type_t*>* pending_cg_ctor_types_ = nullptr;
static std::vector<bool>* pending_cg_ctor_is_ref_ = nullptr;
static std::vector<PExpr*>* pending_cg_ctor_defaults_ = nullptr;

/* IEEE 1800-2017 19.6.1 gives each cross body an implicit CrossValType
 * (one field per cross item) and CrossQueueType. Keep their typedefs in a
 * lexical scope local to this cross so helper functions can use the names. */
static void pform_cross_scope_begin_(const struct vlltype&loc,
				     const std::list<class_type_t::pform_cross_t::item_t>&items)
{
	  pending_cross_outer_function_ = current_function;
	  pending_cross_scope_active_ = true;
	  char scope_name[64];
	  snprintf(scope_name, sizeof scope_name, "$__ivl_cross_scope_%llu",
		   static_cast<unsigned long long>(pending_cross_scope_serial_++));
	  pform_push_block_scope(loc, scope_name, PBlock::BL_SEQ);

	  struct_type_t*value_type = new struct_type_t;
	  FILE_NAME(value_type, loc);
	  value_type->packed_flag = false;
	  value_type->signed_flag = false;
	  value_type->union_flag = false;
	  value_type->members.reset(new std::list<struct_member_t*>);
	  for (const auto&item : items) {
		struct_member_t*member = new struct_member_t;
		FILE_NAME(member, loc);
		member->type.reset(new atom_type_t(atom_type_t::INT, true));
		FILE_NAME(member->type.get(), loc);
		member->names.reset(new std::list<decl_assignment_t*>);
		decl_assignment_t*name = new decl_assignment_t;
		name->name = pform_ident_t(item.label, loc.lexical_pos);
		member->names->push_back(name);
		value_type->members->push_back(member);
	  }
	  pending_cross_value_type_ = value_type;
	  pform_set_typedef(loc, lex_strings.make("CrossValType"), value_type, nullptr);
	  pending_cross_value_typedef_ = pform_test_type_identifier(loc, "CrossValType");
	  std::list<pform_range_t>*dims = new std::list<pform_range_t>;
	  PENull*queue_range = new PENull;
	  FILE_NAME(queue_range, loc);
	  dims->push_back(pform_range_t(queue_range, nullptr));
	  uarray_type_t*queue_type = new uarray_type_t(
		new typeref_t(pending_cross_value_typedef_), dims);
	  FILE_NAME(queue_type, loc);
	  pform_set_typedef(loc, lex_strings.make("CrossQueueType"),
			    queue_type, nullptr);
	  pending_cross_queue_typedef_ = pform_test_type_identifier(loc, "CrossQueueType");
}

static void pform_cross_bind_function_types_(PFunction*func)
{
	  if (!pending_cross_scope_active_ || !func)
		return;
	  pform_cross_register_function(func);
	  func->typedefs[pending_cross_value_typedef_->name] = pending_cross_value_typedef_;
	  func->typedefs[pending_cross_queue_typedef_->name] = pending_cross_queue_typedef_;
	  func->set_return_type_scope_local();
}

static void pform_cross_scope_end_()
{
	  pform_pop_scope();
	  current_function = pending_cross_outer_function_;
	  pending_cross_outer_function_ = nullptr;
	  pending_cross_value_typedef_ = nullptr;
	  pending_cross_queue_typedef_ = nullptr;
	  pending_cross_scope_active_ = false;
}

/* M13B: map a lexer edge-descriptor ("01", "0x", "z1", ...) to the
   PTimingCheck edge type. z transitions share the x codes (both are
   "unknown" to the 3-value checker encoding). */
static PTimingCheck::EdgeType edge_descriptor_type_(const char*text)
{
      char a = text[0];
      char b = text[1];
      if (a == '0') return (b == '1')? PTimingCheck::EDGE_01
	                             : PTimingCheck::EDGE_0X;
      if (a == '1') return (b == '0')? PTimingCheck::EDGE_10
	                             : PTimingCheck::EDGE_1X;
      return (b == '0')? PTimingCheck::EDGE_X0 : PTimingCheck::EDGE_X1;
}

/* M11: convert an inside_range_list into cov-bin [lo,hi] PExpr pairs. */
static void cov_bins_set_ranges_(class_type_t::pform_cov_bins_t*b,
                                 std::list<inside_range_t>*lst)
{
      if (!lst) return;
      for (auto& r : *lst) {
	    if (r.is_range) {
		  b->ranges.push_back(std::make_pair(r.lo, r.hi));
	    } else if (!r.is_range && r.hi) {
		  b->ranges.push_back(std::make_pair(r.hi, r.hi));
		  r.hi = nullptr;
	    }
      }
      delete lst;
}

/* Build one transition term without flattening its value-set alternatives.
 * This matters for repetition: `[1:3] [*2]' accepts every two-sample path
 * through the range, not only 1=>1, 2=>2, and 3=>3. */
static class_type_t::pform_cov_trans_term_t* cov_transition_term_(
      std::list<inside_range_t>*lst,
      class_type_t::pform_cov_trans_term_t::repeat_kind_t kind,
      PExpr*repeat_lo = nullptr, PExpr*repeat_hi = nullptr)
{
      auto*term = new class_type_t::pform_cov_trans_term_t();
      term->repeat_kind = kind;
      term->repeat_lo = repeat_lo;
      term->repeat_hi = repeat_hi;
      if (lst) {
	    for (auto&r : *lst) {
		  if (r.is_range)
			term->ranges.push_back(std::make_pair(r.lo, r.hi));
		  else if (!r.is_range && r.hi)
			term->ranges.push_back(std::make_pair(r.hi, r.hi));
	    }
	    delete lst;
      }
      return term;
}

/* M11: record an option.name / type_option.name assignment. */
static void cov_option_set_(std::map<perm_string, PExpr*>&dst,
                            const struct vlltype&loc,
                            char*obj, char*field, PExpr*val)
{
      if (strcmp(obj, "option") == 0) {
	    perm_string key = lex_strings.make(field);
	    if (dst.find(key) != dst.end()) {
		  yyerror(loc, "error: duplicate coverage option '%s'.", field);
		  delete val;
	    } else {
		  dst[key] = val;
	    }
      } else if (strcmp(obj, "type_option") == 0) {
	    std::string k = std::string("type_option.") + field;
	    perm_string key = lex_strings.make(k.c_str());
	    if (dst.find(key) != dst.end()) {
		  yyerror(loc, "error: duplicate coverage option '%s.%s'.",
			  obj, field);
		  delete val;
	    } else {
		  dst[key] = val;
	    }
      } else {
	    cerr << loc.get_fileline() << ": sorry: covergroup item '"
	         << obj << "." << field << " = ...' is not an option "
	         << "assignment; ignored." << endl;
	    delete val;
      }
      delete[] obj;
      delete[] field;
}

/* Preserve a covergroup constructor's port declaration. The PWire/type
   objects remain owned by the parse form; the covergroup keeps stable
   references just as `with function sample` already does. */
static void cov_capture_ctor_ports_(
      const struct vlltype&loc,
      const std::vector<pform_tf_port_t>*ports,
      std::vector<perm_string>*&names,
      std::vector<data_type_t*>*&types,
      std::vector<bool>*&is_ref,
      std::vector<PExpr*>*&defaults)
{
      if (!ports) return;
      names = new std::vector<perm_string>;
      types = new std::vector<data_type_t*>;
      is_ref = new std::vector<bool>;
      defaults = new std::vector<PExpr*>;
      for (const auto&port : *ports) {
	    if (!port.port) continue;
	    if (port.port->get_port_type() == NetNet::POUTPUT
		|| port.port->get_port_type() == NetNet::PINOUT)
		  yyerror(loc, "error: Covergroup constructor formal '%s' cannot "
			  "have output or inout direction (IEEE 1800 19.3).",
			  port.port->basename().operator const char*());
	    names->push_back(port.port->basename());
	    types->push_back(const_cast<data_type_t*>(port.port->data_type()));
	    is_ref->push_back(port.port->get_port_type() == NetNet::PREF);
	    defaults->push_back(port.defe);
      }
}
/* Set by the last completed class task/function declaration so that the
   outer class_item rule can mark it virtual when K_virtual is present. */
static PTaskFunc* recently_completed_class_method_ = 0;
static stack<PBlock*> current_block_stack;
static std::set<PBlock*> procedural_block_scopes;
static std::set<PBlock*> procedural_blocks_with_statements;
static stack<const PExpr*> current_case_match_subjects;

/* Some declarations are routed through statement_item because the existing
   block-item/statement grammar conflict resolves in that direction. Keep
   track of executable statements per procedural block so those declaration
   forms can still enforce IEEE 1800-2017/2023 6.21. */
static void pform_note_procedural_statement(void)
{
      if (current_block_stack.empty()) return;
      PBlock*block = current_block_stack.top();
      if (procedural_block_scopes.count(block))
	    procedural_blocks_with_statements.insert(block);
}

static void pform_check_statement_var_order(const struct vlltype&loc)
{
      if (current_block_stack.empty()) return;
      PBlock*block = current_block_stack.top();
      if (procedural_blocks_with_statements.count(block)) {
	    if (gn_commercial_unsafe_flag) {
		  cerr << loc.get_fileline() << ": warning: Variable declarations "
		       << "must precede statements in a procedural block "
		       << "(IEEE 1800-2017/2023 6.21); accepted under -gcommercial-unsafe."
		       << endl;
	    } else {
		  yyerror(loc, "error: Variable declarations must precede statements in a procedural block (IEEE 1800-2017/2023 6.21).");
	    }
      }
}

static void pform_make_statement_var(const struct vlltype&loc,
				     std::list<decl_assignment_t*>*assign_list,
				     data_type_t*data_type,
				     std::list<named_pexpr_t>*attr = 0,
				     bool is_const = false)
{
      pform_check_statement_var_order(loc);
      pform_make_var(loc, assign_list, data_type, attr, is_const);
}

/* A virtual-interface name used only as a class type-parameter default may
   remain unresolved until an actual specialization selects and uses it. Mark
   that exact parse context after the generic expression rule has produced its
   PETypename; ordinary virtual-interface declarations retain strict lookup. */
static void mark_lazy_virtual_interface_default_(PExpr*expr)
{
      PETypename*type_expr = dynamic_cast<PETypename*>(expr);
      if (!type_expr)
	    return;

      interface_type_t*interface_type =
	    dynamic_cast<interface_type_t*>(type_expr->get_type());
      if (interface_type)
	    interface_type->allow_unresolved = true;
}

/* Preserve procedural #1step until elaboration knows the design-wide
   precision. */
static PExpr* pform_one_step_delay_(const struct vlltype&loc)
{
      PEFNumber*delay = new PEFNumber(new verireal(0.0), true);
      FILE_NAME(delay, loc);
      return delay;
}

static PExpr* pform_tolerance_bound_(const struct vlltype&loc, PExpr*center,
				     PExpr*amount, bool relative,
				     bool high)
{
      PExpr*tolerance = amount;
      if (relative) {
	    PExpr*product = new PEBinary('*', center, amount);
	    FILE_NAME(product, loc);
	    tolerance = new PEBinary('/', product,
				      new PEFNumber(new verireal(100.0)));
	    FILE_NAME(tolerance, loc);
      }

      PECastType*cast = new PECastType(new type_reference_t(center),
					       tolerance, true);
      FILE_NAME(cast, loc);
      PExpr*low = new PEBinary('-', center, cast);
      PExpr*high_value = new PEBinary('+', center, cast);
      FILE_NAME(low, loc);
      FILE_NAME(high_value, loc);

      PExpr*ordered = new PETernary(
	    new PEBComp('L', low, high_value),
	    high ? high_value : low, high ? low : high_value);
      FILE_NAME(ordered, loc);
      /* IEEE 1800-2023 11.4.13 fixes the resulting range type to type(A). */
      PExpr*result = new PECastType(new type_reference_t(center), ordered);
      static_cast<PECastType*>(result)->set_tolerance_range();
      FILE_NAME(result, loc);
      return result;
}

static inside_range_t* pform_tolerance_range_(const struct vlltype&loc,
					      PExpr*center, PExpr*amount,
					      bool relative)
{
      inside_range_t*range = new inside_range_t;
      range->lo = pform_tolerance_bound_(loc, center, amount, relative, false);
      range->hi = pform_tolerance_bound_(loc, center, amount, relative, true);
      range->is_range = true;
      if (!sv_require_feature(range->lo, SVF_TOLERANCE_RANGE))
	    error_count += 1;
      return range;
}

/* The variable declaration rules need to know if a lifetime has been
   specified. */
static LexicalScope::lifetime_t var_lifetime;

/* Explicit automatic named events are supported where the enclosing
   procedural scope is automatic and therefore owns a per-activation
   frame. Static scopes cannot provide that frame for event storage yet. */
static void pform_check_event_lifetime(const struct vlltype&loc,
                                        LexicalScope::lifetime_t lifetime)
{
      if (lifetime != LexicalScope::AUTOMATIC)
	    return;

      for (LexicalScope*scope = pform_peek_scope() ; scope ;
	   scope = scope->parent_scope()) {
	    if (scope->default_lifetime == LexicalScope::AUTOMATIC)
		  return;
	    if (scope->default_lifetime == LexicalScope::STATIC)
		  break;
      }

      yyerror(loc, "sorry: automatic named events are not supported "
	      "inside a static scope. Use an automatic task or block, or "
	      "the default lifetime.");
}

/* Array method attributes are syntactically significant (IEEE 1800-2017
   Syntax 7-5 places them after the method name), but they do not alter the
   method-call semantics represented by the current parse form.  Discard the
   parsed attribute expressions as well as their container instead of leaking
   them when a call rule consumes attribute_instance_list. */
static void pform_discard_call_attributes(std::list<named_pexpr_t>*attributes)
{
      if (!attributes)
	    return;

      for (const named_pexpr_t&attribute : *attributes)
	    delete attribute.parm;
      delete attributes;
}

/* Parse-only carrier shared by expression- and statement-position array
   method calls that contain an attribute instance.  Sharing the token
   production lets the parser wait for the surrounding context before it
   chooses PECallFunction versus PCallTask, avoiding parallel ambiguous
   productions for the same Syntax 7-5 form. */
struct pform_attr_method_call_t {
      PExpr*receiver;
      pform_name_t*path;
      perm_string method;
      std::list<named_pexpr_t>*args;
      PExpr*with_expr;
};

static void pform_destroy_attr_method_call(pform_attr_method_call_t*call)
{
      if (!call)
	    return;
      delete call->receiver;
      delete call->path;
      if (call->args) {
	    for (const named_pexpr_t&arg : *call->args)
		  delete arg.parm;
	    delete call->args;
      }
      delete call->with_expr;
      delete call;
}

/* $printtimescale's $root form denotes the global simulation timescale,
   which has no VPI scope object. Keep that syntax out of general expression
   handling and lower it to a private runtime task. */
static PCallTask* pform_make_printtimescale_call(
      const struct vlltype&loc, std::list<named_pexpr_t>*args)
{
      perm_string task_name = perm_string::literal("$printtimescale");
      if (args->size() == 1 && args->front().parm) {
	    const PECallFunction*root =
		  dynamic_cast<const PECallFunction*>(args->front().parm);
	    if (root && root->receiver_expr() == nullptr
		&& root->path().package == nullptr
		&& root->path().size() == 1
		&& strcmp(root->path().back().name.str(), "$root") == 0
		&& root->get_parms().empty()) {
		  delete args->front().parm;
		  args->clear();
		  task_name = perm_string::literal("$ivl_printtimescale_root");
	    } else {
		  const PEIdent*unit =
			dynamic_cast<const PEIdent*>(args->front().parm);
		  if (unit && unit->path().package
		      && unit->path().size() == 1
		      && unit->path().back().name
			   == unit->path().package->pscope_name()
		      && strcmp(unit->path().package->pscope_name().str(),
				"$unit") == 0)
			task_name = perm_string::literal(
			      "$ivl_printtimescale_unit");
	    }
      }

      PCallTask*tmp = new PCallTask(task_name, *args);
      FILE_NAME(tmp, loc);
      delete args;
      return tmp;
}

/* IEEE 1800-2017 7.12: build a method-call expression for the
   keyword-named array methods (and/or/xor), which the generic
   function-call and with-clause rules cannot match.  args may be
   null (the paren-less with form); with_expr may be null (the plain
   call form).  Consumes path and args. */
static PECallFunction* pform_keyword_method_call(const struct vlltype&loc,
                                                 pform_name_t*path,
                                                 const char*method,
                                                 std::list<named_pexpr_t>*args,
                                                 PExpr*with_expr)
{
      path->push_back(name_component_t(lex_strings.make(method)));
      PECallFunction*tmp;
      if (args) {
            tmp = pform_make_call_function(loc, *path, *args);
            delete args;
      } else {
            std::list<named_pexpr_t> empty_args;
            tmp = pform_make_call_function(loc, *path, empty_args);
      }
      if (with_expr) {
            std::vector<PExpr*> wc;
            wc.push_back(with_expr);
            tmp->set_with_constraints(std::move(wc));
      }
      delete path;
      return tmp;
}

/* Build a method call on an arbitrary primary while retaining the existing
   hierarchical representation for PEIdent receivers.  This mirrors the
   ordinary expr_primary '.' IDENTIFIER call action and consumes receiver and
   args. */
static PECallFunction* pform_receiver_method_call(const struct vlltype&loc,
                                                  PExpr*receiver,
                                                  perm_string method,
                                                  std::list<named_pexpr_t>*args,
                                                  PExpr*with_expr)
{
      std::list<named_pexpr_t> empty_args;
      std::list<named_pexpr_t>&actual_args = args ? *args : empty_args;
      PECallFunction*tmp;
      PEIdent*id = dynamic_cast<PEIdent*>(receiver);
      if (id && !id->has_scoped_type_prefix()) {
            pform_scoped_name_t path = id->path();
            struct parmvalue_t*type_args = id->take_leading_type_args();
            path.name.push_back(name_component_t(method));
            tmp = path.package
                ? new PECallFunction(path.package, path.name, actual_args)
                : new PECallFunction(path.name, actual_args);
            tmp->set_leading_type_args(type_args);
            delete receiver;
      } else {
            tmp = new PECallFunction(receiver, method, actual_args);
      }
      FILE_NAME(tmp, loc);
      delete args;
      if (with_expr) {
            std::vector<PExpr*> wc;
            wc.push_back(with_expr);
            tmp->set_with_constraints(std::move(wc));
      }
      return tmp;
}

/* Statement-position sibling of pform_receiver_method_call.  The array
   locator methods are functions, but SystemVerilog permits their return value
   to be discarded as a subroutine-call statement. */
static PCallTask* pform_receiver_method_task(const struct vlltype&loc,
                                             PExpr*receiver,
                                             perm_string method,
                                             std::list<named_pexpr_t>*args,
                                             PExpr*with_expr)
{
      std::list<named_pexpr_t> empty_args;
      std::list<named_pexpr_t>&actual_args = args ? *args : empty_args;
      PCallTask*tmp;
      PEIdent*id = dynamic_cast<PEIdent*>(receiver);
      if (id) {
            struct parmvalue_t*type_args = id->take_leading_type_args();
            if (id->path().package) {
                  pform_name_t path = id->path().name;
                  path.push_back(name_component_t(method));
                  tmp = new PCallTask(id->path().package, path, actual_args);
            } else {
                  pform_name_t path = id->path().name;
                  path.push_back(name_component_t(method));
                  tmp = new PCallTask(path, actual_args);
            }
            tmp->set_leading_type_args(type_args);
            if (id->has_scoped_type_prefix())
                  tmp->set_scoped_type_prefix();
            delete receiver;
      } else {
            tmp = new PCallTask(receiver, method, actual_args);
      }
      FILE_NAME(tmp, loc);
      delete args;
      if (with_expr) {
            std::vector<PExpr*> wc;
            wc.push_back(with_expr);
            tmp->set_with_constraints(std::move(wc));
      }
      return tmp;
}

static PPackage* pform_self_package_scope(const pform_scoped_name_t&full)
{
      if (full.package || full.name.size() < 2
          || !full.name.front().index.empty())
            return 0;

      PPackage*enclosing_package = nullptr;
      bool shadowed_by_type = false;
      const perm_string head_name = full.name.front().name;
      for (LexicalScope*cur_scope = pform_peek_scope(); cur_scope;
           cur_scope = cur_scope->parent_scope()) {
            LexicalScope::typedef_map_t::const_iterator local_type =
                  cur_scope->typedefs.find(head_name);
            if (local_type != cur_scope->typedefs.end() && local_type->second)
                  shadowed_by_type = true;

            if (PScopeExtra*scopex = dynamic_cast<PScopeExtra*>(cur_scope)) {
                  std::map<perm_string,PClass*>::const_iterator local_class =
                        scopex->classes.find(head_name);
                  if (local_class != scopex->classes.end() && local_class->second)
                        shadowed_by_type = true;
            }

            std::map<perm_string,PPackage*>::const_iterator imported =
                  cur_scope->explicit_imports.find(head_name);
            if (imported != cur_scope->explicit_imports.end() && imported->second) {
                  LexicalScope::typedef_map_t::const_iterator imported_type =
                        imported->second->typedefs.find(head_name);
                  if (imported_type != imported->second->typedefs.end()
                      && imported_type->second)
                        shadowed_by_type = true;
            }

            PPackage*candidate = dynamic_cast<PPackage*>(cur_scope);
            if (candidate && candidate->pscope_name() == head_name) {
                  if (!shadowed_by_type)
                        enclosing_package = candidate;
                  break;
            }
      }
      return enclosing_package;
}

/* A recursive scoped carrier stores the type prefix, static property and
   following object members in one PEIdent so every l-value suffix retains
   specialization provenance.  Arbitrary-receiver method dispatch, however,
   needs the static property to elaborate first and then each object member
   to be walked from its resulting type.  Split that path at the static
   property boundary for method calls; a select on the static property stays
   on the root identifier. */
static PExpr* pform_scoped_method_receiver(const struct vlltype&loc,
                                           PEIdent*carrier)
{
      assert(carrier);
      const pform_scoped_name_t&full = carrier->path();

      /* While a package body is being parsed, its own name has not yet been
         entered in packages_by_name, so the lexer returns IDENTIFIER for a
         self-qualified reference such as p::q.push_back(v).  The shared
         class-scoped carrier consequently marks p::q as a type/property
         prefix.  Recover the enclosing package here before choosing the
         arbitrary-receiver representation.  The resulting unmarked,
         package-owned PEIdent follows the established hierarchical method
         path; explicit class specialization remains distinct because it
         carries leading type arguments. */
      if (carrier->has_scoped_type_prefix() && !carrier->leading_type_args()) {
            PPackage*enclosing_package = pform_self_package_scope(full);
            if (enclosing_package) {
                  pform_name_t package_path;
                  pform_name_t::const_iterator cur = full.name.begin();
                  ++cur;
                  for (; cur != full.name.end(); ++cur)
                        package_path.push_back(*cur);
                  PEIdent*package_ident = new PEIdent(
                        enclosing_package, package_path, loc.lexical_pos);
                  FILE_NAME(package_ident, loc);
                  delete carrier;
                  return package_ident;
            }
      }

      if (!carrier->has_scoped_type_prefix() || full.name.size() < 2)
            return carrier;

      pform_name_t::const_iterator cur = full.name.begin();
      pform_name_t root;
      root.push_back(*cur++);
      root.push_back(*cur++);

      /* PEMemberAccess currently represents a named member but not a select
         on that member. Keep the original all-in-one receiver for such a
         path; the common root-select and multi-hop named-member forms still
         take the exact typed route below. */
      for (pform_name_t::const_iterator check = cur;
           check != full.name.end(); ++check) {
            if (!check->index.empty())
                  return carrier;
      }

      PEIdent*root_expr = full.package
            ? new PEIdent(full.package, root, loc.lexical_pos)
            : new PEIdent(root, loc.lexical_pos);
      FILE_NAME(root_expr, loc);
      root_expr->set_leading_type_args(carrier->take_leading_type_args());
      root_expr->set_scoped_type_prefix();

      PExpr*receiver = root_expr;
      for (; cur != full.name.end(); ++cur) {
            PEMemberAccess*member = new PEMemberAccess(receiver, cur->name);
            FILE_NAME(member, loc);
            receiver = member;
      }
      delete carrier;
      return receiver;
}

/* Streaming concatenation (IEEE 1800-2017 11.4.14): the operand list
   {e1, e2, ...} concatenates left-to-right into one bit stream, so a
   multi-operand stream is represented as an ordinary concatenation.
   Consumes the list container (elements are reparented). */
static PExpr* pform_stream_operand(const struct vlltype&loc,
                                   std::list<PExpr*>*lst)
{
      if (lst == 0 || lst->empty()) {
	    delete lst;
	    return 0;
      }
      PExpr*res;
      if (lst->size() == 1) {
	    res = lst->front();
      } else {
	    PEConcat*cat = new PEConcat(*lst);
	    FILE_NAME(cat, loc);
	    res = cat;
      }
      delete lst;
      return res;
}

/* Streaming concatenation as an assignment target (IEEE 1800-2017
   11.4.14.4).  Rewrite
       {op N {l1, ..., lk}} = rhs;
   into
       {l1, ..., lk} = {op N {rhs}};
   with the right-hand PEStreaming marked lval-context so elaboration
   applies the unpack width rules (error when the source stream is
   narrower than the target; a wider source is consumed from the
   left).  Handles blocking and nonblocking assignments. */
static Statement* pform_stream_lval_assign(const struct vlltype&loc,
                                           PEStreaming::direction_t dir,
                                           PExpr*slice_expr,
                                           data_type_t*slice_type,
                                           std::list<PExpr*>*lvals,
                                           PExpr*rhs,
                                           bool nonblock)
{
      bool ranged_lval = false;
      if (lvals) {
	    for (std::list<PExpr*>::const_iterator cur = lvals->begin();
		 cur != lvals->end(); ++cur) {
		  if (dynamic_cast<PEStreamWith*>(*cur)) {
			ranged_lval = true;
			break;
		  }
	    }
      }
      PExpr*lhs = pform_stream_operand(loc, lvals);
      if (lhs == 0) {
	    delete slice_expr;
	    delete slice_type;
	    delete rhs;
	    PBlock*noop = new PBlock(PBlock::BL_SEQ);
	    FILE_NAME(noop, loc);
	    return noop;
      }
      PEStreaming*rstream = new PEStreaming(dir, slice_expr, slice_type,
					    rhs, true, ranged_lval);
      FILE_NAME(rstream, loc);
      Statement*tmp;
      if (nonblock)
	    tmp = new PAssignNB(lhs, rstream);
      else
	    tmp = new PAssign(lhs, rstream);
      FILE_NAME(tmp, loc);
      return tmp;
}

static void check_in_gen_region(const struct vlltype &loc)
{
      if (in_gen_region) {
	    cerr << loc << ": error: generate/endgenerate regions cannot nest." << endl;
	    error_count += 1;
      }
      in_gen_region = true;
}

static pform_name_t* pform_create_this(void)
{
      name_component_t name (perm_string::literal(THIS_TOKEN));
      pform_name_t*res = new pform_name_t;
      res->push_back(name);
      return res;
}

static pform_name_t* pform_create_super(void)
{
      name_component_t name (perm_string::literal(SUPER_TOKEN));
      pform_name_t*res = new pform_name_t;
      res->push_back(name);
      return res;
}

/* The rules sometimes push attributes into a global context where
   sub-rules may grab them. This makes parser rules a little easier to
   write in some cases. */
static std::list<named_pexpr_t>*attributes_in_context = 0;

/* Attribute values are constant expressions, and IEEE 1800-2017/2023 5.12
   forbids an attribute instance anywhere inside one. */
static unsigned attribute_value_depth = 0;

static void pform_check_attribute_instance(const YYLTYPE&loc)
{
      if (attribute_value_depth)
	    yyerror(loc, "error: attribute instance is not allowed in an attribute value constant expression (IEEE 1800-2017/2023 5.12).");
}

/* Later version of bison (including 1.35) will not compile in stack
   extension if the output is compiled with C++ and either the YYSTYPE
   or YYLTYPE are provided by the source code. However, I can get the
   old behavior back by defining these symbols. */
# define YYSTYPE_IS_TRIVIAL 1
# define YYLTYPE_IS_TRIVIAL 1

/* Recent version of bison expect that the user supply a
   YYLLOC_DEFAULT macro that makes up a yylloc value from existing
   values. I need to supply an explicit version to account for the
   text field, that otherwise won't be copied.

   The YYLLOC_DEFAULT blends the file range for the tokens of Rhs
   rule, which has N tokens.
*/
# define YYLLOC_DEFAULT(Current, Rhs, N)  do {				\
      if (N) {							        \
	    (Current).first_line   = YYRHSLOC (Rhs, 1).first_line;	\
	    (Current).first_column = YYRHSLOC (Rhs, 1).first_column;	\
	    (Current).last_line    = YYRHSLOC (Rhs, N).last_line;	\
	    (Current).last_column  = YYRHSLOC (Rhs, N).last_column;	\
	    (Current).first_col    = YYRHSLOC (Rhs, 1).first_col;	\
	    (Current).last_col     = YYRHSLOC (Rhs, N).last_col;	\
	    (Current).source_start_line = 0;				\
	    (Current).lexical_pos  = YYRHSLOC (Rhs, 1).lexical_pos;	\
	    (Current).text         = YYRHSLOC (Rhs, 1).text;		\
      } else {								\
	    (Current).first_line   = YYRHSLOC (Rhs, 0).last_line;	\
	    (Current).first_column = YYRHSLOC (Rhs, 0).last_column;	\
	    (Current).last_line    = YYRHSLOC (Rhs, 0).last_line;	\
	    (Current).last_column  = YYRHSLOC (Rhs, 0).last_column;	\
	    (Current).first_col    = YYRHSLOC (Rhs, 0).last_col;	\
	    (Current).last_col     = YYRHSLOC (Rhs, 0).last_col;	\
	    (Current).source_start_line = 0;				\
	    (Current).lexical_pos  = YYRHSLOC (Rhs, 0).lexical_pos;	\
	    (Current).text         = YYRHSLOC (Rhs, 0).text;		\
      }									\
   } while (0)

/*
 * These are some common strength pairs that are used as defaults when
 * the user is not otherwise specific.
 */
static const struct str_pair_t pull_strength = { IVL_DR_PULL,  IVL_DR_PULL, false };
static const struct str_pair_t str_strength = { IVL_DR_STRONG, IVL_DR_STRONG, false };

static std::list<pform_port_t>* make_port_list(char*id, unsigned idn,
					       std::list<pform_range_t>*udims,
					       PExpr*expr)
{
      std::list<pform_port_t>*tmp = new std::list<pform_port_t>;
      pform_ident_t tmp_name = { lex_strings.make(id), idn };
      tmp->push_back(pform_port_t(tmp_name, udims, expr));
      delete[]id;
      return tmp;
}
static std::list<pform_port_t>* make_port_list(list<pform_port_t>*tmp,
					       char*id, unsigned idn,
					       std::list<pform_range_t>*udims,
					       PExpr*expr)
{
      pform_ident_t tmp_name = { lex_strings.make(id), idn };
      tmp->push_back(pform_port_t(tmp_name, udims, expr));
      delete[]id;
      return tmp;
}

static std::list<pform_ident_t>* list_from_identifier(char*id, unsigned idn)
{
      std::list<pform_ident_t>*tmp = new std::list<pform_ident_t>;
      tmp->push_back({ lex_strings.make(id), idn });
      delete[]id;
      return tmp;
}

static std::list<pform_ident_t>* list_from_identifier(list<pform_ident_t>*tmp,
                                                      char*id, unsigned idn)
{
      tmp->push_back({ lex_strings.make(id), idn });
      delete[]id;
      return tmp;
}

struct pending_class_param_t {
      perm_string name;
      bool is_type;
      data_type_t* data_type;
      PExpr* expr;
      std::list<pform_range_t>* udims;
      type_parameter_restriction_t restriction;
};

static std::vector<pending_class_param_t> pending_class_params;

static void clear_pending_class_params()
{
      std::set<data_type_t*>deleted_types;
      for (std::vector<pending_class_param_t>::iterator cur = pending_class_params.begin()
		 ; cur != pending_class_params.end() ; ++cur) {
	    if (cur->data_type && deleted_types.insert(cur->data_type).second)
		  delete cur->data_type;
	    delete cur->expr;
	    if (cur->udims) {
		  for (pform_range_t&dim : *cur->udims) {
			delete dim.first;
			delete dim.second;
		  }
		  delete cur->udims;
	    }
      }
      pending_class_params.clear();
}

static void delete_parmvalue_t(struct parmvalue_t*parms)
{
      if (!parms)
	    return;

      if (parms->by_order) {
	    for (list<PExpr*>::iterator cur = parms->by_order->begin()
		 ; cur != parms->by_order->end() ; ++cur)
		  delete *cur;
	    delete parms->by_order;
      }

      if (parms->by_name) {
	    for (list<named_pexpr_t>::iterator cur = parms->by_name->begin()
		 ; cur != parms->by_name->end() ; ++cur)
		  delete cur->parm;
	    delete parms->by_name;
      }

      delete parms;
}


/* A current package is not registered until its body has finished, so a
   self-qualified type cast reaches this action as a scoped PEIdent. Reuse the
   same scope resolution as a self-qualified method receiver and recover only
   an explicit two-component :: carrier. */
static PExpr* pform_self_package_type_cast(const struct vlltype&loc,
                                           PExpr*target, PExpr*base)
{
      PEIdent*ident = dynamic_cast<PEIdent*>(target);
      if (!ident || !ident->has_scoped_type_prefix()
          || ident->leading_type_args() || ident->path().size() != 2
          || !ident->path().name.back().index.empty())
            return 0;

      PPackage*package = pform_self_package_scope(ident->path());
      if (!package)
            return 0;

      typedef_t*type = pform_test_type_identifier(
            package, ident->path().name.back().name.str());
      if (!type)
            return 0;

      typeref_t*dtype = pform_make_type_reference(loc, type, package);
      PECastType*cast = new PECastType(dtype, base);
      FILE_NAME(cast, loc);
      delete target;
      return cast;
}

static PExpr* pform_unsafe_unary_chain(const YYLTYPE&loc, char outer,
				       char inner, PExpr*operand)
{
      if (!gn_commercial_unsafe_flag) {
	    yyerror(loc, "error: Operand of unary %c is not a primary "
		    "expression (accepted only under -gcommercial-unsafe).",
		    outer);
	    delete operand;
	    return 0;
      }
      PEUnary*tmp = new PEUnary(inner, operand);
      FILE_NAME(tmp, loc);
      PEUnary*res = new PEUnary(outer, tmp);
      FILE_NAME(res, loc);
      return res;
}

/* Follow the selected declaration through aliases. A second lookup by
   spelling can pick a different class when an alias or import shadows it. */
static PClass* class_scope_of_type(const typedef_t*type)
{
      std::set<const typedef_t*> seen;
      while (type && seen.insert(type).second) {
	    const data_type_t*definition = type->get_data_type();
	    if (auto*cls = dynamic_cast<const class_type_t*>(definition))
		  return cls->declaration_scope;
	    auto*alias = dynamic_cast<const typeref_t*>(definition);
	    type = alias ? alias->typedef_ref() : nullptr;
      }
      return nullptr;
}

static void retain_class_type_prefix(PEIdent*expr, typedef_t*type)
{
      expr->set_scoped_type_prefix();
      expr->set_scoped_type_binding(type, pform_package_for_unit_typedef(type));
}

static data_type_t* make_class_scoped_typeref(const YYLTYPE&class_loc,
					      const YYLTYPE&member_loc,
					      typedef_t*qualifier_type,
					      const char*member_name,
					      PPackage*package_scope = nullptr,
					      parmvalue_t*class_type_args = nullptr,
					      PEIdent*ambiguous_prefix = nullptr)
{
      perm_string member_key = lex_strings.make(member_name);

      if (!package_scope && !class_type_args && qualifier_type
          && (!ambiguous_prefix || !ambiguous_prefix->leading_type_args())
          && qualifier_type->name == perm_string::literal("process")
          && member_key == perm_string::literal("state")) {
            // Whitespace cannot occur in a user identifier, even escaped.
            data_type_t*type = new type_parameter_t(
                  perm_string::literal("process state"));
            FILE_NAME(type, member_loc);
            return type;
      }

      PClass*class_scope = class_scope_of_type(qualifier_type);
      if (!class_scope) {
	    if (!ambiguous_prefix)
		  yyerror(class_loc, "error: %s doesn't name a visible class.",
			  qualifier_type->name.str());
	    delete_parmvalue_t(class_type_args);
	    return nullptr;
      }

      typedef_t*type = nullptr;
      std::set<PClass*> seen;
      for (PClass*cur = class_scope; cur && seen.insert(cur).second;) {
	    auto member = cur->typedefs.find(member_key);
	    if (member != cur->typedefs.end()) {
		  type = member->second;
		  break;
	    }
	    auto*base = dynamic_cast<const typeref_t*>(cur->type->base_type.get());
	    cur = base ? class_scope_of_type(base->typedef_ref()) : nullptr;
      }
      if (!type) {
	    if (!ambiguous_prefix)
		  yyerror(member_loc, "error: %s doesn't name a type.", member_name);
	    delete_parmvalue_t(class_type_args);
	    return nullptr;
      }

      /* Keep the qualifier and its specialization separate from the selected
         member typedef, so C#(byte)::word_t resolves in the concrete class. */
      if (ambiguous_prefix)
	    class_type_args = ambiguous_prefix->take_leading_type_args();
      typeref_t*qualifier = pform_make_type_reference(
	    class_loc, qualifier_type, package_scope, class_type_args);
      class_scoped_typeref_t*tmp = new class_scoped_typeref_t(
	    type, class_scope, qualifier);
      FILE_NAME(tmp, member_loc);
      return tmp;
}

/* An ambiguous TYPE::member expression carries its token binding without
   checking it. Commit the type use only if the member names a typedef. */
static data_type_t* class_scoped_type_of_ident(const YYLTYPE&loc, PExpr*expr)
{
      PEIdent*id = dynamic_cast<PEIdent*>(expr);
      if (!id || !id->has_scoped_type_prefix())
	    return nullptr;
      const pform_scoped_name_t&path = id->path();
      if (path.name.size() != 2 || !path.name.front().index.empty()
	  || !path.name.back().index.empty())
	    return nullptr;

      typedef_t*qualifier = id->scoped_type_binding();
      if (!qualifier) {
	    const char*name = path.name.front().name.str();
	    qualifier = path.package ? pform_test_type_identifier(path.package, name)
				     : pform_test_type_identifier(loc, name);
      }
      return make_class_scoped_typeref(loc, loc, qualifier,
				       path.name.back().name.str(),
				       path.package, nullptr, id);
}

/* IEEE 1800-2017 6.18 permits an incomplete class prefix in a class-scoped
   type only when the reference is itself a typedef declaration. The member
   typedef is not in the class symbol table until the class definition is
   parsed, so retain its name and resolve it after the class becomes complete. */
static data_type_t* make_forward_class_scoped_typeref(
      const YYLTYPE&class_loc, const YYLTYPE&member_loc,
      typedef_t*qualifier_type, const char*member_name)
{
      if (!qualifier_type ||
          (qualifier_type->get_basic_type() != typedef_t::CLASS &&
           qualifier_type->get_basic_type() != typedef_t::ANY)
          || qualifier_type->get_data_type())
            return nullptr;

      typeref_t*qualifier = pform_make_type_reference(class_loc, qualifier_type);
      class_scoped_typeref_t*result = new class_scoped_typeref_t(
            nullptr, nullptr, qualifier, lex_strings.make(member_name));
      FILE_NAME(result, member_loc);
      return result;
}

static char* dup_cstr(const char*txt)
{
      return strcpy(new char[strlen(txt)+1], txt);
}

/* IEEE 1800-2017/2023 19.3 Syntax 19-1: a block event expression may
   name the beginning or end of a class method, spelled with the class
   qualifier (C::m, pkg::C::m). Keep the qualifier as a leading name
   component so the covergroup elaborator can resolve the qualified
   method with the scoped subroutine lookup. */
static PEIdent* pform_make_block_event_method_ident(const YYLTYPE&loc,
                                                    data_type_t*qualifier,
                                                    char*method)
{
      perm_string method_name = lex_strings.make(method);
      delete[]method;
      typeref_t*qualifier_ref = dynamic_cast<typeref_t*>(qualifier);
      typedef_t*qualifier_type = qualifier_ref ? qualifier_ref->typedef_ref()
					       : 0;
      PPackage*package = qualifier_ref
            ? dynamic_cast<PPackage*>(qualifier_ref->scope_ref()) : 0;
      delete qualifier;
      if (!qualifier_type) {
            std::cerr << loc << ": error: block event target `"
                      << method_name << "' does not name a class "
                      << "method; the qualifier must be a class "
                      << "type name." << std::endl;
            error_count += 1;
            return new PEIdent(method_name, loc.lexical_pos);
      }
      pform_name_t path;
      path.push_back(name_component_t(qualifier_type->name));
      path.push_back(name_component_t(method_name));
      PEIdent*id = package
            ? new PEIdent(package, path, loc.lexical_pos)
            : new PEIdent(path, loc.lexical_pos);
      FILE_NAME(id, loc);
      return id;
}

template <class T> void append(vector<T>&out, const std::vector<T>&in)
{
      for (size_t idx = 0 ; idx < in.size() ; idx += 1)
	    out.push_back(in[idx]);
}

static unsigned foreach_block_counter = 0;

static PBlock* pform_start_foreach_scope(const struct vlltype&loc,
					 char*source_label)
{
      char generated_name[64];
      const char*block_name = source_label;
      if (!block_name) {
	    snprintf(generated_name, sizeof generated_name,
		     "$ivl_foreach%u", foreach_block_counter);
	    foreach_block_counter += 1;
	    block_name = generated_name;
      }

      PBlock*block = pform_push_block_scope(loc, block_name, PBlock::BL_SEQ);
      block->vpi_foreach_scope();
      block->vpi_block_frame();
      current_block_stack.push(block);
      delete[] source_label;
      return block;
}

static void recover_stale_function_scope(const YYLTYPE&loc)
{
      if (current_function == 0)
	    return;
	  if (current_function == pending_cross_outer_function_) {
	    current_function = 0;
	    return;
	  }
      cerr << loc << ": warning: recovering stale function parse state." << endl;
      warn_count += 1;
	  pform_pop_scope();
      current_function = 0;
}

static unsigned inline_constraint_depth = 0;

static void check_local_scope_qualifier(const YYLTYPE&loc)
{
      if (inline_constraint_depth == 0)
	    yyerror(loc, "error: local:: may only appear in an inline constraint block (IEEE 1800 18.7.1).");
}

void reset_parser_file_state(void)
{
      pform_cross_reset_visibility();
      while (!current_block_stack.empty()) {
	    current_block_stack.pop();
	    pform_pop_scope();
      }

      if (current_task) {
	    pform_pop_scope();
	    current_task = 0;
      }

      if (current_function) {
	    pform_pop_scope();
	    current_function = 0;
      }

      var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      param_data_type = 0;
      param_is_local = false;
      param_is_type = false;
      in_gen_region = false;
      specparam_active_range = 0;
      attributes_in_context = 0;
      attribute_value_depth = 0;
      inline_constraint_depth = 0;
      port_declaration_context.port_net_type = NetNet::NONE;
      port_declaration_context.port_type = NetNet::NOT_A_PORT;
      port_declaration_context.data_type = 0;
      port_declaration_context.user_nettype = nullptr;
      port_declaration_context.interconnect = false;
      port_declaration_context.is_const = false;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = false;
      port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;
      last_modport_port.type = MP_NONE;
      last_modport_port.direction = NetNet::NOT_A_PORT;
      lex_in_package_scope(0);
}

static Statement* append_for_step_stmt(const YYLTYPE&loc, Statement*lhs, Statement*rhs)
{
      if (!lhs)
	    return rhs;
      if (!rhs)
	    return lhs;

      PBlock*tmp = new PBlock(PBlock::BL_SEQ);
      FILE_NAME(tmp, loc);
      vector<Statement*>stmts(2);
      stmts[0] = lhs;
      stmts[1] = rhs;
      tmp->set_statement(stmts);
      return tmp;
}

/*
 * The parser parses an empty argument list as an argument list with an single
 * empty argument. Fix this up here and replace it with an empty list.
 */
static void argument_list_fixup(list<named_pexpr_t> *lst)
{
      if (lst->size() == 1 && lst->front().name.nil() && !lst->front().parm)
	    lst->clear();
}

/*
 * This is a shorthand for making a PECallFunction that takes a single
 * arg. This is used by some of the code that detects built-ins.
 */
static PECallFunction*make_call_function(perm_string tn, PExpr*arg)
{
      std::vector<named_pexpr_t> parms(1);
      parms[0].parm = arg;
      parms[0].set_line(*arg);
      PECallFunction*tmp = new PECallFunction(tn, parms);
      return tmp;
}

static PECallFunction*make_call_function(perm_string tn, PExpr*arg1, PExpr*arg2)
{
      std::vector<named_pexpr_t> parms(2);
      parms[0].parm = arg1;
      parms[0].set_line(*arg1);
      parms[1].parm = arg2;
      parms[1].set_line(*arg2);
      PECallFunction*tmp = new PECallFunction(tn, parms);
      return tmp;
}

static std::list<named_pexpr_t>* make_named_numbers(const struct vlltype &loc,
						    perm_string name,
						    long first, long last,
						    PExpr *val = nullptr)
{
      std::list<named_pexpr_t>*lst = new std::list<named_pexpr_t>;
      named_pexpr_t tmp;
	// We are counting up.
      if (first <= last) {
	    for (long idx = first ; idx <= last ; idx += 1) {
		  ostringstream buf;
		  buf << name.str() << idx << ends;
		  tmp.name = lex_strings.make(buf.str());
		  tmp.parm = val;
		  FILE_NAME(&tmp, loc);
		  val = 0;
		  lst->push_back(tmp);
	    }
	// We are counting down.
      } else {
	    for (long idx = first ; idx >= last ; idx -= 1) {
		  ostringstream buf;
		  buf << name.str() << idx << ends;
		  tmp.name = lex_strings.make(buf.str());
		  tmp.parm = val;
		  FILE_NAME(&tmp, loc);
		  val = 0;
		  lst->push_back(tmp);
	    }
      }
      return lst;
}

static std::list<named_pexpr_t>* make_named_number(const struct vlltype &loc,
						   perm_string name,
						   PExpr *val = nullptr)
{
      std::list<named_pexpr_t>*lst = new std::list<named_pexpr_t>;
      named_pexpr_t tmp;
      tmp.name = name;
      tmp.parm = val;
      FILE_NAME(&tmp, loc);
      lst->push_back(tmp);
      return lst;
}

static long check_enum_seq_value(const YYLTYPE&loc, const verinum *arg, bool zero_ok)
{
      long value = 1;
	// We can never have an undefined value in an enumeration name
	// declaration sequence.
      if (! arg->is_defined()) {
	    yyerror(loc, "error: Undefined value used in enum name sequence.");
	// We can never have a negative value in an enumeration name
	// declaration sequence.
      } else if (arg->is_negative()) {
	    yyerror(loc, "error: Negative value used in enum name sequence.");
      } else {
	    value = arg->as_ulong();
	      // We cannot have a zero enumeration name declaration count.
	    if (! zero_ok && (value == 0)) {
		  yyerror(loc, "error: Zero count used in enum name sequence.");
		  value = 1;
	    }
      }
      return value;
}

static void check_end_label(const struct vlltype&loc, const char *type,
			    const char *begin, const char *end)
{
      if (!end)
	    return;

      if (!begin)
	    yyerror(loc, "error: Unnamed %s must not have end label.", type);
      else if (strcmp(begin, end) != 0)
	    yyerror(loc, "error: %s end label `%s` doesn't match %s name"
	                 " `%s`.", type, end, type, begin);

      if (!gn_system_verilog())
	    yyerror(loc, "error: %s end label requires SystemVerilog.", type);

      delete[] end;
}

static void check_for_loop(const struct vlltype&loc, const PExpr*init,
			   const PExpr*cond, const Statement*step)
{
      if (generation_flag >= GN_VER2012)
	    return;

      if (!init)
	    yyerror(loc, "error: null for-loop initialization requires "
                         "SystemVerilog 2012 or later.");
      if (!cond)
	    yyerror(loc, "error: null for-loop termination requires "
                         "SystemVerilog 2012 or later.");
      if (!step)
	    yyerror(loc, "error: null for-loop step requires "
                         "SystemVerilog 2012 or later.");
}

/* A declaring for-loop creates an implicit block (IEEE 1800-2017/2023
   12.7.1). It is unnamed unless the source statement has a label. Passing a
   null name is important: pform_push_block_scope then gives the internal
   scope a unique implementation name without publishing it in the parent's
   user-visible symbol table. */
static PBlock* pform_push_for_variable_scope(const struct vlltype&loc,
					      const char*source_label)
{
      PBlock*block = pform_push_block_scope(loc, source_label, PBlock::BL_SEQ);
      block->vpi_block_frame();
      return block;
}

static void pform_make_for_variable_group(
      const struct vlltype&loc, list<decl_assignment_t*>*assign_list,
      data_type_t*data_type)
{
      pform_set_var_lifetime(IVL_VLT_AUTOMATIC);
      pform_make_var(loc, assign_list, data_type);
      pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
}

enum for_initialization_kind_t {
      FOR_INIT_PENDING,
      FOR_INIT_DECLARATION,
      FOR_INIT_ASSIGNMENT,
      FOR_INIT_SCOPED_ASSIGNMENT,
      FOR_INIT_EMPTY
};

struct parser_block_scope_t {
      PBlock*block;
      LexicalScope*parent_scope;
      size_t block_stack_depth;
      bool active;
};

void pform_release_pattern_scope(parser_block_scope_t*scope)
{
      if (!scope) return;
      scope->active = false;
      scope->block = nullptr;
      delete scope;
}

static parser_block_scope_t* pform_start_pattern_scope(
      const struct vlltype&loc, const PExpr*subject,
      const PMatchPattern*pattern, bool expression_subject)
{
      parser_block_scope_t*scope = new parser_block_scope_t;
      scope->parent_scope = pform_peek_scope();
      scope->block_stack_depth = current_block_stack.size();
      scope->block = pform_pattern_push_scope(
            loc, subject, pattern, expression_subject);
      scope->active = true;
      return scope;
}

struct for_variable_scope_t : parser_block_scope_t {
      struct vlltype loc;
      PExpr*lvalue;
      PExpr*initialization;
      PExpr*condition;
      Statement*step;
      for_initialization_kind_t kind;
      bool source_named;
};

static void pform_unwind_parser_block_scope(parser_block_scope_t*scope)
{
      if (!scope || !scope->active)
	    return;

      bool inside = false;
      for (LexicalScope*cur = pform_peek_scope(); cur;
	   cur = cur->parent_scope()) {
	    if (cur == scope->block) {
		  inside = true;
		  break;
	    }
      }

      if (inside) {
	    while (pform_peek_scope() != scope->parent_scope)
		  pform_pop_scope();
      }

      while (current_block_stack.size() > scope->block_stack_depth)
	    current_block_stack.pop();
      scope->active = false;
}

static void pform_delete_abandoned_parser_block(parser_block_scope_t*scope)
{
      if (!scope || !scope->block)
	    return;

      /* Named blocks are borrowed through local_symbols while their owning
         statement tree retains the PBlock. A discarded parser guard has no
         statement-tree owner, so remove exactly its entry before deleting
         it. Unnamed implicit blocks were never inserted and simply miss. */
      if (scope->parent_scope) {
	    perm_string name = scope->block->pscope_name();
	    auto found = scope->parent_scope->local_symbols.find(name);
	    if (found != scope->parent_scope->local_symbols.end()
		&& found->second == scope->block)
		  scope->parent_scope->local_symbols.erase(found);
      }

      delete scope->block;
      scope->block = nullptr;
}

static void pform_destroy_pattern_clause(cond_clause_t*clause)
{
      if (!clause) return;
      if (clause->scope) {
	    if (clause->scope->active)
		  pform_unwind_parser_block_scope(clause->scope);
	    pform_delete_abandoned_parser_block(clause->scope);
	    delete clause->scope;
	    clause->scope = nullptr;
      }
      delete clause->cond;
      delete clause;
}

static void pform_destroy_pattern_clauses(
      std::vector<cond_clause_t*>*clauses)
{
      if (!clauses) return;
      for (size_t idx = clauses->size() ; idx > 0 ; idx -= 1)
	    pform_destroy_pattern_clause((*clauses)[idx - 1]);
      delete clauses;
}

static cond_clause_t* pform_statement_match(const struct vlltype&loc,
                                            PExpr*subject,
                                            PMatchPattern*pattern)
{
      pform_requires_sv(loc, "pattern-matching conditional");
      PEMatches*condition = new PEMatches(subject, pattern, NetCase::EQ);
      FILE_NAME(condition, loc);
      cond_clause_t*clause = new cond_clause_t;
      clause->cond = condition;
      clause->scope = pform_start_pattern_scope(
            loc, subject, pattern, true);
      clause->block = clause->scope->block;
      return clause;
}

static cond_clause_t* pform_boolean_clause(PExpr*expr)
{
      cond_clause_t*clause = new cond_clause_t;
      clause->cond = expr;
      return clause;
}

static PExpr* pform_finish_cond_predicate(const struct vlltype&loc,
					  std::vector<cond_clause_t*>*clauses)
{
      bool has_pattern = false;
      for (auto it = clauses->rbegin(); it != clauses->rend(); ++it) {
	    cond_clause_t*clause = *it;
	    if (clause->scope) {
		  assert(clause->scope->active);
		  assert(pform_peek_scope() == clause->block);
		  pform_pop_scope();
		  pform_release_pattern_scope(clause->scope);
		  clause->scope = nullptr;
		  has_pattern = true;
	    }
      }

      PExpr*condition = nullptr;
      if (has_pattern) {
	    PECondPredicate*cp = new PECondPredicate(std::move(*clauses));
	    FILE_NAME(cp, loc);
	    condition = cp;
      } else {
	    for (cond_clause_t*clause : *clauses) {
		  if (condition) {
			PEBLogic*both = new PEBLogic('a', condition,
							 clause->cond);
			FILE_NAME(both, loc);
			condition = both;
		  } else {
			condition = clause->cond;
		  }
		  delete clause;
	    }
      }
      delete clauses;
      return condition;
}

/* IEEE 1800-2017/2023 12.6.1: a case-matches item's pattern scope opens
   before its filter and statement parse. Carry it in a typed midrule so a
   syntax error that discards the item also closes and frees the scope. */
static parser_block_scope_t* pform_start_case_match_item(
      const struct vlltype&loc, PMatchPattern*pattern)
{
      assert(!current_case_match_subjects.empty());
      parser_block_scope_t*scope = new parser_block_scope_t;
      scope->parent_scope = pform_peek_scope();
      scope->block_stack_depth = current_block_stack.size();
      scope->block = pform_pattern_push_scope(
	    loc, current_case_match_subjects.top(), pattern, true);
      scope->active = true;
      return scope;
}

static void pform_destroy_case_match_item(parser_block_scope_t*scope)
{
      if (!scope) return;
      pform_unwind_parser_block_scope(scope);
      pform_delete_abandoned_parser_block(scope);
      delete scope;
}

/* The case-matches subject guard pops its subject if error recovery
   discards the case statement before its items are reduced. */
static void pform_pop_case_match_subject(const PExpr*subject)
{
      assert(!current_case_match_subjects.empty()
	     && current_case_match_subjects.top() == subject);
      current_case_match_subjects.pop();
}

/* Procedural blocks own their scope until their statement is reduced. The
   named parser carrier is destroyed if error recovery discards that block. */
struct procedural_block_scope_t : parser_block_scope_t {
      char*label;
};

static procedural_block_scope_t* pform_start_procedural_block(
      const struct vlltype&loc, char*label, PBlock::BL_TYPE kind)
{
      auto*scope = new procedural_block_scope_t;
      scope->parent_scope = pform_peek_scope();
      scope->block_stack_depth = current_block_stack.size();
      scope->label = label;
      scope->block = pform_push_block_scope(loc, label, kind);
      if (label && kind == PBlock::BL_SEQ)
            scope->block->vpi_block_frame();
      if (label && kind != PBlock::BL_SEQ)
            scope->block->vpi_fork_frame();
      procedural_block_scopes.insert(scope->block);
      current_block_stack.push(scope->block);
      scope->active = true;
      return scope;
}

static void pform_destroy_procedural_block(procedural_block_scope_t*scope)
{
      if (!scope) return;
      if (scope->block) {
	    procedural_block_scopes.erase(scope->block);
	    procedural_blocks_with_statements.erase(scope->block);
      }
      pform_unwind_parser_block_scope(scope);
      pform_delete_abandoned_parser_block(scope);
      delete[] scope->label;
      delete scope;
}

static PBlock* pform_finish_procedural_block(procedural_block_scope_t*scope)
{
      assert(scope && scope->active);
      assert(pform_peek_scope() == scope->block);
      assert(current_block_stack.size() == scope->block_stack_depth + 1);
      assert(current_block_stack.top() == scope->block);
      pform_unwind_parser_block_scope(scope);
      PBlock*block = scope->block;
      procedural_block_scopes.erase(block);
      procedural_blocks_with_statements.erase(block);
      scope->block = nullptr;
      return block;
}

/* A label on an ordinary procedural statement introduces the named block
   scope required by IEEE 1800-2017/2023 9.3.5. */
static Statement* pform_finish_labeled_statement(
      procedural_block_scope_t*scope, Statement*statement)
{
      PBlock*block = pform_finish_procedural_block(scope);
      if (statement) {
	    if (PBlock*expect = dynamic_cast<PBlock*>(statement)) {
		  if (expect->is_expect() && expect->expect_label().nil()) {
			expect->expect_label(block->pscope_name());
			block->forward_expect(expect);
		  }
	    }
	    std::vector<Statement*> statements(1, statement);
	    block->set_statement(statements);
      }
      pform_destroy_procedural_block(scope);
      return block;
}

/* A declaring for-loop must install its implicit scope before parsing the
   body, so use a typed midrule guard. Bison invokes its destructor while
   discarding a malformed loop, which prevents that scope from leaking into
   the following source (and leaves reset_parser_file_state as the fallback
   for a malformed nested block that is still above this one). */
static void pform_destroy_for_variable_scope(for_variable_scope_t*scope)
{
      if (!scope)
	    return;

      pform_unwind_parser_block_scope(scope);
      pform_delete_abandoned_parser_block(scope);

      delete scope->lvalue;
      delete scope->initialization;
      delete scope->condition;
      delete scope->step;
      delete scope;
}

static for_variable_scope_t* pform_start_for_loop_scope(
      const struct vlltype&for_loc, const char*source_label)
{
      for_variable_scope_t*scope = new for_variable_scope_t;
      scope->loc = for_loc;
      scope->parent_scope = pform_peek_scope();
      scope->block_stack_depth = current_block_stack.size();
      scope->lvalue = nullptr;
      scope->initialization = nullptr;
      scope->condition = nullptr;
      scope->step = nullptr;
      scope->kind = FOR_INIT_PENDING;
      scope->source_named = source_label != nullptr;
      scope->active = false;

      scope->block = pform_push_for_variable_scope(for_loc, source_label);
      current_block_stack.push(scope->block);
      scope->active = true;
      return scope;
}

/* A class/package-scoped for-loop initializer can be either a declaration
   with packed dimensions (`C::nibble_t [1:0] v = ...') or an assignment to an
   indexed static member (`C#()::values[0] = ...'). Both spell
   <scope-prefix> `::' <name> `[' ... `]', so the grammar parses the bracket
   group once, through `dimensions', and only the token after it separates the
   two. This rebuilds the l-value form from that shared carrier. */
static PExpr* pform_make_for_scoped_indexed_lvalue(
      const struct vlltype&loc, const char*scope_name, const char*member_name,
      std::list<pform_range_t>*dims, parmvalue_t*type_args)
{
      pform_name_t hident;
      hident.push_back(name_component_t(lex_strings.make(scope_name)));

      name_component_t member(lex_strings.make(member_name));
      if (dims) {
	    for (pform_range_t&range : *dims) {
		  index_component_t index;
		  if (range.second) {
			index.sel = index_component_t::SEL_PART;
			index.msb = range.first;
			index.lsb = range.second;
		  } else {
			index.sel = index_component_t::SEL_BIT;
			index.msb = range.first;
			index.lsb = nullptr;
		  }
		  member.index.push_back(index);
	    }
	    delete dims;
      }
      hident.push_back(member);

      PEIdent*tmp = pform_new_ident(loc, hident);
      FILE_NAME(tmp, loc);
      if (type_args)
	    tmp->set_leading_type_args(type_args);
      tmp->set_scoped_type_prefix();
      return tmp;
}

static data_type_t* pform_make_for_identifier_type(
      const struct vlltype&loc, char*name)
{
      typedef_t*type = pform_test_type_identifier(loc, name);
      if (!type) {
	    /* Preserve the existing declaring-for treatment of a class handle
	       whose body has not yet been seen. If the name is not a legal
	       forward class type, the normal typedef machinery diagnoses it. */
	    pform_forward_typedef(loc, lex_strings.make(name), typedef_t::CLASS);
	    type = pform_test_type_identifier(loc, name);
      }

      data_type_t*res = nullptr;
      if (type) {
	    res = pform_make_type_reference(loc, type);
      } else {
	    yyerror(loc, "error: %s doesn't name a type.", name);
	      /* Keep error recovery structurally valid without silently accepting
	         the declaration: the hard diagnostic above remains counted. */
	    res = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	    FILE_NAME(res, loc);
      }
      delete[] name;
      return res;
}

static for_var_decl_t* pform_make_for_variable_declaration(
      data_type_t*type, char*name, PExpr*init, const struct vlltype&loc)
{
      /* This helper is used only for a syntactically typed initializer. A
         failed scoped-type lookup has already emitted its hard diagnostic,
         but still needs an owned placeholder here: null is reserved by the
         list carrier for a same-type continuation such as `int i=0, j=1'. */
      if (!type) {
	    type = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	    FILE_NAME(type, loc);
      }

      for_var_decl_t*decl = new for_var_decl_t;
      decl->type = type;
      decl->name = name;
      decl->init = init;
      decl->loc = loc;
      return decl;
}

static void pform_destroy_for_variable_declaration(for_var_decl_t*decl)
{
      if (!decl)
	    return;
      delete decl->type;
      delete[] decl->name;
      delete decl->init;
      delete decl;
}

static void pform_destroy_for_variable_declarations(
      std::vector<for_var_decl_t>*decls)
{
      if (!decls)
	    return;

      for (for_var_decl_t&decl : *decls) {
	    delete decl.type;
	    delete[] decl.name;
	    delete decl.init;
	    decl.type = nullptr;
	    decl.name = nullptr;
	    decl.init = nullptr;
      }
      delete decls;
}

/* Build the shared synthetic scope for a complete SystemVerilog
   for_variable_declaration list. Initializers stay attached to their
   declarations: that suppresses unpacked-struct member defaults when the
   source provides a whole-variable initializer, and it lets the existing
   block var-init machinery run them in lexical order in each automatic
   activation frame. */
static for_variable_scope_t* pform_install_for_variable_declarations(
      for_variable_scope_t*scope, std::vector<for_var_decl_t>*decls)
{
      assert(scope && scope->active && scope->kind == FOR_INIT_PENDING);
      assert(decls && !decls->empty());
      assert(decls->front().type);

      /* Retain the first initializer so the deferred control check can still
         see that a declaring header always initializes. */
      scope->initialization = decls->front().init;
      scope->kind = FOR_INIT_DECLARATION;

      /* A loop that declares exactly one control variable keeps the explicit
         index/initial-value pair that NetForLoop needs to be synthesizable.
         Synthesis unrolls from `index_' and `init_expr_'; leaving both null
         costs `for (int i = 0; i < N; i++)' inside always_comb/always_ff its
         synthesis support. Several declarations have no single index, so they
         keep declaration initializers and lower like the pre-existing
         multi-declaration rule. */
      const bool single_control_variable = (decls->size() == 1);
      if (single_control_variable) {
	    pform_name_t index_path;
	    index_path.push_back(
		  name_component_t(lex_strings.make(decls->front().name)));
	    PEIdent*index_ident = pform_new_ident(decls->front().loc,
						  index_path);
	    FILE_NAME(index_ident, decls->front().loc);
	    scope->lvalue = index_ident;
	      /* Ownership of the initializer moves to the loop header. */
	    decls->front().init = nullptr;
      }

      list<decl_assignment_t*>assign_list;
      data_type_t*group_type = nullptr;
      struct vlltype group_loc = scope->loc;

      for (for_var_decl_t&decl : *decls) {
	    if (decl.type) {
		  if (group_type) {
			pform_make_for_variable_group(
			      group_loc, &assign_list, group_type);
		  }
		  group_type = decl.type;
		  group_loc = decl.loc;
		  decl.type = nullptr;
            }

	    decl_assignment_t*assignment = new decl_assignment_t;
	    assignment->name = { lex_strings.make(decl.name),
				 decl.loc.lexical_pos };
	      /* Null for the single-variable form, whose initializer is now
	         the loop header's initial assignment. */
	    assignment->expr.reset(decl.init);
	    decl.init = nullptr;
	    assign_list.push_back(assignment);
	    delete[] decl.name;
	    decl.name = nullptr;
      }

      pform_make_for_variable_group(group_loc, &assign_list, group_type);
      delete decls;

      return scope;
}

/* The condition and step are lexed only after this runs, which is the point:
   `pform_make_for_variable_group' has already entered each declarator into the
   implicit loop scope, so a declarator whose name shadows a visible typedef is
   lexed as IDENTIFIER rather than TYPE_IDENTIFIER for the rest of the header.
   Installing at the closing `)' instead let `for (int shadow = 0; shadow < 3;
   shadow++)' bind the condition to the type and spin forever. */
static for_variable_scope_t* pform_attach_for_loop_control(
      for_variable_scope_t*scope, PExpr*condition, Statement*step)
{
      assert(scope && scope->active && scope->kind == FOR_INIT_DECLARATION);

      /* The declaration is a real (nonnull) initialization in every
         SystemVerilog edition. Preserve the pre-2012 check only for omitted
         condition/step fields, not for the lowered PFor's null init slot. */
      check_for_loop(scope->loc, scope->initialization, condition, step);

      /* With a single control variable the initializer is owned here and
         becomes the loop's initial assignment. Otherwise each initializer is
         owned by its installed declaration and this field merely borrowed the
         first one for the check above. */
      if (!scope->lvalue)
	    scope->initialization = nullptr;
      scope->condition = condition;
      scope->step = step;
      return scope;
}

static for_variable_scope_t* pform_prepare_for_nondeclaration(
      for_variable_scope_t*scope, for_initialization_kind_t kind,
      PExpr*lvalue, PExpr*initialization, PExpr*condition, Statement*step)
{
      assert(scope && scope->active && scope->kind == FOR_INIT_PENDING);
      assert(kind == FOR_INIT_ASSIGNMENT
	     || kind == FOR_INIT_SCOPED_ASSIGNMENT
	     || kind == FOR_INIT_EMPTY);

      check_for_loop(scope->loc, initialization, condition, step);
      scope->kind = kind;
      scope->lvalue = lvalue;
      scope->initialization = initialization;
      scope->condition = condition;
      scope->step = step;

      /* An unlabeled non-declaring loop has no implicit scope. The common
         parser prefix opened a provisional one only so an inline declaration
         can register anonymous types before its header is parsed. Close and
         release it before parsing an ordinary loop body. A real statement
         label remains active and becomes the named statement scope. */
      if (!scope->source_named) {
	    assert(pform_peek_scope() == scope->block);
	    assert(current_block_stack.size() == scope->block_stack_depth + 1);
	    pform_unwind_parser_block_scope(scope);
	    pform_delete_abandoned_parser_block(scope);
      }

      return scope;
}

static Statement* pform_finish_for_nondeclaration(
      for_variable_scope_t*scope, Statement*body)
{
      assert(scope && scope->kind != FOR_INIT_PENDING
	     && scope->kind != FOR_INIT_DECLARATION);

      Statement*result = nullptr;
      if (scope->kind == FOR_INIT_SCOPED_ASSIGNMENT) {
	    PAssign*init = new PAssign(scope->lvalue, scope->initialization);
	    FILE_NAME(init, scope->loc);
	    scope->lvalue = nullptr;
	    scope->initialization = nullptr;

	    PForStatement*loop = new PForStatement(
		  nullptr, nullptr, scope->condition, scope->step, body);
	    FILE_NAME(loop, scope->loc);
	    scope->condition = nullptr;
	    scope->step = nullptr;

	    vector<Statement*>items;
	    items.push_back(init);
	    items.push_back(loop);
	    PBlock*sequence = new PBlock(PBlock::BL_SEQ);
	    FILE_NAME(sequence, scope->loc);
	    sequence->set_statement(items);
	    result = sequence;
      } else {
	    result = new PForStatement(
		  scope->lvalue, scope->initialization,
		  scope->condition, scope->step, body);
	    FILE_NAME(result, scope->loc);
	    scope->lvalue = nullptr;
	    scope->initialization = nullptr;
	    scope->condition = nullptr;
	    scope->step = nullptr;
      }

      if (scope->active) {
	    assert(scope->source_named);
	    assert(pform_peek_scope() == scope->block);
	    assert(current_block_stack.size() == scope->block_stack_depth + 1);
	    pform_unwind_parser_block_scope(scope);
	    PBlock*named = scope->block;
	    scope->block = nullptr;
	    vector<Statement*>items(1, result);
	    named->set_statement(items);
	    result = named;
      }

      pform_destroy_for_variable_scope(scope);
      return result;
}

static PBlock* pform_finish_for_variable_declarations(
      for_variable_scope_t*scope, Statement*body)
{
      assert(scope && scope->active);
      assert(pform_peek_scope() == scope->block);
      assert(current_block_stack.size() == scope->block_stack_depth + 1);
      assert(current_block_stack.top() == scope->block);

      PForStatement*tmp_for = new PForStatement(
	    scope->lvalue, scope->initialization,
	    scope->condition, scope->step, body);
      FILE_NAME(tmp_for, scope->loc);
      scope->lvalue = nullptr;
      scope->initialization = nullptr;
      scope->condition = nullptr;
      scope->step = nullptr;

      pform_unwind_parser_block_scope(scope);
      PBlock*tmp_blk = scope->block;
      tmp_blk->vpi_for_scope();
      scope->block = nullptr;
      pform_destroy_for_variable_scope(scope);
      vector<Statement*>blk_items(1, tmp_for);
      tmp_blk->set_statement(blk_items);
      return tmp_blk;
}

static void current_task_set_statement(const YYLTYPE&loc, std::vector<Statement*>*s)
{
      if (s == 0) {
	      /* if the statement list is null, then the parser
		 detected the case that there are no statements in the
		 task. If this is SystemVerilog, handle it as an
		 an empty block. */
	    pform_requires_sv(loc, "Task body with no statements");

	    PBlock*tmp = new PBlock(PBlock::BL_SEQ);
	    FILE_NAME(tmp, loc);
	    current_task->set_statement(tmp);
	    return;
      }
      assert(s);

        /* An empty vector represents one or more null statements. Handle
           this as a simple null statement. */
      if (s->empty())
            return;

	/* A vector of 1 is handled as a simple statement. */
      if (s->size() == 1) {
	    current_task->set_statement((*s)[0]);
	    return;
      }

      pform_requires_sv(loc, "Task body with multiple statements");

      PBlock*tmp = new PBlock(PBlock::BL_SEQ);
      FILE_NAME(tmp, loc);
      tmp->set_statement(*s);
      current_task->set_statement(tmp);
}

static void current_function_set_statement(const YYLTYPE&loc, std::vector<Statement*>*s)
{
      if (s == 0) {
	      /* if the statement list is null, then the parser
		 detected the case that there are no statements in the
		 task. If this is SystemVerilog, handle it as an
		 an empty block. */
	    pform_requires_sv(loc, "Function body with no statements");

	    PBlock*tmp = new PBlock(PBlock::BL_SEQ);
	    FILE_NAME(tmp, loc);
	    current_function->set_statement(tmp);
	    return;
      }
      assert(s);

        /* An empty vector represents one or more null statements. Handle
           this as a simple null statement. */
      if (s->empty())
            return;

	/* A vector of 1 is handled as a simple statement. */
      if (s->size() == 1) {
	    current_function->set_statement((*s)[0]);
	    return;
      }

      pform_requires_sv(loc, "Function body with multiple statements");

      PBlock*tmp = new PBlock(PBlock::BL_SEQ);
      FILE_NAME(tmp, loc);
      tmp->set_statement(*s);
      current_function->set_statement(tmp);
}

static void port_declaration_context_init(void)
{
      port_declaration_context.port_type = NetNet::PINOUT;
      port_declaration_context.port_net_type = NetNet::IMPLICIT;
      port_declaration_context.data_type = nullptr;
      port_declaration_context.user_nettype = nullptr;
      port_declaration_context.interconnect = false;
      port_declaration_context.is_const = false;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = false;
      port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;
}

/* IEEE 1800-2017/2023 6.4: unpacked arrays and unpacked structures are
 * aggregate types. Resolve typedef chains because a checker formal can name
 * an aggregate through a typedef instead of declaring its dimensions here. */
static bool pform_checker_port_type_is_aggregate_(
	const data_type_t*type, set<const typedef_t*>&seen)
{
	while (type) {
	      if (const typeref_t*ref = dynamic_cast<const typeref_t*>(type)) {
		    const typedef_t*td = ref->typedef_ref();
		    if (!td || !seen.insert(td).second)
			  return false;
		    type = td->get_data_type();
		    continue;
	      }

	      if (dynamic_cast<const uarray_type_t*>(type))
		    return true;
	      if (const struct_type_t*st =
			  dynamic_cast<const struct_type_t*>(type))
		    return !st->packed_flag;

	      return false;
	}
	return false;
}

Module::port_t *module_declare_port(const YYLTYPE&loc, char *id,
			            NetNet::PortType port_type,
				    NetNet::Type net_type,
				    data_type_t *data_type,
				    std::list<pform_range_t> *unpacked_dims,
				    PExpr *default_value,
				    std::list<named_pexpr_t> *attributes,
				    Module::port_t::AssertionKind assertion_kind =
					  Module::port_t::AssertionKind::NONE)
{
      pform_ident_t name = { lex_strings.make(id), loc.lexical_pos };
      delete[] id;

      Module::port_t *port = pform_module_port_reference(loc, name.first);
      port->assertion_kind = assertion_kind;

      if (assertion_kind != Module::port_t::AssertionKind::NONE) {
	    bool is_sequence = assertion_kind == Module::port_t::AssertionKind::SEQUENCE;
	    const char*type = is_sequence ? "Sequence" : "Property";
	    if (!pform_module_is_checker())
		  yyerror(loc, "error: %s formal type is only valid in a checker.", type);
	    else if (port_type != NetNet::PINPUT)
		  yyerror(loc, "error: %s checker formal '%s' must be an input "
			  "(IEEE 1800-2017/2023 17.2).", type, name.first.str());
	    pform_requires_sv(loc, is_sequence ? "Sequence-typed checker formal"
					      : "Property-typed checker formal");
      }

      if (default_value && pform_module_is_checker()) {
	    set<const typedef_t*>seen;
	    bool aggregate = unpacked_dims != nullptr
		  || pform_checker_port_type_is_aggregate_(data_type, seen);
	    if (aggregate) {
		  yyerror(loc, "error: Checker default and initial values are only "
			  "allowed for singular ports (IEEE 1800-2017/2023 17.2).");
		  delete default_value;
		  default_value = nullptr;
	    }
      }

      switch (port_type) {
	  case NetNet::PINOUT:
	    if (default_value)
		  yyerror(loc, "error: Default port value not allowed for inout ports.");
	    if (unpacked_dims)
		  pform_requires_sv(loc, "Inout port with unpacked dimensions");
	    break;
	  case NetNet::PINPUT:
	    if (default_value) {
		  pform_requires_sv(loc, "Input port default value");
		  port->default_value = default_value;
	    }
	    break;
	  case NetNet::POUTPUT:
	    if (default_value)
		  pform_make_var_init(loc, name, default_value);

	      // Output types without an implicit net type but with a data type
	      // are variables. Unlike the other port types, which are nets in
	      // that case.
	    if (net_type == NetNet::IMPLICIT) {
		  if (const vector_type_t*dtype = dynamic_cast<vector_type_t*> (data_type)) {
			if (!dtype->implicit_flag)
			      net_type = NetNet::IMPLICIT_REG;
		  } else if (data_type) {
			net_type = NetNet::IMPLICIT_REG;
		  }
	    }
	    break;
	  default:
	    break;
      }

      pform_module_define_port(loc, name, port_type, net_type, data_type,
			       unpacked_dims, attributes);

      port_declaration_context.port_type = port_type;
      port_declaration_context.port_net_type = net_type;
      port_declaration_context.data_type = data_type;
      port_declaration_context.user_nettype = nullptr;
      port_declaration_context.interconnect = false;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = false;
      port_declaration_context.assertion_kind = assertion_kind;

      return port;
}

static Module::port_t *module_declare_event_port(
				    const YYLTYPE&loc, char*id,
				    NetNet::PortType port_type,
				    std::list<pform_range_t>*unpacked_dims,
				    PExpr*default_value)
{
      pform_ident_t name = { lex_strings.make(id), loc.lexical_pos };
      delete[] id;

      if (unpacked_dims) {
	    yyerror(loc, "sorry: Unpacked event ports are not supported.");
	    delete unpacked_dims;
      }
      PECallFunction*inferred = dynamic_cast<PECallFunction*>(default_value);
      bool checker_inferred_clock = pform_module_is_checker()
	    && port_type == NetNet::PINPUT && inferred
	    && !inferred->path().package && inferred->path().name.size() == 1
	    && inferred->path().name.front().name == perm_string::literal("$inferred_clock")
	    && inferred->get_parms().empty() && !inferred->receiver_expr();
      if (default_value && !checker_inferred_clock) {
	    if (pform_module_is_checker())
		  yyerror(loc, "error: Checker event port default must be $inferred_clock (IEEE 1800-2017/2023 17.4).");
	    else
		  yyerror(loc, "sorry: Default values on event ports are not supported.");
	    delete default_value;
	    default_value = nullptr;
      }

      pform_make_event_port(loc, name);
      Module::port_t*port = pform_module_port_reference(loc, name.first);
      port->event_port = true;
      port->event_direction = port_type;
      port->default_value = default_value;

      port_declaration_context.port_type = port_type;
      port_declaration_context.port_net_type = NetNet::IMPLICIT;
      port_declaration_context.data_type = nullptr;
      port_declaration_context.user_nettype = nullptr;
      port_declaration_context.interconnect = false;
      port_declaration_context.is_const = false;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = true;
      port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;

      return port;
}

static Module::port_t *module_declare_nettype_port(
                                    const YYLTYPE&loc, char*id,
                                    NetNet::PortType port_type,
                                    nettype_t*nettype,
                                    std::list<pform_range_t>*unpacked_dims,
                                    PExpr*default_value,
                                    std::list<named_pexpr_t>*attributes)
{
      pform_ident_t name = { lex_strings.make(id), loc.lexical_pos };
      delete[] id;
      Module::port_t*port = pform_module_port_reference(loc, name.first);
      if (default_value) {
            yyerror(loc, "error: A user-defined nettype port cannot have a default value.");
            delete default_value;
      }
      pform_module_define_nettype_port(loc, name, port_type, nettype,
                                       unpacked_dims, attributes);
      port_declaration_context.port_type = port_type;
      port_declaration_context.port_net_type = NetNet::UNRESOLVED_WIRE;
      port_declaration_context.data_type = nullptr;
      port_declaration_context.user_nettype = nettype;
      port_declaration_context.interconnect = false;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = false;
      port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;
      return port;
}

static Module::port_t *module_declare_interconnect_port(
                                    const YYLTYPE&loc, char*id,
                                    NetNet::PortType port_type,
                                    data_type_t*implicit_type,
                                    std::list<pform_range_t>*unpacked_dims,
                                    PExpr*default_value,
                                    std::list<named_pexpr_t>*attributes)
{
      pform_ident_t name = { lex_strings.make(id), loc.lexical_pos };
      delete[] id;
      Module::port_t*port = pform_module_port_reference(loc, name.first);
      if (default_value) {
            yyerror(loc, "error: An interconnect port cannot have a default value.");
            delete default_value;
      }
      implicit_type = pform_module_define_interconnect_port(
            loc, name, port_type, implicit_type, unpacked_dims, attributes);
      port_declaration_context.port_type = port_type;
      port_declaration_context.port_net_type = NetNet::WIRE;
      port_declaration_context.data_type = implicit_type;
      port_declaration_context.user_nettype = nullptr;
      port_declaration_context.interconnect = true;
      port_declaration_context.is_ref_static = false;
      port_declaration_context.event_type = false;
      port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;
      return port;
}

static Module::port_t *module_declare_port_continuation(
                                    const YYLTYPE&loc, char*id,
                                    std::list<pform_range_t>*unpacked_dims,
                                    PExpr*default_value,
                                    std::list<named_pexpr_t>*attributes)
{
      if (port_declaration_context.event_type)
	    return module_declare_event_port(
		  loc, id, port_declaration_context.port_type,
		  unpacked_dims, default_value);
      if (port_declaration_context.user_nettype)
            return module_declare_nettype_port(
                  loc, id, port_declaration_context.port_type,
                  port_declaration_context.user_nettype, unpacked_dims,
                  default_value, attributes);
      if (port_declaration_context.interconnect) {
            data_type_t*copy = nullptr;
            if (const vector_type_t*vec = dynamic_cast<const vector_type_t*>(
                      port_declaration_context.data_type)) {
                  std::list<pform_range_t>*dims = vec->pdims.get()
                        ? new std::list<pform_range_t>(*vec->pdims) : nullptr;
                  vector_type_t*tmp = new vector_type_t(
                        vec->base_type, vec->signed_flag, dims);
                  tmp->implicit_flag = true;
                  FILE_NAME(tmp, loc);
                  copy = tmp;
            }
            return module_declare_interconnect_port(
                  loc, id, port_declaration_context.port_type, copy,
                  unpacked_dims, default_value, attributes);
      }
      return module_declare_port(
            loc, id, port_declaration_context.port_type,
            port_declaration_context.port_net_type,
            port_declaration_context.data_type, unpacked_dims,
            default_value, attributes, port_declaration_context.assertion_kind);
}

static bool collect_explicit_port_identifiers(
                                    PExpr*expression,
                                    std::vector<PEIdent*>&identifiers)
{
      PEIdent*ident = dynamic_cast<PEIdent*>(expression);
      if (ident) {
            identifiers.push_back(
                  ident->clone_for_reference());
            return true;
      }

      PEConcat*concat = dynamic_cast<PEConcat*>(expression);
      if (!concat || concat->has_repeat()) return false;
      for (PExpr*operand : concat->stream_parms()) {
            if (!collect_explicit_port_identifiers(operand, identifiers))
                  return false;
      }
      return true;
}

static Module::port_t *module_declare_explicit_port(
                                    const YYLTYPE&loc, char*port_id,
                                    PExpr*expression,
                                    NetNet::PortType port_type)
{
      std::vector<PEIdent*>identifiers;
      bool valid = collect_explicit_port_identifiers(expression, identifiers);
      delete expression;
      if (!valid || identifiers.empty()) {
            for (PEIdent*ident : identifiers) delete ident;
            yyerror(loc, "error: Explicit ANSI port expressions must be identifiers or concatenations of identifiers.");
            delete[] port_id;
            return nullptr;
      }

      Module::port_t*port = new Module::port_t;
      port->name = lex_strings.make(port_id);
      port->default_value = 0;
      for (PEIdent*ident : identifiers) {
            perm_string internal_name = peek_tail_name(ident->path().name);
            pform_module_defer_port_direction(internal_name, port_type);
            port->expr.push_back(ident);
      }
      delete[] port_id;
      return port;
}

%}

%union {
      bool flag;

      char letter;
      int  int_val;
      unsigned sva_count;
      unsigned constraint_depth;

      enum atom_type_t::type_code atom_type;

	/* text items are C strings allocated by the lexor using
	   strdup. They can be put into lists with the texts type. */
      char*text;
      std::list<perm_string>*perm_strings;
      pform_specify_terminal_t*specify_terminal;
      std::list<pform_specify_terminal_t>*specify_terminals;
      std::list<sva_sequence_formal_t>*sva_formals;
      cond_clause_t*cond_clause;
      std::vector<cond_clause_t*>*cond_clauses;
      PExpr*closed_cond_predicate;
      std::list<sva_property_formal_t>*sva_property_formals;

      std::list<pform_ident_t>*identifiers;

      pform_event_ident_t* event_ident;
      std::list<pform_event_ident_t*>* event_idents;

      std::list<pform_port_t>*port_list;

      std::vector<pform_tf_port_t>* tf_ports;

      pform_name_t*pform_name;

      std::list<pform_name_t>*pform_names;

      pform_clocking_skew_t*clocking_skew;

      ivl_discipline_t discipline;

      hname_t*hier;

      std::list<std::string>*strings;

      struct str_pair_t drive;

      PCase::Item*citem;
      std::vector<PCase::Item*>*citems;
      PCaseMatches::Item*cmitem;
      std::vector<PCaseMatches::Item*>*cmitems;
      PMatchPattern*match_pattern;
      std::vector<PMatchPattern*>*match_patterns;
      parser_block_scope_t*case_match_item_scope;
      const PExpr*case_match_subject;

      lgate*gate;
      std::vector<lgate>*gates;

      Module::port_t *mport;
      Module::port_t::AssertionKind assertion_formal_kind;
      LexicalScope::range_t* value_range;
      std::vector<Module::port_t*>*mports;

      std::list<PLet::let_port_t*>*let_port_lst;
      PLet::let_port_t*let_port_itm;

      named_pexpr_t*named_pexpr;
      std::list<named_pexpr_t>*named_pexprs;
      struct parmvalue_t*parmvalue;
      std::list<pform_range_t>*ranges;

      PExpr*expr;
      std::list<PExpr*>*exprs;

      PEEvent*event_expr;
      std::vector<PEEvent*>*event_exprs;

      ivl_case_quality_t case_quality;
      NetNet::Type nettype;
      PGBuiltin::Type gatetype;
      NetNet::PortType porttype;
      pform_tf_port_direction_t tf_port_direction;
      ivl_variable_type_t vartype;
      PBlock::BL_TYPE join_keyword;

      PWire*wire;
      std::vector<PWire*>*wires;

      PCallTask *subroutine_call;
      struct pform_attr_method_call_t*attr_method_call;

      PEventStatement*event_statement;
      Statement*statement;
      std::vector<Statement*>*statement_list;

      // C2 (Phase 62f): pointer to file-scope sva_property_t (defined above).
      sva_property_t* sva_prop;

      // M9: sequence step chains for property/sequence expressions.
      std::vector<sva_seq_step_t>* sva_seq;

      sva_match_item_t* sva_item;
      std::vector<sva_match_item_t>* sva_items;

      // M9-7 residual: extra clock-flow segments after the first
      // boundary (`@(c2) b ##1 @(c3) c ...').
      std::vector<sva_mc_seg_t>*       sva_mc_ext;

      /* Composite-sequence concatenation cycle-delay range. */
      sva_concat_delay_t*sva_concat_delay;


      // M9-3: `case (...) ... endcase' property branches.
      sva_prop_case_item_t* sva_case_item;
      std::vector<sva_prop_case_item_t>* sva_case_items;

      // M3B-2: randsequence productions.
      rs_formal_t* rs_formal;
      std::vector<rs_formal_t>* rs_formal_list;
      rs_case_item_t* rs_case_item;
      std::vector<rs_case_item_t>* rs_case_items;
      rs_item_t* rs_item;
      std::vector<rs_item_t>* rs_item_list;
      rs_rule_t* rs_rule;
      std::vector<rs_rule_t>* rs_rule_list;
      rs_production_t* rs_production;
      std::vector<rs_production_t>* rs_production_list;

      decl_assignment_t*decl_assignment;
      std::list<decl_assignment_t*>*decl_assignments;

      // IEEE 1800-2017 12.7.1: the extra `, data_type name = expr'
	// clauses of a multi-declaration for_initialization.
      for_var_decl_t*for_var_decl;
      std::vector<for_var_decl_t>*for_var_decls;
      for_variable_scope_t*for_variable_scope;
      procedural_block_scope_t* procedural_block_scope;

      struct_member_t*struct_member;
      std::list<struct_member_t*>*struct_members;
      struct_type_t*struct_type;

      std::list<assignment_pattern_item_t>*pattern_items;

      data_type_t*data_type;
      std::list<data_type_t*>*data_types;
      type_parameter_restriction_t type_parameter_restriction;
      class_type_t*class_type;
      real_type_t::type_t real_type;
      property_qualifier_t property_qualifier;
      PPackage*package;
      pform_scoped_name_t*scoped_name;

      struct {
	    char*text;
	    typedef_t*type;
      } type_identifier;

      struct {
	    char*text;
	    nettype_t*type;
      } nettype_identifier;

      struct {
	    char*text;
	    typedef_t*type;
	    PPackage*package;
	    struct parmvalue_t*type_args;
      } package_type_identifier;

      struct {
	    data_type_t*type;
	    std::list<named_pexpr_t> *args;
	    bool default_args;
      } class_declaration_extends;

      struct {
	    char*text;
	    bool interface_class;
      } class_declaration_start;

      struct {
	    char*text;
	    PExpr*expr;
      } genvar_iter;

      struct {
	    bool packed_flag;
	    bool signed_flag;
      } packed_signing;

      verinum* number;

      verireal* realtime;

      PSpecPath* specpath;
      std::list<index_component_t> *dimensions;

      PTimingCheck::event_t* timing_check_event;
      std::vector<PTimingCheck::EdgeType>* edge_types;
      PTimingCheck::optional_args_t* spec_optional_args;

      LexicalScope::lifetime_t lifetime;

      enum typedef_t::basic_type typedef_basic_type;

      inside_range_t* irange;
      std::list<inside_range_t>* irange_list;
      class_type_t::pform_coverpoint_t* coverpoint;
      std::pair<PExpr*,PExpr*>* cov_step;
      class_type_t::pform_cov_trans_term_t* cov_trans_term;
      std::vector<class_type_t::pform_cov_trans_term_t>* cov_trans_seq;
      std::vector<std::vector<class_type_t::pform_cov_trans_term_t>>* cov_seqs;
      class_type_t::pform_cross_t::select_t* cross_sel;
      class_type_t::pform_cross_t::matches_t* cross_matches;
      std::list<class_type_t::pform_cross_t::item_t>* cross_items;
      std::list<class_type_t::pform_coverpoint_t*>* coverpoints;
      class_type_t::pform_cov_bins_t* cov_bins;
      std::list<class_type_t::pform_cov_bins_t*>* cov_bins_list;
};

/* Bison 2.3 (the minimum parser generator used by this tree) spells the
   generated parser trace switch `%debug'; newer `%define parse.trace'
   makes that tool reject the grammar before reading any productions. */
%debug
%token <text>      IDENTIFIER FUNCTION_IDENTIFIER SYSTEM_IDENTIFIER STRING TIME_LITERAL
%token             PRINTTIMESCALE
%token <type_identifier> TYPE_IDENTIFIER
%token <nettype_identifier> NETTYPE_IDENTIFIER
%destructor { delete[] $$.text; } NETTYPE_IDENTIFIER
%token <package>   PACKAGE_IDENTIFIER
%token <discipline> DISCIPLINE_IDENTIFIER
%token <text>   PATHPULSE_IDENTIFIER
%token <number> BASED_NUMBER DEC_NUMBER UNBASED_NUMBER
%token <realtime> REALTIME
%token K_PLUS_EQ K_MINUS_EQ K_INCR K_DECR
%token K_PLUS_MINUS K_PLUS_PERCENT_MINUS
%token K_SOURCE_FILE_BOUNDARY
%token K_LE K_GE K_EG K_EQ K_NE K_CEQ K_CNE K_WEQ K_WNE K_LP K_LS K_RS K_RSS K_SG
 /* K_CONTRIBUTE is <+, the contribution assign. */
%token K_CONTRIBUTE
%token K_PO_POS K_PO_NEG K_POW
%token K_PSTAR K_STARP K_DOTSTAR
%token K_LOR K_LAND K_NAND K_NOR K_NXOR K_TRIGGER K_NB_TRIGGER K_LEQUIV
%token K_PIPE_IMPL_OV K_PIPE_IMPL_NOV K_FOLLOWED_BY_OV K_FOLLOWED_BY_NOV
%token K_LBSTAR K_LBGOTO K_LBEQ K_LBPLUS K_LBSPACESTAR
%token K_SCOPE_RES
%token <text> K_edge_descriptor

%token K_CONSTRAINT_IMPL

 /* The base tokens from 1364-1995. */
%token K_always K_and K_assign K_begin K_buf K_bufif0 K_bufif1 K_case
%token K_casex K_casez K_cmos K_deassign K_default K_defparam K_disable
%token K_edge K_else K_end K_endcase K_endfunction K_endmodule
%token K_endprimitive K_endspecify K_endtable K_endtask K_event K_for
%token K_force K_forever K_fork K_function K_highz0 K_highz1 K_if
%token K_ifnone K_initial K_inout K_input K_integer K_join K_large
%token K_macromodule K_medium K_module K_nand K_negedge K_nmos K_nor
%token K_not K_notif0 K_notif1 K_or K_output K_parameter K_pmos K_posedge
%token K_primitive K_pull0 K_pull1 K_pulldown K_pullup K_rcmos K_real
%token K_realtime K_reg K_release K_repeat K_rnmos K_rpmos K_rtran
%token K_rtranif0 K_rtranif1 K_scalared K_small K_specify K_specparam
%token K_strong0 K_strong1 K_supply0 K_supply1 K_table K_task K_time
%token K_tran K_tranif0 K_tranif1 K_tri K_tri0 K_tri1 K_triand K_trior
%token K_trireg K_vectored K_wait K_wand K_weak0 K_weak1 K_while K_wire
%token K_wor K_xnor K_xor

%token K_Shold K_Snochange K_Speriod K_Srecovery K_Ssetup K_Ssetuphold
%token K_Sskew K_Swidth

 /* Icarus specific tokens. */
%token KK_attribute K_bool K_logic K_sva_logic_local K_sva_bit_local

 /* The new tokens from 1364-2001. */
%token K_automatic K_endgenerate K_generate K_genvar K_localparam
%token K_localparam_statement
%token K_noshowcancelled K_pulsestyle_onevent K_pulsestyle_ondetect
%token K_showcancelled K_signed K_unsigned

%token K_Sfullskew K_Srecrem K_Sremoval K_Stimeskew

 /* The 1364-2001 configuration tokens. */
%token K_cell K_config K_design K_endconfig K_incdir K_include K_instance
%token K_liblist K_library K_use

 /* The new tokens from 1364-2005. */
%token K_wone K_uwire

 /* The new tokens from 1800-2005. K_1step is the 5.8 `1step` delay
    value; K_CYCLE_DELAY is `##` (cycle delays, clause 14). */
%token K_1step K_CYCLE_DELAY
%token K_alias K_always_comb K_always_ff K_always_latch K_assert
%token K_assume K_before K_bind K_bins K_binsof K_bit K_break K_byte
%token K_chandle K_class K_clocking K_const K_constraint K_context
%token K_continue K_cover K_covergroup K_coverpoint K_cross K_dist K_do
%token K_endclass K_endclocking K_endgroup K_endinterface K_endpackage
%token K_endprogram K_endproperty K_endsequence K_enum K_expect K_export
%token K_extends K_extern K_final K_first_match K_foreach K_forkjoin
%token K_iff K_ignore_bins K_illegal_bins K_import K_inside K_int
 /* Icarus already has defined "logic" above! */
%token K_interface K_interface_class K_intersect K_join_any K_join_none K_local
%token K_longint K_matches K_modport K_new K_null K_package K_packed
%token K_priority K_program K_property K_protected K_pure K_rand K_randc
%token K_randcase K_randsequence K_ref K_return K_sequence K_shortint
%token K_shortreal K_solve K_static K_string K_struct K_super
%token K_tagged K_this K_throughout K_timeprecision K_timeunit K_type
%token <flag> K_typedef
%token K_union K_unique K_var K_virtual K_void K_wait_order
%token K_wildcard K_with K_within

 /* The new tokens from 1800-2009. */
%token K_accept_on K_checker K_endchecker K_eventually K_global K_implies
%token K_let K_nexttime K_reject_on K_restrict K_s_always K_s_eventually
%token K_s_nexttime K_s_until K_s_until_with K_strong K_sync_accept_on
%token K_sync_reject_on K_unique0 K_until K_until_with K_untyped K_weak

 /* The new tokens from 1800-2012. */
%token K_implements K_interconnect K_nettype K_soft

 /* The new tokens for Verilog-AMS 2.3. */
%token K_above K_abs K_absdelay K_abstol K_access K_acos K_acosh
 /* 1800-2005 has defined "assert" above! */
%token K_ac_stim K_aliasparam K_analog K_analysis K_asin K_asinh
%token K_atan K_atan2 K_atanh K_branch K_ceil K_connect K_connectmodule
%token K_connectrules K_continuous K_cos K_cosh K_ddt K_ddt_nature K_ddx
%token K_discipline K_discrete K_domain K_driver_update K_endconnectrules
%token K_enddiscipline K_endnature K_endparamset K_exclude K_exp
%token K_final_step K_flicker_noise K_floor K_flow K_from K_ground
%token K_hypot K_idt K_idtmod K_idt_nature K_inf K_initial_step
%token K_laplace_nd K_laplace_np K_laplace_zd K_laplace_zp
%token K_last_crossing K_limexp K_ln K_log K_max K_merged K_min K_nature
%token K_net_resolution K_noise_table K_paramset K_potential K_pow
 /* 1800-2005 has defined "string" above! */
%token K_resolveto K_sin K_sinh K_slew K_split K_sqrt K_tan K_tanh
%token K_timer K_transition K_units K_white_noise K_wreal
%token K_zi_nd K_zi_np K_zi_zd K_zi_zp

%type <flag>    from_exclude block_item_decls_opt
%type <number>  number pos_neg_number
%type <flag>    signing unsigned_signed_opt signed_unsigned_opt
%type <flag>    import_export
%type <int_val> dpi_function_import_property_opt
%type <flag>    K_genvar_opt K_static_opt K_virtual_opt K_const_opt
%type <flag>    udp_reg_opt
%type <letter>  edge_operator
%type <int_val> dynamic_override_specifiers
%type <int_val> constraint_override_specifiers constraint_override_specifiers_opt
%type <int_val> method_function_keyword method_task_keyword
%type <int_val> class_item_method_function_keyword class_item_method_task_keyword
%type <text> function_declaration_header task_declaration_header
%destructor { delete[] $$; } function_declaration_header task_declaration_header
%type <drive>   drive_strength drive_strength_opt dr_strength0 dr_strength1
%type <letter>  udp_input_sym udp_output_sym
%type <text>    udp_input_list udp_sequ_entry udp_comb_entry function_identifier
%type <identifiers> udp_input_declaration_list
%type <strings> udp_entry_list udp_comb_entry_list udp_sequ_entry_list
%type <strings> udp_body
%type <identifiers> udp_port_list
%type <wires>   udp_port_decl udp_port_decls
%type <statement> udp_initial udp_init_opt

%type <wire> net_variable
%type <wires> net_variable_list

%type <text> label_opt class_declaration_endlabel_opt fork_block_start
%type <procedural_block_scope> begin_scope_start labeled_begin_scope_start
%type <procedural_block_scope> labeled_statement_scope_start
%type <procedural_block_scope> compat_begin_scope_start fork_scope_start
%type <text> foreach_statement_start
%destructor { delete[] $$; } foreach_statement_start
%destructor { pform_destroy_procedural_block($$); } <procedural_block_scope>
%type <text> block_identifier_opt
%type <text> identifier_name typedef_identifier_name bins_name class_cg_port_prefix package_cg_port_prefix module_cg_port_prefix
%type <text> for_variable_identifier
%destructor { delete[] $$; } for_variable_identifier
%type <text> nettype_declaration_name nettype_name_component
%destructor { delete[] $$; } nettype_declaration_name nettype_name_component
%type <pform_name> bind_instance_path bind_root_instance_path
%type <pform_names> bind_instance_path_list
%destructor { delete $$; } bind_instance_path bind_root_instance_path bind_instance_path_list
%type <event_ident> event_variable
%type <event_idents> event_variable_list
%type <identifiers> class_type_parameter_port_list class_type_parameter_port_list_opt
%type <identifiers> class_type_parameter_port_item
%type <type_parameter_restriction> class_type_parameter_restriction
%type <identifiers> list_of_identifiers
%type <perm_strings> loop_variables foreach_selector_prefixes
%type <perm_strings> randomize_with_identifier_tail
%type <sva_property_formals> sva_property_formal_list
%type <sva_property_formals> sva_property_formal_declaration
%destructor { for (sva_property_formal_t&formal : *$$)
		{ delete formal.default_expr; } delete $$; } <sva_property_formals>
%type <sva_formals> sva_sequence_formal_list sva_sequence_formals
%type <text> sva_sequence_end_label_opt
%destructor { delete $$; } <sva_formals>
%type <sva_items> sva_local_ident_list
%destructor { sva_destroy_parser_match_items_($$); } sva_local_ident_list
%type <port_list> list_of_port_identifiers list_of_variable_port_identifiers

%type <decl_assignments> net_decl_assigns
%type <decl_assignment> net_decl_assign
%type <decl_assignments> net_decl_assigns_mixed
%type <decl_assignment> net_decl_assign_mixed

%type <mport> port port_opt port_reference port_reference_list
%type <mport> port_declaration
%type <assertion_formal_kind> checker_assertion_formal_type
%type <mports> list_of_ports module_port_list_opt list_of_port_declarations module_attribute_foreign
%type <value_range> parameter_value_range parameter_value_ranges
%type <value_range> parameter_value_ranges_opt
%type <expr> value_range_expression
%type <expr> property_spec_disable_iff_opt
%type <expr> expression_or_dist
%type <event_statement> clocking_event_opt
%type <clocking_skew> clocking_skew clocking_skew_opt clocking_skew_delay_opt
%type <sva_prop> property_expr property_spec sva_multiclock_seq
  sva_property_operator sva_property_sequence sva_grouped_property_operator
  sva_comb_actual sva_iff_actual sva_property_term sva_property_term_operator
  sva_property_sequence_operator
%type <sva_prop> sva_seq_comb sva_grouped_seq_comb sva_seq_comb_concat
  sva_grouped_seq_concat sva_seq_prefix_comb
  sva_throughout_has_op sva_throughout_rhs
  sva_within_atom sva_within_has_op sva_intersect_atom
  sva_intersect_has_op sva_and_operand
  sva_or_has_op sva_or_operand sva_and_has_op sva_comb_atom sva_grouped_clocked_leaf
%type <sva_seq>  sva_seq_expr sva_seq_atom sva_seq_temporal_atom sva_seq_lead_delay sva_seq_delayed
%type <sva_seq>  sva_seq_grouped_delay sva_seq_postfix sva_seq_decl_expr
%type <expr> sva_sequence_actual sva_property_actual sva_property_initializer_opt
%type <expr> assertion_actual property_actual_arg checker_event_actual
%destructor { delete $$; } sva_sequence_actual sva_property_actual sva_property_initializer_opt assertion_actual property_actual_arg checker_event_actual
%type <subroutine_call> sva_match_call
%type <sva_item> sva_match_item
%type <sva_items> sva_match_item_list
%destructor { delete $$->lv_rhs; delete $$->call; delete $$; } <sva_item>
%destructor { sva_destroy_parser_match_items_($$); } <sva_items>
%type <sva_mc_ext> sva_mc_tail sva_mc_tail_opt
%type <sva_case_item>  property_case_item
%type <sva_case_items> property_case_items
%destructor { pform_sva_destroy_property($$); }
  property_expr property_spec sva_multiclock_seq
  sva_property_operator sva_property_sequence sva_grouped_property_operator
  sva_comb_actual sva_iff_actual sva_property_term sva_property_term_operator
  sva_property_sequence_operator
  sva_seq_comb sva_grouped_seq_comb sva_seq_comb_concat
  sva_grouped_seq_concat sva_seq_prefix_comb
  sva_or_has_op sva_or_operand sva_and_has_op sva_comb_atom sva_grouped_clocked_leaf
%destructor { pform_sva_destroy_sequence($$); }
  sva_seq_expr sva_seq_atom sva_seq_temporal_atom sva_seq_lead_delay sva_seq_delayed sva_seq_grouped_delay sva_seq_postfix sva_seq_decl_expr
%destructor { pform_sva_destroy_mc_segments($$); }
  sva_mc_tail sva_mc_tail_opt
%type <rs_item>           rs_prod_item
%type <rs_item_list>      rs_prod_item_list
%type <rs_item>           rs_call_item
%type <rs_item>           rs_rand_join
%type <rs_item_list>      rs_call_item_list_two
%type <expr>              rs_rand_join_weight_opt
%type <statement>         rs_code_block
%type <rs_formal>         rs_formal
%type <rs_formal_list>    rs_formal_list rs_formal_list_opt
%type <rs_case_item>      rs_case_item
%type <rs_case_items>     rs_case_items
%type <rs_rule>           rs_rule
%type <rs_rule_list>      rs_rule_list
%type <rs_production>     rs_production
%type <rs_production_list> rs_production_list
%type <cross_items> cross_item_list
%destructor {
      if ($$) {
	    for (auto& item : *$$) delete item.expr;
	    delete $$;
      }
} <cross_items>

%type <named_pexprs> enum_name_list enum_name
%type <data_type> enum_data_type enum_base_type

%type <tf_ports> tf_item_declaration tf_item_list tf_item_list_opt
%type <tf_ports> tf_port_declaration tf_port_item tf_port_item_list tf_port_initial_comma
%type <tf_ports> tf_port_list tf_port_list_opt tf_port_list_parens_opt

%type <named_pexpr> named_expression named_expression_opt
%type <named_pexpr> parameter_value_byname_item port_name
%type <named_pexprs> port_name_list parameter_value_byname_list
%type <named_pexprs> config_params
%type <perm_strings> lib_cell_id list_of_libraries
%type <flag> opt_config
%type <int_val> stream_operator
%type <expr> stream_expression
%type <exprs> stream_expression_list alias_net_list
%type <exprs> port_conn_expression_list_with_nuls

%type <named_pexpr> attribute
%type <named_pexprs> attribute_list attribute_instance_list attribute_list_opt

%type <named_pexpr> argument
%type <named_pexprs> argument_list
%type <named_pexprs> argument_list_parens argument_list_parens_opt
%type <attr_method_call> attributed_array_method_head attributed_array_method_core
%type <attr_method_call> attributed_array_method_call
%type <expr> attributed_array_method_with_opt
%destructor { pform_destroy_attr_method_call($$); }
  attributed_array_method_head attributed_array_method_core
  attributed_array_method_call
%destructor { delete $$; } attributed_array_method_with_opt

%type <citem>  case_item case_inside_item
%type <citems> case_items case_inside_items
%type <cmitem>  case_matches_item
%type <cmitems> case_matches_items
%type <expr> case_matches_filter_opt
%type <match_pattern> match_pattern
%type <match_pattern> match_pattern_item
%type <match_patterns> match_pattern_list
%type <expr> pattern_subject
%type <statement> pattern_if_prefix tand_if_prefix
%type <cond_clause> pattern_condition tand_clause
%type <cond_clauses> tand_chain scoped_conditional_head
%destructor { pform_destroy_pattern_clause($$); } <cond_clause>
%destructor { pform_destroy_pattern_clauses($$); } <cond_clauses>
%destructor { delete $$; } <closed_cond_predicate>
%destructor { delete $$; } match_pattern match_pattern_item
%destructor {
      if ($$) {
            for (PMatchPattern*pattern : *$$) delete pattern;
            delete $$;
      }
} match_pattern_list
%destructor { pform_destroy_case_match_item($$); } <case_match_item_scope>
%destructor { pform_pop_case_match_subject($$); } <case_match_subject>

%type <gate>  gate_instance
%type <gates> gate_instance_list anonymous_gate_instance_list
%type <let_port_lst> let_port_list_opt let_port_list
%type <let_port_itm> let_port_item

%type <pform_name> hierarchy_identifier implicit_class_handle class_hierarchy_identifier
%type <pform_name> delay_member_identifier
%type <pform_name> nettype_scope_path
%type <scoped_name> nettype_resolution_name nettype_resolution_opt
%destructor { delete $$; }
  nettype_scope_path nettype_resolution_name nettype_resolution_opt
%type <pform_name> foreach_array_identifier
%type <pform_name> constraint_foreach_path
%destructor { delete $$; } constraint_foreach_path
%type <pform_name> spec_notifier_opt spec_notifier
%type <timing_check_event> spec_reference_event
%type <edge_types> edge_descriptor_list
%type <spec_optional_args> setuphold_opt_args recrem_opt_args setuphold_recrem_opt_notifier
%type <spec_optional_args> setuphold_recrem_opt_timestamp_cond setuphold_recrem_opt_timecheck_cond
%type <spec_optional_args> setuphold_recrem_opt_delayed_reference setuphold_recrem_opt_delayed_data
%type <spec_optional_args> timeskew_opt_args fullskew_opt_args
%type <spec_optional_args> timeskew_fullskew_opt_notifier timeskew_fullskew_opt_event_based_flag
%type <spec_optional_args> timeskew_fullskew_opt_remain_active_flag

%type <expr>  sva_cycle_delay_value
%type <sva_concat_delay> sva_concat_range_value
%destructor { delete $$->lo; delete $$->hi; delete $$; } sva_concat_range_value
%type <expr>  assignment_pattern expression expression_opt expr_mintypmax
%type <expr>  sva_bool_atom sva_dist_expr
%type <for_var_decl> for_typed_variable_initializer
%destructor { pform_destroy_for_variable_declaration($$); }
  for_typed_variable_initializer
%type <for_var_decls> for_var_decl_list
%destructor { pform_destroy_for_variable_declarations($$); }
  for_var_decl_list
%type <for_variable_scope> for_loop_prefix for_nondeclaration_header
%type <for_variable_scope> for_variable_declaration_header
%type <for_variable_scope> for_variable_declaration_prefix
%destructor { pform_destroy_for_variable_scope($$); }
  for_loop_prefix for_nondeclaration_header for_variable_declaration_header
  for_variable_declaration_prefix
%type <pattern_items> assignment_pattern_named_list
%type <expr>  expr_primary_or_typename expr_primary parameterized_scoped_identifier
%type <expr>  package_scoped_lvalue
%type <expr>  class_new dynamic_array_new
%type <expr>  var_decl_initializer_opt initializer_opt parameter_initializer_opt
%type <expr>  attribute_value_opt
%type <expr>  inc_or_dec_expression inside_expression lpvalue
%type <expr>  branch_probe_expression streaming_concatenation
%type <expr>  delay_value delay_value_simple path_delay_expr
%type <exprs> delay1 delay1_opt delay3 delay3_opt delay_value_list
%type <exprs> expression_list_with_nuls expression_list_proper
%type <exprs> cont_assign cont_assign_list

%type <irange> inside_value_range
%type <irange_list> inside_range_list
%type <irange> dist_item
%type <irange_list> dist_list

%type <coverpoint>  covergroup_item
%type <coverpoints> covergroup_item_list covergroup_item_list_opt
%type <cov_bins>    bins_item
%type <cov_bins_list> bins_item_list bins_item_list_opt
%type <int_val>     bins_keyword
%type <expr>        coverpoint_iff_opt bins_with_opt bins_iff_opt
%type <cov_step>    trans_step
%type <irange_list> transition_step_set
%type <cov_trans_term> transition_term
%type <cov_trans_seq> transition_list
%type <cov_seqs>    transition_seq_list
%type <cross_sel>   cross_bins_expr cross_bins_or cross_bins_and cross_bins_with
%type <cross_sel>   cross_bins_unary cross_bins_primary cross_bins_condition
%type <cross_matches> cross_matches_clause cross_matches_opt
%destructor { if ($$) { delete $$->expr; delete $$; } } <cross_matches>

%type <expr>  constraint_expression constraint_block_item constraint_set_item
%type <expr>  constraint_dist_consequent
%type <exprs> constraint_block_item_list constraint_block_item_list_opt
%type <exprs> inline_constraint_block randomize_constraint_block_opt
%type <constraint_depth> inline_constraint_open
%destructor { inline_constraint_depth = $$; } inline_constraint_open
%type <exprs> constraint_expression_list constraint_set

%type <decl_assignment> variable_decl_assignment
%type <decl_assignments> list_of_variable_decl_assignments

%type <data_type>  class_scoped_type_identifier
%type <data_type>  parameterized_class_scoped_type_identifier
%type <data_type>  data_type data_type_opt data_type_or_implicit data_type_or_void
%type <data_type>  data_type_or_implicit_or_void
%type <data_type>  data_type_or_implicit_no_opt
%type <data_type>  for_data_type for_keyword_data_type
%destructor { delete $$; } for_data_type for_keyword_data_type
%type <data_type>  simple_type_or_string let_formal_type
%type <data_type>  assignment_pattern_expression_type
%type <data_type>  packed_array_data_type
%type <data_type>  ps_type_identifier
%type <package_type_identifier> package_type_identifier package_type_identifier_base
%destructor { delete[] $$.text; delete_parmvalue_t($$.type_args); }
  package_type_identifier package_type_identifier_base
%type <data_type>  virtual_interface_type
%type <type_identifier> virtual_interface_identifier
%destructor { delete[] $$.text; } virtual_interface_identifier
%type <data_type>  simple_packed_type
%type <data_type>  class_scope
%type <data_type>  interconnect_implicit_type
%type <struct_member>  struct_union_member
%type <struct_members> struct_union_member_list
%type <struct_type>    struct_data_type
%type <packed_signing> packed_signing

%type <class_declaration_extends> class_declaration_extends_opt class_extends_arguments_opt
%type <class_declaration_start> class_declaration_start
%destructor { delete[] $$.text; } class_declaration_start
%type <flag> class_final_specifier_opt
%type <parmvalue> class_extends_type_params_opt
%type <data_type> interface_class_type
%type <data_types> class_declaration_implements_opt interface_class_extends_opt
%type <data_types> interface_class_type_list

%type <property_qualifier> class_item_qualifier property_qualifier
%type <property_qualifier> class_item_qualifier_list property_qualifier_list
%type <property_qualifier> class_item_qualifier_opt property_qualifier_opt
%type <property_qualifier> random_qualifier random_qualifier_opt
%type <flag> virtual_class_item

%type <ranges> variable_dimension
%type <ranges> dimensions_opt dimensions

%type <nettype>  net_type net_type_opt net_type_or_var net_type_or_var_opt
%type <gatetype> gatetype switchtype
%type <porttype> port_direction port_direction_opt
%type <tf_port_direction> tf_port_direction_opt
%type <tf_port_direction> tf_port_direction
%type <tf_port_direction> tf_port_ref_direction
%type <vartype> integer_vector_type
%type <parmvalue> parameter_value_opt
%type <parmvalue> type_parameter_value

%type <event_exprs> event_expression_list wait_order_event_list
%type <event_exprs> block_event_expression_list
%type <event_expr> event_expression block_event_expression
%type <event_expr> explicit_event_expression
%type <expr> event_actual
%type <event_exprs> event_actual_list event_actual_operand event_actual_atom checker_event_actual_list
%destructor { delete $$; } event_actual
%destructor { if ($$) { PEEventList events(std::move(*$$)); delete $$; } }
  event_actual_list event_actual_operand event_actual_atom checker_event_actual_list
%type <event_statement> event_control
%type <statement> statement statement_item statement_item_unmarked statement_or_null
%type <statement> compressed_statement
%type <statement> loop_statement for_step for_step_opt jump_statement
%type <statement> concurrent_assertion_statement
%type <statement> deferred_immediate_assertion_statement
%type <statement> simple_immediate_assertion_statement
%type <statement> procedural_assertion_statement
%type <statement_list> statement_or_null_list statement_or_null_list_opt
%type <statement_list> parallel_statement_or_null_list parallel_statement_or_null_list_opt
%type <statement> parallel_statement_or_null

%type <statement> analog_statement

%type <subroutine_call> subroutine_call

%type <join_keyword> join_keyword

%type <letter> spec_polarity
%type <specify_terminal> specify_path_terminal
%type <letter> polarity_operator
%type <specify_terminals> specify_path_identifiers
%destructor { delete $$; } specify_path_terminal specify_path_identifiers

%type <specpath> specify_simple_path specify_simple_path_decl
%type <specpath> specify_edge_path specify_edge_path_decl

%type <real_type> non_integer_type
%type <sva_count> sva_action_start
%type <int_val> assert_or_assume
%type <int_val> deferred_mode
%type <int_val> sva_int_local_declarations
%type <atom_type> atom_type
%type <int_val> module_start module_end
%type <text> module_identifier

%type <lifetime> lifetime lifetime_opt

%type <case_quality> unique_priority if_qualifier

%type <genvar_iter> genvar_iteration

%type <package> package_scope

%type <letter> compressed_operator

%type <typedef_basic_type> typedef_basic_type

%token K_TAND
%nonassoc K_PLUS_EQ K_MINUS_EQ K_MUL_EQ K_DIV_EQ K_MOD_EQ K_AND_EQ K_OR_EQ
%nonassoc K_XOR_EQ K_LS_EQ K_RS_EQ K_RSS_EQ K_NB_TRIGGER
%right K_TRIGGER K_LEQUIV
%precedence K_dist
%precedence pattern_subject_identifier
%right '?' ':'
/* Continue a predicate inside an alternative before reducing the outer
   ternary. End a &&& clause before '?', unless a matches pattern follows. */
%left K_TAND
%precedence COND_TAND_PREC
%precedence K_matches
%left K_LOR
%left K_LAND
%left '|'
%left '^' K_NXOR K_NOR
%left '&' K_NAND
%left K_EQ K_NE K_CEQ K_CNE K_WEQ K_WNE
  /* IEEE 1800-2017 Table 11-2: inside sits at the relational level,
     binding tighter than equality/&&/|| (a && b inside {c,d} parses
     as a && (b inside {c,d})). */
%left K_GE K_LE '<' '>' K_inside
%left K_LS K_RS K_RSS
%left '+' '-'
%left '*' '/' '%'
%left K_POW
%left UNARY_PREC


 /* to resolve dangling else ambiguity. */
%nonassoc less_than_K_else
%nonassoc K_else

 /* Resolve both exclude-(... and an attributed hierarchy call followed by
    its explicit iterator parentheses in statement context. */
%nonassoc attr_list_before_call_parens
%nonassoc '('
%nonassoc K_exclude

 /* to resolve timeunits declaration/redeclaration ambiguity */
%nonassoc no_timeunits_declaration
%nonassoc one_timeunits_declaration
%nonassoc K_timeunit K_timeprecision

/* A procedural `const' after a declaration can be parsed either as the next
   block item or, after the long-standing declaration/statement ambiguity has
   ended the block-item list, by the statement-context declaration rule. Give
   the token precedence over ending that list so the added standards form does
   not create unresolved shift/reduce conflicts. */
%nonassoc block_item_decls_done
%nonassoc K_const

 /* A named assertion declaration can begin either with the optional-empty
    property clock or with an `int name;' assertion-variable declaration.
    Likewise, after shifting `int' in a sequence body, IDENTIFIER separates a
    declaration from the built-in type's expression uses.  Give the concrete
    declaration prefix its normal shift preference explicitly, so these two
    standard declaration/expression ambiguities do not add parser conflicts. */
%precedence sva_decl_expr_start
%precedence K_int
%precedence IDENTIFIER
/* When a composite sequence in a sequence declaration is followed by ##,
   continue the sequence instead of prematurely reducing it to the complete
   property_expr alternative. This is Bison's existing default-shift choice,
   made explicit so the focused declaration route adds no parser conflict. */
%precedence sva_seq_comb_done
%precedence K_CYCLE_DELAY

/* In a parenthesized sequence, close the group before reducing to a
   complete sequence expression. At a comma after a directly written
   expression, shift into the existing sequence match-item productions. */
%precedence sva_group_operand
/* IEEE 1800 Table 16-3, in increasing precedence. */
%precedence sva_property_low
%right K_implies
/* Preserve the existing conditional-event parse for a bare `a iff b'
   actual. Named-property binding also recognizes its property reading. */
%right K_iff
%precedence sva_property_unary
%precedence ')' ','

%%


/* IEEE1800-2005: A.1.2 */
  /* source_text ::= [ timeunits_declaration ] { description } */
 source_text
   : timeunits_declaration_opt
       { pform_set_scope_timescale(yyloc); }
     file_import_list description_list
   | timeunits_declaration_opt
       { pform_set_scope_timescale(yyloc); }
     description_list
   | /* empty */
   ;

file_import_list
  : file_import_item
  | file_import_list file_import_item
  ;

file_import_item
  : package_import_declaration
  ;

assert_or_assume
  : K_assert
      { $$ = 1; } /* IEEE1800-2012: Table 20-7 */
  | K_assume
      { $$ = 4; } /* IEEE1800-2012: Table 20-7 */
  ;

assertion_item /* IEEE1800-2012: A.6.10 */
  : concurrent_assertion_item
  | deferred_immediate_assertion_item
  ;

assignment_pattern /* IEEE1800-2005: A.6.7.1 */
  : K_LP expression_list_proper '}'
      { PEAssignPattern*tmp = new PEAssignPattern(*$2);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  | K_LP assignment_pattern_named_list '}'
      { PEAssignPattern*tmp = new PEAssignPattern(*$2);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  | K_LP '}'
      { pform_check_empty_assignment_pattern_(@1);
	PEAssignPattern*tmp = new PEAssignPattern;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
    /* Replication form: '{N{val0, val1, ...}} â€” IEEE 1800-2012 A.6.7.1 */
  | K_LP expression '{' expression_list_proper '}' '}'
      { PEAssignPattern*tmp = new PEAssignPattern($2, *$4);
	FILE_NAME(tmp, @1);
	delete $4;
	$$ = tmp;
      }
  | K_LP expression '{' '}' '}'
      { pform_check_empty_assignment_pattern_(@1);
	std::list<PExpr*> empty;
	PEAssignPattern*tmp = new PEAssignPattern($2, empty);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

  /* Keyed assignment pattern: '{key: val, ..., default: val}.

     IEEE 1800-2017/2023 10.9 permits an array key to be any constant
     expression.  Keeping only IDENTIFIER and number alternatives happened
     to cover structure members and fixed integer indices, but rejected the
     associative-array literals used by real DV code, including string keys
     and package-qualified enum keys (7.9.11).  Parse the complete expression
     here; the typed elaborator below decides whether it denotes a structure
     member, a fixed-array index, or an associative key and enforces the
     required constancy in that context. */
assignment_pattern_named_list
  : K_default ':' expression
      { $$ = new std::list<assignment_pattern_item_t>;
	assignment_pattern_item_t item;
	item.key.kind = assignment_pattern_key_t::DEFAULT;
	item.value = $3;
	$$->push_back(item);
      }
  | expression ':' expression
      { $$ = new std::list<assignment_pattern_item_t>;
	assignment_pattern_item_t item;
	if (PETypename*key_type = dynamic_cast<PETypename*>($1)) {
	      item.key.kind = assignment_pattern_key_t::TYPE;
	      item.key.type = key_type->get_type();
	      delete key_type;
	} else {
	      item.key.kind = assignment_pattern_key_t::EXPR;
	      item.key.expr = $1;
	}
	item.value = $3;
	$$->push_back(item);
      }
  | assignment_pattern_named_list ',' K_default ':' expression
      { assignment_pattern_item_t item;
	item.key.kind = assignment_pattern_key_t::DEFAULT;
	item.value = $5;
	$1->push_back(item);
	$$ = $1;
      }
  | assignment_pattern_named_list ',' expression ':' expression
      { assignment_pattern_item_t item;
	if (PETypename*key_type = dynamic_cast<PETypename*>($3)) {
	      item.key.kind = assignment_pattern_key_t::TYPE;
	      item.key.type = key_type->get_type();
	      delete key_type;
	} else {
	      item.key.kind = assignment_pattern_key_t::EXPR;
	      item.key.expr = $3;
	}
	item.value = $5;
	$1->push_back(item);
	$$ = $1;
      }
  ;

  /* Some rules have a ... [ block_identifier ':' ] ... part. This
     implements it in a LALR way. */
block_identifier_opt /* */
  : IDENTIFIER ':'
      { pform_sva_set_assertion_label($1, @1.first_line, @1.first_col,
				      @1.text);
	pform_sva_push_immediate_assertion_context($1, @1.first_line,
						   @1.first_col, @1.text);
	$$ = $1; }
  |
      { pform_sva_set_assertion_label(0, 0, 0);
	pform_sva_push_immediate_assertion_context(0, 0, 0);
	$$ = 0; }
  ;

class_declaration /* IEEE1800-2017: A.1.2, A.1.2.1 */
  : class_declaration_start class_declaration_body
      { pform_end_class_declaration(@2); }
    class_declaration_endlabel_opt
      { check_end_label(@4, $1.interface_class ? "interface class" : "class",
			$1.text, $4);
	delete[] $1.text;
      }
  ;

class_final_specifier_opt
  : ':' K_final { $$ = true; }
  | { $$ = false; }
  ;

/* Complete both declaration headers before entering one shared body state.
   Apart from avoiding duplicated class-item conflicts, this is important for
   `interface name' versus `interface class name': the lexer supplies the
   distinct K_interface_class first token only when `class' follows. */
class_declaration_start
  : K_virtual_opt K_class class_final_specifier_opt lifetime_opt identifier_name class_type_parameter_port_list_opt class_declaration_extends_opt class_declaration_implements_opt ';'
      { /* Up to 1800-2017 the grammar in the LRM allowed an optional lifetime
	 * qualifier for class declarations. But the LRM never specified what
	 * this qualifier should do. Starting with 1800-2023 the qualifier has
	 * been removed from the grammar. Allow it for backwards compatibility,
	 * but print a warning.
	 */
	if ($4 != LexicalScope::INHERITED) {
	      cerr << @1 << ": warning: Class lifetime qualifier is deprecated "
			    "and has no effect." << endl;
	      warn_count += 1;
	}
	perm_string name = lex_strings.make($5);
	class_type_t *class_type= new class_type_t(name);
	class_type->final_class = $3;
	FILE_NAME(class_type, @5);
	if ($3 && !sv_require_feature(class_type, SVF_CLASS_FINAL))
	      error_count += 1;
	pform_set_typedef(@5, name, class_type, nullptr);
	pform_start_class_declaration(@2, class_type, $7.type, $7.args, $1,
				      false, $8, $7.default_args);

	/* Register class parameters in class scope so they can be
	 * referenced inside the class body. */
	if (!pending_class_params.empty()) {
	      pform_start_parameter_port_list();
	      for (std::vector<pending_class_param_t>::iterator cur = pending_class_params.begin()
			 ; cur != pending_class_params.end() ; ++cur) {
		    pform_set_parameter(@5, cur->name, false, cur->is_type,
					cur->data_type, cur->udims, cur->expr, 0,
					cur->restriction);
		    cur->data_type = 0;
		    cur->expr = 0;
		    cur->udims = 0;
	      }
	      pform_end_parameter_port_list();
	}
	clear_pending_class_params();
	if ($6) delete $6;
	$$.text = $5;
	$$.interface_class = false;
      }
  | K_interface_class K_class identifier_name class_type_parameter_port_list_opt interface_class_extends_opt ';'
      {
	/* IEEE 1800-2017 8.26 prohibited an interface class from being
	 * nested within any class. IEEE 1800-2023 8.26 permits nesting in an
	 * ordinary class, but still prohibits nesting within an interface
	 * class. Check all enclosing class scopes so an ordinary class nested
	 * in an interface class does not hide the prohibited nesting. */
	bool enclosing_class = false;
	bool enclosing_interface_class = false;
	for (LexicalScope* scope = pform_peek_scope(); scope;
	     scope = scope->parent_scope()) {
	      PClass* enclosing = dynamic_cast<PClass*>(scope);
	      if (!enclosing)
		    continue;
	      enclosing_class = true;
	      if (enclosing->type && enclosing->type->interface_class)
		    enclosing_interface_class = true;
	}
	if ((generation_flag < GN_VER2023 && enclosing_class)
	    || enclosing_interface_class)
	      yyerror(@1, "error: An interface class cannot be nested within this class (IEEE 1800-2017/2023 8.26).");

	perm_string name = lex_strings.make($3);
	class_type_t *class_type = new class_type_t(name);
	FILE_NAME(class_type, @3);
	pform_set_typedef(@3, name, class_type, nullptr);
	/* Interface classes are abstract by definition (8.26), but retain a
	 * distinct flag so ordinary virtual classes are not mistaken for
	 * interface types by relation and cast checks. */
	pform_start_class_declaration(@2, class_type, nullptr, nullptr, true,
				      true, $5);

	if (!pending_class_params.empty()) {
	      pform_start_parameter_port_list();
	      for (std::vector<pending_class_param_t>::iterator cur = pending_class_params.begin()
			 ; cur != pending_class_params.end() ; ++cur) {
		    pform_set_parameter(@4, cur->name, false, cur->is_type,
					cur->data_type, cur->udims, cur->expr, 0,
					cur->restriction);
		    cur->data_type = 0;
		    cur->expr = 0;
		    cur->udims = 0;
	      }
	      pform_end_parameter_port_list();
	}
	clear_pending_class_params();
	if ($4) delete $4;
	$$.text = $3;
	$$.interface_class = true;
      }
  ;

class_declaration_body
  : class_items_opt K_endclass
  ;

class_type_parameter_port_list_opt
  : '#' '('
      { clear_pending_class_params(); }
    class_type_parameter_port_list ')'
      { $$ = $4; }
  |
      { clear_pending_class_params();
	$$ = 0;
      }
  ;

class_type_parameter_port_list
  : class_type_parameter_port_item
      { $$ = $1; }
  | class_type_parameter_port_list ',' class_type_parameter_port_item
      { std::list<pform_ident_t>*tmp = $1;
	if ($3) {
	      tmp->splice(tmp->end(), *$3);
	      delete $3;
	}
	$$ = tmp;
      }
  ;

class_type_parameter_port_item
  : K_type IDENTIFIER initializer_opt
      { mark_lazy_virtual_interface_default_($3);
	pending_class_param_t tmp = { lex_strings.make($2), true, 0, $3, 0,
				      type_parameter_restriction_t::NONE };
	pending_class_params.push_back(tmp);
	$$ = list_from_identifier($2, @2.lexical_pos);
      }
  | K_type class_type_parameter_restriction IDENTIFIER initializer_opt
      { mark_lazy_virtual_interface_default_($4);
	pending_class_param_t tmp = { lex_strings.make($3), true, 0, $4, 0, $2 };
	pending_class_params.push_back(tmp);
	$$ = list_from_identifier($3, @3.lexical_pos);
      }
  | K_parameter K_type class_type_parameter_restriction IDENTIFIER initializer_opt
      { mark_lazy_virtual_interface_default_($5);
	pending_class_param_t tmp = { lex_strings.make($4), true, 0, $5, 0, $3 };
	pending_class_params.push_back(tmp);
	$$ = list_from_identifier($4, @4.lexical_pos);
      }
  /* Support shorthand continuation after a type parameter, e.g.
     #(type KEY=int, T=uvm_void) */
  | IDENTIFIER dimensions_opt initializer_opt
      { if (!pending_class_params.empty() && pending_class_params.back().is_type) {
	      if ($2 && !$2->empty()) {
		    yyerror(@1, "error: A type parameter cannot have an array dimension.");
		    for (pform_range_t&dim : *$2) {
			  delete dim.first;
			  delete dim.second;
		    }
		    delete $2;
	      }
	      mark_lazy_virtual_interface_default_($3);
	      pending_class_param_t tmp = { lex_strings.make($1), true, 0, $3, 0,
					     type_parameter_restriction_t::NONE };
	      pending_class_params.push_back(tmp);
	      $$ = list_from_identifier($1, @1.lexical_pos);
	} else if (!pending_class_params.empty()) {
	      /* A comma-separated value parameter continues the preceding
	       * declaration's type (including an implicit type), e.g.
	       * `#(parameter int A=1, B=2)' and `#(parameter A, B)'. The
	       * parse-form type is immutable and deliberately shared by the
	       * formals; clear_pending_class_params deletes shared types once on
	       * an aborted declaration. */
	      pending_class_param_t tmp = { lex_strings.make($1), false,
		    pending_class_params.back().data_type, $3, $2,
		    type_parameter_restriction_t::NONE };
	      pending_class_params.push_back(tmp);
	      $$ = list_from_identifier($1, @1.lexical_pos);
	} else {
	      yyerror(@1, "error: Class parameter %s is missing an explicit type/parameter qualifier.", $1);
	      pending_class_param_t tmp = { lex_strings.make($1), false, 0, $3, $2,
					     type_parameter_restriction_t::NONE };
	      pending_class_params.push_back(tmp);
	      $$ = list_from_identifier($1, @1.lexical_pos);
	}
      }
  | K_parameter K_type IDENTIFIER initializer_opt
      { mark_lazy_virtual_interface_default_($4);
	pending_class_param_t tmp = { lex_strings.make($3), true, 0, $4, 0,
				      type_parameter_restriction_t::NONE };
	 pending_class_params.push_back(tmp);
	$$ = list_from_identifier($3, @3.lexical_pos);
      }
  | data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
	      { pending_class_param_t tmp = { lex_strings.make($2), false, $1, $4, $3,
					      type_parameter_restriction_t::NONE };
	 pending_class_params.push_back(tmp);
	$$ = list_from_identifier($2, @2.lexical_pos);
      }
  | K_parameter data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
	      { pending_class_param_t tmp = { lex_strings.make($3), false, $2, $5, $4,
					      type_parameter_restriction_t::NONE };
	 pending_class_params.push_back(tmp);
	$$ = list_from_identifier($3, @3.lexical_pos);
      }
  ;

class_type_parameter_restriction
  : K_enum
	{ $$ = type_parameter_restriction_t::ENUM; }
  | K_struct
	{ $$ = type_parameter_restriction_t::STRUCT; }
  | K_union
	{ $$ = type_parameter_restriction_t::UNION; }
  | K_class
	{ $$ = type_parameter_restriction_t::CLASS; }
  | K_interface_class K_class
	{ $$ = type_parameter_restriction_t::INTERFACE_CLASS; }
  ;

class_constraint /* IEEE1800-2005: A.1.8 */
  : constraint_prototype
  | constraint_declaration
  ;

  // This is used in places where a new type can be declared or an existig type
  // is referenced. E.g. typedefs.
identifier_name
  : IDENTIFIER { $$ = $1; }
  | TYPE_IDENTIFIER { $$ = $1.text; }
  ;

nettype_declaration_name
  : identifier_name { $$ = $1; }
  | NETTYPE_IDENTIFIER { $$ = $1.text; }
  ;

nettype_name_component
  : IDENTIFIER { $$ = $1; }
  | TYPE_IDENTIFIER { $$ = $1.text; }
  | NETTYPE_IDENTIFIER { $$ = $1.text; }
  ;

nettype_scope_path
  : nettype_name_component
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	delete[]$1;
      }
  | nettype_scope_path K_SCOPE_RES nettype_name_component
      { $1->push_back(name_component_t(lex_strings.make($3)));
	delete[]$3;
	$$ = $1;
      }
  ;

nettype_resolution_name
  : nettype_scope_path
      { $$ = new pform_scoped_name_t(*$1);
	delete $1;
      }
  | package_scope nettype_scope_path
      { lex_in_package_scope(0);
	$$ = new pform_scoped_name_t($1, *$2);
	delete $2;
      }
  ;

nettype_resolution_opt
  : K_with nettype_resolution_name { $$ = $2; }
  | { $$ = nullptr; }
  ;

  /* The endlabel after a class declaration is a little tricky because
     the class name is detected by the lexor as a TYPE_IDENTIFIER if it
     does indeed match a name. */
class_declaration_endlabel_opt
  : ':' identifier_name { $$ = $2; }
  | { $$ = 0; }
  ;

  /* This rule implements [ extends class_type ] in the
     class_declaration. It is not a rule of its own in the LRM.

     Note that for this to be correct, the identifier after the
     extends keyword must be a class name. Therefore, match
     TYPE_IDENTIFIER instead of IDENTIFIER, and this rule will return
     a data_type. */

class_declaration_extends_opt /* IEEE1800-2005: A.1.2 */
  : K_extends ps_type_identifier class_extends_type_params_opt class_extends_arguments_opt
      { if (typeref_t*tmp = dynamic_cast<typeref_t*>($2)) {
	      /* A package-qualified ps_type_identifier consumes its own
	       * #(...) before this outer optional production.  Preserve those
	       * arguments when $3 is absent instead of silently selecting every
	       * class default. */
	      if ($3) {
		    if (tmp->parameter_values()) {
			  yyerror(@3, "error: A class type may have only one parameter value assignment.");
			  delete_parmvalue_t($3);
		    } else {
			  tmp->set_parameter_values($3);
		    }
	      }
	} else
	      delete_parmvalue_t($3);
	$$.type = $2;
	$$.args = $4.args;
	$$.default_args = $4.default_args;
      }
  | K_extends IDENTIFIER class_extends_type_params_opt class_extends_arguments_opt
      { type_parameter_t*tmp = new type_parameter_t(lex_strings.make($2));
	FILE_NAME(tmp, @2);
	delete_parmvalue_t($3);
	$$.type = tmp;
	$$.args = $4.args;
	$$.default_args = $4.default_args;
	delete[]$2;
      }
  |
	  { $$ = {nullptr, nullptr, false};
      }
  ;

class_extends_arguments_opt
  : argument_list_parens_opt
	  { $$.type = nullptr;
	    $$.args = $1;
	    $$.default_args = false;
	  }
  | '(' K_default ')'
	  { $$.type = nullptr;
	    $$.args = new std::list<named_pexpr_t>;
	    $$.default_args = true;
	  }
  ;

class_declaration_implements_opt /* IEEE1800-2017: A.1.2 */
  : K_implements interface_class_type_list
      { $$ = $2; }
  |
      { $$ = new std::list<data_type_t*>; }
  ;

interface_class_extends_opt /* IEEE1800-2017: A.1.2.1 */
  : K_extends interface_class_type_list
      { $$ = $2; }
  |
      { $$ = new std::list<data_type_t*>; }
  ;

interface_class_type_list
  : interface_class_type
      { $$ = new std::list<data_type_t*>;
	$$->push_back($1);
      }
  | interface_class_type_list ',' interface_class_type
      { $1->push_back($3);
	$$ = $1;
      }
  ;

interface_class_type
  : ps_type_identifier class_extends_type_params_opt
      { if (typeref_t*tmp = dynamic_cast<typeref_t*>($1)) {
	      if (tmp->typedef_ref() && !tmp->typedef_ref()->get_data_type())
		    yyerror(@1, "error: A forward-declared interface class cannot be used in an extends or implements list.");
	      /* As with an ordinary extends clause, package-qualified names may
	       * already own the parameter values parsed as part of $1. */
	      if ($2) {
		    if (tmp->parameter_values()) {
			  yyerror(@2, "error: An interface class type may have only one parameter value assignment.");
			  delete_parmvalue_t($2);
		    } else {
			  tmp->set_parameter_values($2);
		    }
	      }
	} else {
	      delete_parmvalue_t($2);
	}
	$$ = $1;
      }
  | IDENTIFIER class_extends_type_params_opt
      { type_parameter_t*tmp = new type_parameter_t(lex_strings.make($1));
	FILE_NAME(tmp, @1);
	delete_parmvalue_t($2);
	yyerror(@1, "error: An extends or implements entry must name an explicit interface class type, not a type parameter or unknown identifier.");
	$$ = tmp;
	delete[] $1;
      }
  ;

class_extends_type_params_opt
  : type_parameter_value
      { $$ = $1; }
  |
      { $$ = 0; }
  ;

  /* The class_items_opt and class_items rules together implement the
     rule snippet { class_item } (zero or more class_item) of the
     class_declaration. */
class_items_opt /* IEEE1800-2005: A.1.2 */
  : class_items
  |
  ;

class_items /* IEEE1800-2005: A.1.2 */
  : class_items class_item
  | class_item
  ;

/* IEEE 1800-2017 19.3: covergroup constructor formals have a scope
   belonging to that covergroup, not to the class that contains the
   covergroup property. Keep an unbound function-like scope active while
   parsing the covergroup body so references such as `option.name = name`
   see the constructor formal, then retain the port declarations for the
   synthesized covergroup class. */
class_cg_port_prefix
  : K_covergroup IDENTIFIER
      { pform_class_covergroup_set_extends(nullptr);
	current_function = pform_push_function_scope_unbound(
            @2, $2, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt
      { if ($4) current_function->set_ports($4);
	cov_capture_ctor_ports_(@1, $4, pending_cg_ctor_names_,
				pending_cg_ctor_types_,
				pending_cg_ctor_is_ref_,
				pending_cg_ctor_defaults_);
	$$ = $2;
      }
  | K_covergroup K_extends IDENTIFIER
      {
	pform_class_covergroup_set_extends($3);
	current_function = pform_push_function_scope_unbound(
	      @3, $3, LexicalScope::INHERITED, false);
	if (!sv_require_feature(current_function, SVF_COVERGROUP_INHERITANCE))
	      error_count += 1;
	$$ = $3;
      }
  ;

/* Standalone covergroups declared in a module or interface need the same
   private constructor-formal scope as class and package covergroups. Without
   it, tf_port_list_parens_opt registers every constructor formal in the
   enclosing module/interface, so two independent covergroups that both use a
   conventional name such as `bus_event` spuriously collide. Keep the scope
   active through the body so its expressions bind the constructor formals. */
module_cg_port_prefix
  : K_covergroup IDENTIFIER
      { current_function = pform_push_function_scope_unbound(
            @2, $2, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt
      { if ($4) current_function->set_ports($4);
	cov_capture_ctor_ports_(@1, $4, pending_cg_ctor_names_,
				pending_cg_ctor_types_,
				pending_cg_ctor_is_ref_,
				pending_cg_ctor_defaults_);
	$$ = $2;
      }
  ;

class_item /* IEEE1800-2005: A.1.8 */

    /* IEEE1800 A.1.8: class_constructor_declaration */
  : class_declaration

  | method_qualifier_opt K_function K_new
      { assert(current_function==0);
	current_function = pform_push_constructor_scope(@3);
      }
    tf_port_list_parens_opt ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endfunction endnew_opt
      { current_function->set_ports($5);
	pform_set_constructor_return(current_function);
	pform_set_this_class(@3, current_function);
	current_function_set_statement(@3, $8);
	pform_pop_scope();
	current_function = 0;
      }
  | K_protected K_function K_new
      { assert(current_function==0);
	current_function = pform_push_constructor_scope(@3);
      }
    tf_port_list_parens_opt ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endfunction endnew_opt
      { current_function->set_ports($5);
	pform_set_constructor_return(current_function);
	pform_set_this_class(@3, current_function);
	current_function_set_statement(@3, $8);
	pform_pop_scope();
	current_function = 0;
      }

    /* IEEE1800-2017: A.1.9 Class items: Class properties... */

  | property_qualifier_opt data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@2, $1, $2, $3); }
  | property_qualifier_opt K_var K_type '(' K_this ')' list_of_variable_decl_assignments ';'
      { PEIdent*ident = new PEIdent(perm_string::literal(THIS_TOKEN), UINT_MAX);
	FILE_NAME(ident, @5);
	type_reference_t*type = new type_reference_t(ident);
	FILE_NAME(type, @3);
	pform_class_property(@3, $1, type, $7);
      }
  | property_qualifier_opt IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@2, $2);
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@2, type);
	      pform_class_property(@2, $1, tmp, $3);
	} else {
	      yyerror(@2, "error: %s doesn't name a type.", $2);
	}
	delete[] $2;
      }
  | property_qualifier_opt IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@2, $2);
	if (!type) {
	      /* Allow parser progress for built-in/convenience class-like types
	         that may not yet be registered as typedefs (e.g. mailbox). */
	      pform_forward_typedef(@2, lex_strings.make($2), typedef_t::CLASS);
	      type = pform_test_type_identifier(@2, $2);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@2, type, nullptr, $3);
	      pform_class_property(@2, $1, tmp, $4);
	} else {
	      yyerror(@2, "error: %s doesn't name a type.", $2);
	}
	delete[] $2;
      }

  | K_const class_item_qualifier_opt data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@1, $2 | property_qualifier_t::make_const(), $3, $4); }
  | class_item_qualifier_list K_const data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@2, $1 | property_qualifier_t::make_const(), $3, $4); }

  | property_qualifier_opt K_event event_variable_list ';'
      { /* IEEE 1800-2017 18.4: rand/randc is restricted to integral
	 * types; `event` is not one, so `rand event e;` is illegal. This
	 * qualifier never reaches a class property record at all (events
	 * are pform_make_events(), not pform_class_property()), so it has
	 * to be checked here or it silently vanishes with no diagnostic. */
	if ($1.test_rand() || $1.test_randc())
	      yyerror(@2, "error: event properties cannot be declared %s "
			  "(IEEE 1800-2017 18.4 restricts rand/randc to "
			  "integral types).", $1.test_randc() ? "randc" : "rand");
	if ($3) pform_make_events(@2, $3,
		$1.test_static() ? IVL_VLT_STATIC : IVL_VLT_INHERITED);
      }

  | K_local K_static data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@1,
			     property_qualifier_t::make_local() |
			     property_qualifier_t::make_static(),
			     $3, $4);
      }
  | K_static K_local data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@1,
			     property_qualifier_t::make_local() |
			     property_qualifier_t::make_static(),
			     $3, $4);
      }
  | K_local K_static IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@3, $3);
	if (!type) {
	      pform_forward_typedef(@3, lex_strings.make($3), typedef_t::CLASS);
	      type = pform_test_type_identifier(@3, $3);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@3, type, nullptr, $4);
	      pform_class_property(@3,
				   property_qualifier_t::make_local() |
				   property_qualifier_t::make_static(),
				   tmp, $5);
	} else {
	      yyerror(@3, "error: %s doesn't name a type.", $3);
	}
	delete[]$3;
      }
  | K_static K_local IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@3, $3);
	if (!type) {
	      pform_forward_typedef(@3, lex_strings.make($3), typedef_t::CLASS);
	      type = pform_test_type_identifier(@3, $3);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@3, type, nullptr, $4);
	      pform_class_property(@3,
				   property_qualifier_t::make_local() |
				   property_qualifier_t::make_static(),
				   tmp, $5);
	} else {
	      yyerror(@3, "error: %s doesn't name a type.", $3);
	}
	delete[]$3;
      }
  | K_protected K_static data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@1,
			     property_qualifier_t::make_protected() |
			     property_qualifier_t::make_static(),
			     $3, $4);
      }
  | K_static K_protected data_type list_of_variable_decl_assignments ';'
      { pform_class_property(@1,
			     property_qualifier_t::make_protected() |
			     property_qualifier_t::make_static(),
			     $3, $4);
      }

    /* `virtual` also starts a virtual method declaration in a class.
       Preserve an explicit path after a nonempty class-item qualifier so
       legal properties such as `local virtual interface bus_if vif;` do
       not commit to the method grammar (IEEE 1800-2017/2023 8.5, 25.9). */
  | class_item_qualifier_opt K_virtual virtual_interface_type
    list_of_variable_decl_assignments ';'
      { pform_class_property(@3, $1, $3, $4); }

    /* IEEEE1800-2017: A.1.9 Class items: class_item ::= { property_qualifier} data_declaration */

    /* TODO: Restrict the access based on the property qualifier. */
  | property_qualifier_opt type_declaration

    /* IEEE1800-1017: A.1.9 Class items: Class methods... */

  | method_qualifier_opt task_declaration
      { /* The task_declaration rule puts this into the class */ }

  | method_qualifier_opt function_declaration
      { /* The function_declaration rule puts this into the class */ }

  | K_virtual virtual_class_item
      { if ($2) pform_mark_recent_class_method_virtual(); }

  | method_qualifier_opt class_item_qualifier_opt task_declaration
      { pform_set_recent_class_method_qualifiers($2); }

  | method_qualifier_opt class_item_qualifier_opt function_declaration
      { pform_set_recent_class_method_qualifiers($2); }

  | class_item_qualifier_opt method_qualifier_opt task_declaration
      { pform_set_recent_class_method_qualifiers($1); }

  | class_item_qualifier_opt method_qualifier_opt function_declaration
      { pform_set_recent_class_method_qualifiers($1); }

  | class_item_qualifier_opt K_virtual task_declaration
      { pform_set_recent_class_method_qualifiers($1);
        pform_mark_recent_class_method_virtual(); }

  | class_item_qualifier_opt K_virtual function_declaration
      { pform_set_recent_class_method_qualifiers($1);
        pform_mark_recent_class_method_virtual(); }

  | class_item_qualifier_opt task_declaration
      { pform_set_recent_class_method_qualifiers($1); }

  | class_item_qualifier_opt function_declaration
      { pform_set_recent_class_method_qualifiers($1); }
  | K_protected task_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_protected()); }
  | K_protected function_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_protected()); }
  | K_protected K_static task_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_protected() | property_qualifier_t::make_static()); }
  | K_protected K_static function_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_protected() | property_qualifier_t::make_static()); }
  | K_static K_protected task_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_protected() | property_qualifier_t::make_static()); }
  | K_static K_protected function_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_protected() | property_qualifier_t::make_static()); }
  | K_local K_static task_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_local() | property_qualifier_t::make_static()); }
  | K_local K_static function_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_local() | property_qualifier_t::make_static()); }
  | K_static K_local task_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_local() | property_qualifier_t::make_static()); }
  | K_static K_local function_declaration
      { pform_set_recent_class_method_qualifiers(property_qualifier_t::make_local() | property_qualifier_t::make_static()); }

    /* Pure method prototypes in virtual classes. */
  | K_pure method_qualifier_opt class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@3, $5, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($3);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	current_function->set_return($4);
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $5;
      }
  | K_pure method_qualifier_opt class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@3, $4, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($3);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($6);
	pform_set_this_class(@4, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $4;
      }
  | K_pure K_virtual class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@3, $5, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($3);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	current_function->set_return($4);
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $5;
      }
  | K_pure K_virtual class_item_method_task_keyword lifetime_opt IDENTIFIER
      { current_task = pform_push_task_scope(@3, $5, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($3);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }
  | K_pure K_protected K_virtual class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($4);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	current_function->set_interface_qualifier_valid(false);
	current_function->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_pure K_virtual K_protected class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($4);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	current_function->set_interface_qualifier_valid(false);
	current_function->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_pure K_protected K_virtual class_item_method_task_keyword lifetime_opt IDENTIFIER
      { current_task = pform_push_task_scope(@4, $6, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($4);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($8);
	current_task->set_interface_qualifier_valid(false);
	current_task->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@6, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $6;
      }
  | K_pure K_virtual K_protected class_item_method_task_keyword lifetime_opt IDENTIFIER
      { current_task = pform_push_task_scope(@4, $6, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($4);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($8);
	current_task->set_interface_qualifier_valid(false);
	current_task->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@6, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $6;
      }
  | K_pure method_qualifier_opt class_item_qualifier_opt class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($4);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	current_function->set_interface_qualifier_valid($3.mask() == 0);
	current_function->set_method_qualifiers($3);
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_pure method_qualifier_opt class_item_qualifier_opt class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($4);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	current_task->set_interface_qualifier_valid($3.mask() == 0);
	current_task->set_method_qualifiers($3);
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }
  | K_pure K_virtual class_item_qualifier_opt class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($4);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	current_function->set_interface_qualifier_valid($3.mask() == 0);
	current_function->set_method_qualifiers($3);
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_pure K_virtual class_item_qualifier_opt class_item_method_task_keyword lifetime_opt IDENTIFIER
      { current_task = pform_push_task_scope(@4, $6, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($4);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($8);
	current_task->set_interface_qualifier_valid($3.mask() == 0);
	current_task->set_method_qualifiers($3);
	pform_set_this_class(@6, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $6;
      }
  | K_pure class_item_qualifier_opt method_qualifier_opt class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($4);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	current_function->set_interface_qualifier_valid($2.mask() == 0);
	current_function->set_method_qualifiers($2);
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_pure class_item_qualifier_opt method_qualifier_opt class_item_method_task_keyword lifetime_opt IDENTIFIER
      { current_task = pform_push_task_scope(@4, $6, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($4);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($8);
	current_task->set_interface_qualifier_valid($2.mask() == 0);
	current_task->set_method_qualifiers($2);
	pform_set_this_class(@6, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $6;
      }
  | K_pure class_item_qualifier_opt K_virtual class_item_method_function_keyword data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_method_override_specifiers($4);
	current_function->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	current_function->set_interface_qualifier_valid($2.mask() == 0);
	current_function->set_method_qualifiers($2);
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_pure class_item_qualifier_opt K_virtual class_item_method_task_keyword lifetime_opt IDENTIFIER
      { current_task = pform_push_task_scope(@4, $6, LexicalScope::INHERITED);
	current_task->set_method_override_specifiers($4);
	current_task->set_pure_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($8);
	current_task->set_interface_qualifier_valid($2.mask() == 0);
	current_task->set_method_qualifiers($2);
	pform_set_this_class(@6, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $6;
      }

    /* External class method definitions... */

  | K_extern method_qualifier_opt K_function K_new
      { current_function = pform_push_constructor_scope(@4); current_function->set_extern_method_declaration(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($6);
	pform_set_constructor_return(current_function);
	pform_set_this_class(@4, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern method_qualifier_opt class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void
    function_identifier
      { current_function = pform_push_function_scope(@3, $6, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($3); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_extern method_qualifier_opt class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@3, $4, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($3); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($6);
	pform_set_this_class(@4, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $4;
      }
  | K_extern K_virtual K_function K_new
      { current_function = pform_push_constructor_scope(@4);
	current_function->set_extern_method_declaration(true);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($6);
	pform_set_constructor_return(current_function);
	pform_set_this_class(@4, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern K_virtual class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@3, $6, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($3);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	pform_set_this_class(@6, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $6;
      }
  | K_extern K_virtual class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@3, $4, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($3);
	current_task->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($6);
	pform_set_this_class(@4, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $4;
      }
  | K_extern class_item_qualifier_opt method_qualifier_opt K_function K_new
      { current_function = pform_push_constructor_scope(@5); current_function->set_extern_method_declaration(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	pform_set_constructor_return(current_function);
	current_function->set_method_qualifiers($2);
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern class_item_qualifier_opt method_qualifier_opt class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void
    function_identifier
      { current_function = pform_push_function_scope(@4, $7, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($4); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($9);
	current_function->set_return($6);
	current_function->set_method_qualifiers($2);
	pform_set_this_class(@7, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $7;
      }
  | K_extern class_item_qualifier_opt method_qualifier_opt class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($4); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	current_task->set_method_qualifiers($2);
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }
  | K_extern K_virtual class_item_qualifier_opt K_function K_new
      { current_function = pform_push_constructor_scope(@5);
	current_function->set_extern_method_declaration(true);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	pform_set_constructor_return(current_function);
	current_function->set_method_qualifiers($3);
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern K_virtual class_item_qualifier_opt class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $7, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($4);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($9);
	current_function->set_return($6);
	current_function->set_method_qualifiers($3);
	pform_set_this_class(@7, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $7;
      }
  | K_extern K_virtual class_item_qualifier_opt class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($4);
	current_task->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	current_task->set_method_qualifiers($3);
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }
  | K_extern class_item_qualifier_opt K_virtual K_function K_new
      { current_function = pform_push_constructor_scope(@5);
	current_function->set_extern_method_declaration(true);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	pform_set_constructor_return(current_function);
	current_function->set_method_qualifiers($2);
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern class_item_qualifier_opt K_virtual class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $7, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($4);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($9);
	current_function->set_return($6);
	current_function->set_method_qualifiers($2);
	pform_set_this_class(@7, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $7;
      }
  | K_extern class_item_qualifier_opt K_virtual class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($4);
	current_task->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	current_task->set_method_qualifiers($2);
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }
  | K_extern K_protected K_virtual K_function K_new
      { current_function = pform_push_constructor_scope(@5);
	current_function->set_extern_method_declaration(true);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	pform_set_constructor_return(current_function);
	current_function->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern K_virtual K_protected K_function K_new
      { current_function = pform_push_constructor_scope(@5);
	current_function->set_extern_method_declaration(true);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($7);
	pform_set_constructor_return(current_function);
	current_function->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@5, current_function);
	pform_pop_scope();
	current_function = 0;
      }
  | K_extern K_protected K_virtual class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $7, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($4);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($9);
	current_function->set_return($6);
	current_function->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@7, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $7;
      }
  | K_extern K_virtual K_protected class_item_method_function_keyword lifetime_opt data_type_or_implicit_or_void function_identifier
      { current_function = pform_push_function_scope(@4, $7, LexicalScope::INHERITED);
	current_function->set_extern_method_declaration(true);
	current_function->set_method_override_specifiers($4);
	current_function->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($9);
	current_function->set_return($6);
	current_function->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@7, current_function);
	pform_pop_scope();
	current_function = 0;
	delete[] $7;
      }
  | K_extern K_protected K_virtual class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($4);
	current_task->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	current_task->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }
  | K_extern K_virtual K_protected class_item_method_task_keyword IDENTIFIER
      { current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_extern_method_declaration(true);
	current_task->set_method_override_specifiers($4);
	current_task->set_virtual_method(true); }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	current_task->set_method_qualifiers(property_qualifier_t::make_protected());
	pform_set_this_class(@5, current_task);
	pform_pop_scope();
	current_task = 0;
	delete[] $5;
      }

    /* Class constraints... */

  | class_constraint

    /* Class covergroups (functional coverage) */

  | class_cg_port_prefix ';' covergroup_item_list_opt K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	pform_class_covergroup(@1, $1, $3, nullptr, nullptr, nullptr,
			       pending_cg_ctor_names_, pending_cg_ctor_types_,
			       pending_cg_ctor_is_ref_,
			       pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($5) delete[] $5;
      }

  /* M11-3: class-embedded covergroup with a declaration sampling
     event (IEEE 1800-2017 19.3): every instance samples on the
     event automatically. */
  | class_cg_port_prefix '@' '(' event_expression_list ')' ';' covergroup_item_list_opt K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	pform_class_covergroup(@1, $1, $7, nullptr, nullptr, $4,
			       pending_cg_ctor_names_, pending_cg_ctor_types_,
			       pending_cg_ctor_is_ref_,
			       pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($9) delete[] $9;
      }

  | class_cg_port_prefix '@' '@' '(' block_event_expression_list ')' ';' covergroup_item_list_opt K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	pform_class_covergroup(@1, $1, $8, nullptr, nullptr, $5,
			       pending_cg_ctor_names_, pending_cg_ctor_types_,
			       pending_cg_ctor_is_ref_,
			       pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($10) delete[] $10;
      }

  | class_cg_port_prefix K_with K_function function_identifier
      { pform_pop_scope();
	current_function = pform_push_function_scope_unbound(
	      @4, $4, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt ';'
    covergroup_item_list_opt K_endgroup label_opt
      { /* M11-4: `with function sample(<formals>)` (19.8.1) â€” the
	   formal names bind positionally to the sample() call
	   arguments at each call site. */
	if (strcmp($4, "sample") != 0)
	      yyerror(@4, "error: The covergroup `with function` method must be named `sample` (IEEE 1800-2017 19.8.1).");
	std::vector<perm_string>*formals__ = 0;
	std::vector<PWire*>*ftypes__ = 0;
	std::vector<PExpr*>*fdefaults__ = 0;
	if ($6) {
	      formals__ = new std::vector<perm_string>;
	      ftypes__ = new std::vector<PWire*>;
	      fdefaults__ = new std::vector<PExpr*>;
	      for (size_t idx__ = 0; idx__ < $6->size(); idx__ += 1)
		    if ((*$6)[idx__].port) {
			  if ((*$6)[idx__].port->get_port_type() == NetNet::POUTPUT)
				yyerror(@4, "error: Covergroup sample formal '%s' cannot "
					"have output direction (IEEE 1800 19.8.1).",
					(*$6)[idx__].port->basename().operator const char*());
			  formals__->push_back((*$6)[idx__].port->basename());
			  ftypes__->push_back((*$6)[idx__].port);
			  fdefaults__->push_back((*$6)[idx__].defe);
		    }
	      current_function->set_ports($6);
	}
        pform_pop_scope(); current_function = 0;
        pform_class_covergroup(@1, $1, $8, formals__, ftypes__, nullptr,
			       pending_cg_ctor_names_, pending_cg_ctor_types_,
			       pending_cg_ctor_is_ref_,
			       pending_cg_ctor_defaults_, fdefaults__);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; delete[] $4;
	if ($10) delete[] $10;
      }

  | class_cg_port_prefix ';' error K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	yyerror(@1, "error: Errors in covergroup body.");
	yyerrok;
	delete pending_cg_ctor_names_;
	delete pending_cg_ctor_types_;
	delete pending_cg_ctor_is_ref_;
	delete pending_cg_ctor_defaults_;
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($5) delete[] $5;
      }

  | class_cg_port_prefix K_with K_function function_identifier
      { pform_pop_scope();
	current_function = pform_push_function_scope_unbound(
	      @4, $4, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt ';' error K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
        yyerror(@1, "error: Errors in covergroup body.");
	yyerrok;
	delete pending_cg_ctor_names_;
	delete pending_cg_ctor_types_;
	delete pending_cg_ctor_is_ref_;
	delete pending_cg_ctor_defaults_;
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; delete[] $4; if ($6) delete $6;
	if ($10) delete[] $10;
      }

    /* Here are some error matching rules to help recover from various
       syntax errors within a class declaration. */

  | property_qualifier_opt data_type error ';'
      { yyerror(@3, "error: Errors in variable names after data type.");
	yyerrok;
      }

  | property_qualifier_opt IDENTIFIER error ';'
      { yyerror(@3, "error: %s doesn't name a type.", $2);
	yyerrok;
      }

  | method_qualifier_opt K_function K_new error K_endfunction endnew_opt
      { yyerror(@1, "error: I give up on this class constructor declaration.");
	yyerrok;
      }

  | parameter_declaration

    /* L41: `import pkg::*;' directly in a class body is syntactically
       parseable SystemVerilog -- just semantically illegal (IEEE
       1800-2017/2023 A.1.8/A.2.1.3 footnote: "It shall be illegal to
       have an import statement directly within a class scope"). Give it
       its own class_item alternative so it reaches
       pform_package_import()'s dedicated class-scope check and gets ONE
       focused diagnostic, instead of falling through to the generic
       `error ';'' recovery below: that used to derail on the bare
       `import' keyword, then resynchronize and blame a LATER, unrelated
       line via the `IDENTIFIER error ';'' rule above ("<name> doesn't
       name a type") -- a real, observed OpenTitan misdiagnosis
       (ac_range_check_env_cov.sv, pwrmgr_base_vseq.sv). Scoped narrowly
       to the class-body case via pform_package_import()'s PClass check;
       whether import inside a method body works at all is a separate,
       pre-existing question this change does not touch either way. */
  | package_import_declaration

    /* Empty class item */
  | ';'

  | error ';'
      { yyerror(@2, "error: Invalid class item.");
	yyerrok;
      }

  ;

virtual_class_item
  : task_declaration
      { /* The task_declaration rule puts this into the class;
           pform_mark_recent_class_method_virtual() is called by the
           outer class_item K_virtual virtual_class_item action */
	$$ = true; }
  | function_declaration
      { $$ = true; }
  | class_item_qualifier_opt task_declaration
      { pform_set_recent_class_method_qualifiers($1); $$ = true; }
  | class_item_qualifier_opt function_declaration
      { pform_set_recent_class_method_qualifiers($1); $$ = true; }
  | virtual_interface_type list_of_variable_decl_assignments ';'
      { pform_class_property(@1, property_qualifier_t::make_none(), $1, $2);
	$$ = false; }
  ;

class_item_qualifier /* IEEE1800-2005 A.1.8 */
  : K_static     { $$ = property_qualifier_t::make_static(); }
  | K_protected  { $$ = property_qualifier_t::make_protected(); }
  | K_local      { $$ = property_qualifier_t::make_local(); }
  ;

class_item_qualifier_list
  : class_item_qualifier_list class_item_qualifier
      { if ($1.mask() & $2.mask()) {
	      const char*name = $2.test_static() ? "static"
		     : $2.test_local() ? "local" : "protected";
	      yyerror(@2, "error: duplicate '%s' class item qualifier.", name);
	}
	if (($1.test_local() && $2.test_protected())
	    || ($1.test_protected() && $2.test_local()))
	      yyerror(@2, "error: class item qualifiers 'local' and "
			  "'protected' cannot be combined.");
	$$ = $1 | $2;
      }
  | class_item_qualifier { $$ = $1; }
  ;

class_item_qualifier_opt
  : class_item_qualifier_list { $$ = $1; }
  | { $$ = property_qualifier_t::make_none(); }
  ;

class_scope
  : ps_type_identifier K_SCOPE_RES { $$ = $1; }

class_new /* IEEE1800-2005 A.2.4 */
  : K_new argument_list_parens_opt
      { PENewClass*tmp = new PENewClass(*$2);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
    // This can't be a class_scope_opt because it will lead to shift/reduce
    // conflicts with array_new
  | class_scope K_new argument_list_parens_opt
      { PENewClass *new_expr = new PENewClass(*$3, $1);
	FILE_NAME(new_expr, @2);
	delete $3;
	$$ = new_expr;
      }
  | K_new hierarchy_identifier
      { PEIdent*tmpi = new PEIdent(*$2, @2.lexical_pos);
	FILE_NAME(tmpi, @2);
	PENewCopy*tmp = new PENewCopy(tmpi);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  ;

  /* The concurrent_assertion_item pulls together the
     concurrent_assertion_statement and checker_instantiation rules. */

concurrent_assertion_item /* IEEE1800-2012 A.2.10 */
  : block_identifier_opt concurrent_assertion_statement
      { pform_sva_release_assertion(false);
	pform_sva_clear_assertion_label();
	pform_sva_pop_immediate_assertion_context();
	delete[] $1;
	delete $2;
      }
  ;

sva_action_start
  : %empty { pform_sva_action_block_active = true; $$ = sva_concurrent_count; }
  ;

concurrent_assertion_statement /* IEEE1800-2012 A.2.10, M9 engine */
  : assert_or_assume K_property '(' property_spec ')' sva_action_start statement_or_null %prec less_than_K_else
      { pform_sva_action_block_active = false;
	sva_check_action(@1, $6, $1 == 1);
	  /* M9: pass action only. */
	if (gn_supported_assertions_flag) {
	      pform_sva_hold_assertion(@1, @7, $4, 0, $7, ($1==4) ? 1 : 0);
	} else {
	      if (gn_unsupported_assertions_flag)
		    yyerror(@1, "sorry: concurrent_assertion_item not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      pform_sva_destroy_property($4); delete $7;
	}
	$$ = 0;
      }
  | assert_or_assume K_property '(' property_spec ')' sva_action_start K_else statement_or_null
      { pform_sva_action_block_active = false;
	sva_check_action(@1, $6, $1 == 1);
	  /* M9: fail action only. */
	if (gn_supported_assertions_flag) {
	      /* Preserve an explicit null else action. A null pointer in the
	         factory means that the else arm was omitted and therefore
	         requests the standard default $error action. */
	      Statement*fail = $8;
	      if (!fail) {
		    fail = new PNoop;
		    FILE_NAME(fail, @7);
	      }
	      pform_sva_hold_assertion(@1, @8, $4, fail, 0, ($1==4) ? 1 : 0);
	} else {
	      if (gn_unsupported_assertions_flag)
		    yyerror(@1, "sorry: concurrent_assertion_item not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      pform_sva_destroy_property($4); delete $8;
	}
	$$ = 0;
      }
  | assert_or_assume K_property '(' property_spec ')' sva_action_start statement_or_null K_else statement_or_null
      { pform_sva_action_block_active = false;
	sva_check_action(@1, $6, $1 == 1);
	  /* M9: pass and fail actions. */
	if (gn_supported_assertions_flag) {
	      /* As above, distinguish an explicit null else arm from a
	         syntactically absent else arm. */
	      Statement*fail = $9;
	      if (!fail) {
		    fail = new PNoop;
		    FILE_NAME(fail, @8);
	      }
	      pform_sva_hold_assertion(@1, @9, $4, fail, $7, ($1==4) ? 1 : 0);
	} else {
	      if (gn_unsupported_assertions_flag)
		    yyerror(@1, "sorry: concurrent_assertion_item not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      pform_sva_destroy_property($4); delete $7; delete $9;
	}
	$$ = 0;
      }
  | K_cover K_property '(' property_spec ')' sva_action_start statement_or_null
      { pform_sva_action_block_active = false;
	sva_check_action(@1, $6, true);
	  /* M9: cover property counts matches. */
	if (gn_supported_assertions_flag) {
	      pform_sva_hold_assertion(@1, @7, $4, 0, $7, 2);
	} else {
	      if (gn_unsupported_assertions_flag)
		    yyerror(@1, "sorry: concurrent_assertion_item not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      pform_sva_destroy_property($4); delete $7;
	}
	$$ = 0;
      }
      /* For now, cheat, and use property_spec for the sequence specification.
         They are syntactically identical. */
  | K_cover K_sequence '(' property_spec ')' sva_action_start statement_or_null
      { pform_sva_action_block_active = false;
	sva_check_action(@1, $6, true);
	  /* IEEE 1800-2017 16.14.3: count all sequence matches. */
	if (gn_supported_assertions_flag) {
	      if ($4) $4->sequence_cover = true;
	      pform_sva_hold_assertion(@1, @7, $4, 0, $7, 2);
	} else {
	      if (gn_unsupported_assertions_flag)
		    yyerror(@1, "sorry: concurrent_assertion_item not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      pform_sva_destroy_property($4); delete $7;
	}
	$$ = 0;
      }
  | K_restrict K_property '(' property_spec ')' ';'
      { /* IEEE 1800-2017 16.8: restrict is a formal-tools directive;
	   simulation ignores it. */
	pform_sva_destroy_property($4);
        $$ = 0;
      }
  | assert_or_assume K_property '(' error ')' statement_or_null %prec less_than_K_else
      { yyerrok;
        yyerror(@2, "error: Error in property_spec of concurrent assertion item.");
        $$ = 0;
      }
  | assert_or_assume K_property '(' error ')' K_else statement_or_null
      { yyerrok;
        yyerror(@2, "error: Error in property_spec of concurrent assertion item.");
        $$ = 0;
      }
  | assert_or_assume K_property '(' error ')' statement_or_null K_else statement_or_null
      { yyerrok;
        yyerror(@2, "error: Error in property_spec of concurrent assertion item.");
        $$ = 0;
      }
  | K_cover K_property '(' error ')' statement_or_null
      { yyerrok;
        yyerror(@2, "error: Error in property_spec of concurrent assertion item.");
        $$ = 0;
      }
  | K_cover K_sequence '(' error ')' statement_or_null
      { yyerrok;
        yyerror(@2, "error: Error in property_spec of concurrent assertion item.");
        $$ = 0;
      }
  | K_restrict K_property '(' error ')' ';'
      { yyerrok;
        yyerror(@2, "error: Error in property_spec of concurrent assertion item.");
        $$ = 0;
      }
  ;

constraint_block_item /* IEEE1800-2005 A.1.9 */
  : constraint_set_item
      { $$ = $1; }
  | error ';'
      { yyerrok; $$ = nullptr; }
  ;

/* Items admitted by both an outer constraint block and a nested set. */
constraint_set_item
  : constraint_expression
      { $$ = $1; }
  /* solve X, Y before Z; â€” variable ordering (IEEE 1800-2017 18.5.10) */
  | K_solve expression_list_proper K_before expression_list_proper ';'
      { PEConstraintOrder*tmp = new PEConstraintOrder($2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

constraint_block_item_list
  : constraint_block_item_list constraint_block_item
      { if ($2) $1->push_back($2);
	$$ = $1;
      }
  | constraint_block_item
      { $$ = new std::list<PExpr*>();
	if ($1) $$->push_back($1);
      }
  ;

constraint_block_item_list_opt
  :
      { $$ = nullptr; }
  | constraint_block_item_list
      { $$ = $1; }
  ;

/* Only the braces of a randomize with-clause establish this context.
   The opening marker also restores it if error recovery discards it. */
inline_constraint_open
  : '{'
      { $$ = inline_constraint_depth++; }
  ;

inline_constraint_block
  : inline_constraint_open constraint_block_item_list_opt '}'
      { inline_constraint_depth = $1;
	$$ = $2;
      }
  ;

/* The first item of a randomize `with (identifier_list)' is parsed through
 * the existing expression production. This keeps the long-standing array
 * method `with (expression)' grammar conflict-neutral: only a following
 * comma or constraint block distinguishes the IEEE 18.7 identifier list. */
randomize_with_identifier_tail
  :
      { $$ = new std::list<perm_string>(); }
  | randomize_with_identifier_tail ',' identifier_name
      { $1->push_back(lex_strings.make($3));
	delete[] $3;
	$$ = $1;
      }
  ;

randomize_constraint_block_opt
  :
      { $$ = nullptr; }
  | inline_constraint_block
      { /* A non-null empty list distinguishes `{}' from no block. */
	$$ = $1 ? $1 : new std::list<PExpr*>();
      }
  ;

constraint_declaration /* IEEE1800-2005: A.1.9 */
  : K_static_opt K_constraint constraint_override_specifiers_opt IDENTIFIER
	'{' constraint_block_item_list_opt '}'
      { pform_class_constraint(@2, $1, $3, $4, $6, false);
	delete[] $4;
      }

  /* Error handling rules... */

  | K_static_opt K_constraint constraint_override_specifiers_opt IDENTIFIER
	'{' error '}'
	  { yyerror(@5, "error: Errors in the constraint block item list."); }
  ;

/* A constraint foreach source may be an arbitrarily deep member path.
 * Keep every component so elaboration captures the final collection. */
constraint_foreach_path
  : IDENTIFIER '.' IDENTIFIER '.' IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	$$->push_back(name_component_t(lex_strings.make($3)));
	$$->push_back(name_component_t(lex_strings.make($5)));
	delete[] $1;
	delete[] $3;
	delete[] $5;
      }
  | constraint_foreach_path '.' IDENTIFIER
      { $1->push_back(name_component_t(lex_strings.make($3)));
	delete[] $3;
	$$ = $1;
      }
  ;

constraint_expression /* IEEE1800-2005 A.1.9 */
  : expression ';'
      { for (PEBinary*bin = dynamic_cast<PEBinary*>($1);
             bin && bin->get_op() == 'q' && !bin->is_parenthesized();
             bin = dynamic_cast<PEBinary*>(bin->get_right()))
              bin->mark_constraint_implication();
        $$ = $1; }
  | K_unique '{' expression_list_proper '}' ';'
      { /* unique {...} (IEEE 1800-2017 18.5.5): pairwise-distinct
	   values. Lowered in the constraint-IR emitter. */
	PEUnique*tmp = new PEUnique($3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | expression K_dist '{' dist_list '}' ';'
      { /* Require at least one item: an empty dist list is a syntax error.
           `dist` shares PEInside's domain representation while retaining
           the source operator and each item's optional weight mode. */
        if ($4) {
              PEInside*tmp = new PEInside($1, $4, true);
              FILE_NAME(tmp, @2);
              $$ = tmp;
        } else {
              delete $1;
              $$ = nullptr;
        }
      }
  | expression K_CONSTRAINT_IMPL constraint_set
      { /* Implication onto a constraint set
	   (IEEE 1800-2017 18.5.6 / 2023 18.5.5). */
	PEConstraintIf*tmp = new PEConstraintIf($1, $3, nullptr);
	tmp->mark_constraint_implication();
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | K_if '(' expression ')' constraint_set %prec less_than_K_else
      { PEConstraintIf*tmp = new PEConstraintIf($3, $5, nullptr);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_if '(' expression ')' constraint_set K_else constraint_set
      { PEConstraintIf*tmp = new PEConstraintIf($3, $5, $7);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_foreach '(' IDENTIFIER '[' loop_variables ']' ')' constraint_set
      { /* Iterative constraint (IEEE 1800-2017 18.5.8). */
	PEConstraintForeach*tmp =
	      new PEConstraintForeach(lex_strings.make($3), $5, $8);
	FILE_NAME(tmp, @1);
	delete[] $3;
	$$ = tmp;
      }
  | K_foreach '(' constraint_foreach_path '[' loop_variables ']'
    ')' constraint_set
      { PEConstraintForeach*tmp = new PEConstraintForeach(*$3, $5, $8);
	FILE_NAME(tmp, @1);
	delete $3;
	$$ = tmp;
      }
  /* A direct unpacked-struct/class member array is a hierarchical array
     identifier too (IEEE 1800-2017 18.5.8.1 / 2023 18.5.7.1):
       foreach (config.fields[i]) ...
     Keep the empty prefix distinct from the selected-owner form below. */
  | K_foreach '(' IDENTIFIER '.' IDENTIFIER '[' loop_variables ']'
    ')' constraint_set
      { std::list<perm_string>*prefix = new std::list<perm_string>();
	PEConstraintForeach*tmp = new PEConstraintForeach(
	      lex_strings.make($3), prefix, lex_strings.make($5), $7, $10);
	FILE_NAME(tmp, @1);
	delete[] $3;
	delete[] $5;
	$$ = tmp;
      }
  /* Iterative constraint over a hierarchical target:
     foreach (array_name[prefix_names].member_name[loop_vars]).
     `prefix_names' select one element of `array_name' PER already-
     declared variable named (NOT fresh loop-variable declarations),
     then `member_name's own dimension is iterated.

     The prefix positions are parsed through `loop_variables' -- the
     same nonterminal as an ordinary loop-variable list -- rather
     than `expression': a bare identifier there is indistinguishable
     from a loop-variable declaration with only one token of
     lookahead (confirmed with a bison parse trace), so a dedicated
     `expression' alternative would simply never be reached, losing
     that reduce/reduce race every time; the plain-statement foreach
     of the same shape (PForeach in Statement.h) has the identical
     constraint (ledger G65). The action below treats the resulting
     names as references, not declarations.

     Resolving `array_name' when it is not a rand property of the
     object being randomized (e.g. a package-scope or
     enclosing-object lookup table used only to bound the
     constraint) is not yet implemented; the constraint-IR generator
     reports that loudly (a compile-progress warning, not a silent
     drop -- see make_randomize_with_expr()) rather than guessing. */
  | K_foreach '(' IDENTIFIER '[' loop_variables ']' '.' IDENTIFIER
    '[' loop_variables ']' ')' constraint_set
      { PEConstraintForeach*tmp =
	      new PEConstraintForeach(lex_strings.make($3), $5,
				      lex_strings.make($8), $10, $13);
	FILE_NAME(tmp, @1);
	delete[] $3;
	delete[] $8;
	$$ = tmp;
      }
  /* DD-043: the undotted counterpart of the hierarchical-target rule just
     above -- `foreach (arr[id][loopvars])' where `arr' is a plain (not
     class/struct-member) multi-dimensional array and `id' already denotes
     a value in an enclosing scope, selecting one element of `arr' along
     that dimension and continuing to iterate `arr's OWN remaining
     dimension(s), rather than declaring a fresh second loop variable
     (IEEE 1800-2017/2023 12.7.3 -- the identical rule DD-040 applied to
     the plain-statement foreach of this same shape). Reuses the existing
     hierarchical PEConstraintForeach constructor with a NIL member_name:
     elaborate.cc's consumers already distinguish "has_hierarchical_target()
     with a real member_name" (a dotted class/struct member, unchanged)
     from "has_hierarchical_target() with a nil member_name" (this case:
     self-referential continuation into the same array, no member lookup
     at all). Confirmed independently: slang (--std 1800-2017) accepts
     this shape, 0 errors; real, unmodified OpenTitan DV source relies on
     it (hw/ip/adc_ctrl/dv/env/adc_ctrl_env_cfg.sv:118-122).

     Unlike the plain-statement foreach's undotted form (DD-040), this
     does NOT check the selector identifier against a parse-time symbol
     table: a constraint foreach's own loop variables are not declared as
     real wires (they exist only as PEConstraintForeach::loop_vars_,
     resolved through a runtime loop_env at elaboration, not the pform
     wire table pform_wire_visible_in_enclosing_scope() checks) -- so
     there is no parse-time table to check the selector against here,
     matching the already-shipped DOTTED constraint-foreach rule just
     above, which accepts its own prefix_names the same way. Elaboration
     validates each undotted selector independently of references in the
     body, before binding the new loop variables. */
  | K_foreach '(' IDENTIFIER foreach_selector_prefixes '[' loop_variables ']'
    ')' constraint_set
      { PEConstraintForeach*tmp = nullptr;
	bool shape_ok = true;
	for (perm_string name : *$4)
	      if (name.nil()) shape_ok = false;
	if (shape_ok) {
	      tmp = new PEConstraintForeach(lex_strings.make($3), $4,
					    perm_string(), $6, $9);
	      FILE_NAME(tmp, @1);
	} else {
	      yyerror(@1, "error: A selected foreach prefix requires one index expression.");
	      delete $4;
	      delete $6;
	      for (PExpr*item : *$9) delete item;
	      delete $9;
	}
	delete[] $3;
	$$ = tmp;
      }
  /* I4 (Phase 62c): soft constraint â€” wrap in PESoft so the IR emitter
     marks it for Z3_optimize_assert_soft (default weight 1).  Other
     contexts (non-constraint elaboration) delegate through to the inner
     expression so the soft flag is invisible there. */
  | K_soft expression ';'
      { PESoft*tmp = new PESoft($2); FILE_NAME(tmp, @1); $$ = tmp; }
  /* M3B-3: `disable soft <variable>;' (IEEE 1800-2017 18.5.14.1) removes
     soft constraints on the variable for this randomize() call. */
  | K_disable K_soft expression ';'
      { PEDisableSoft*tmp = new PEDisableSoft($3); FILE_NAME(tmp, @1); $$ = tmp; }
  | K_soft expression K_dist '{' dist_list '}' ';'
      { if ($5) {
	      PEInside*dist = new PEInside($2, $5, true);
	      FILE_NAME(dist, @3);
	      PESoft*tmp = new PESoft(dist);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
        } else {
              delete $2;
              $$ = nullptr;
        }
      }
  /* An unbraced implication guards a hard or soft consequent, including
     another implication that ends in a distribution. */
  | expression K_TRIGGER attribute_list_opt constraint_dist_consequent
      { if ($4) {
            std::list<PExpr*>*items = new std::list<PExpr*>();
            items->push_back($4);
            PEConstraintIf*tmp = new PEConstraintIf($1, items, nullptr);
            tmp->mark_constraint_implication();
            FILE_NAME(tmp, @2);
            $$ = tmp;
        } else {
            delete $1;
            $$ = nullptr;
        }
      }
  ;

constraint_dist_consequent
  : expression K_dist '{' dist_list '}' ';'
      { if ($4) {
            PEInside*tmp = new PEInside($1, $4, true);
            FILE_NAME(tmp, @2);
            $$ = tmp;
        } else {
            delete $1;
            $$ = nullptr;
        }
      }
  | K_soft expression ';'
      { PESoft*tmp = new PESoft($2);
        FILE_NAME(tmp, @1);
        $$ = tmp;
      }
  | K_soft expression K_dist '{' dist_list '}' ';'
      { if ($5) {
            PEInside*dist = new PEInside($2, $5, true);
            FILE_NAME(dist, @3);
            PESoft*tmp = new PESoft(dist);
            FILE_NAME(tmp, @1);
            $$ = tmp;
        } else {
            delete $2;
            $$ = nullptr;
        }
      }
  | expression K_TRIGGER attribute_list_opt constraint_dist_consequent
      { if ($4) {
            std::list<PExpr*>*items = new std::list<PExpr*>();
            items->push_back($4);
            PEConstraintIf*tmp = new PEConstraintIf($1, items, nullptr);
            tmp->mark_constraint_implication();
            FILE_NAME(tmp, @2);
            $$ = tmp;
        } else {
            delete $1;
            $$ = nullptr;
        }
      }
  ;

dist_list
  : dist_item
      { $$ = new std::list<inside_range_t>();
        if ($1) { $$->push_back(*$1); delete $1; } }
  | dist_list ',' dist_item
      { $$ = $1; if ($3) { $$->push_back(*$3); delete $3; } }
  ;

/* Each dist_item extracts the value-range (scalar or [lo:hi]) and preserves
   both the optional weight and its :=/:/ mode in inside_range_t. The
   constraint IR emitter records that mode explicitly so an integral range
   item's aggregate weight follows IEEE 1800-2023 18.5.3 semantics at
   runtime. */
dist_item
  : inside_value_range
      { $$ = $1; }
  | inside_value_range ':' '=' expression
      { $1->weight = $4; $1->weight_is_divided = false; $$ = $1; }
  | inside_value_range ':' '/' expression
      { $1->weight = $4; $1->weight_is_divided = true; $$ = $1; }
  | K_default ':' '/' expression
      { $$ = new inside_range_t;
        $$->lo = nullptr; $$->hi = nullptr; $$->is_range = false;
        $$->weight = $4; $$->weight_is_divided = true;
        $$->is_default = true; }
  ;

constraint_expression_list /* */
  : constraint_expression_list constraint_set_item
      { $$ = $1;
	if ($2) $$->push_back($2);
      }
  | constraint_set_item
      { $$ = new std::list<PExpr*>();
	if ($1) $$->push_back($1);
      }
  ;

constraint_prototype /* IEEE1800-2005: A.1.9 */
  : K_static_opt K_constraint constraint_override_specifiers_opt IDENTIFIER ';'
      { /* An implicit prototype can remain empty, but its declaration
           position supplies soft priority if a later body is provided
           (IEEE 1800-2017 18.5.1/18.5.14.1; 2023 18.5.1/18.5.13.1). */
        pform_class_constraint_prototype(@2, $1, $3, $4, false); delete[] $4;
      }
  | K_pure K_static_opt K_constraint constraint_override_specifiers_opt IDENTIFIER ';'
      { pform_class_pure_constraint(@1, $2, $4, $5); delete[] $5; }
  /* An explicit external prototype requires a matching out-of-body
     definition (IEEE 1800-2017 18.5.1). */
  | K_extern K_constraint constraint_override_specifiers_opt IDENTIFIER ';'
      { pform_class_constraint_prototype(@2, false, $3, $4); delete[] $4; }
  | K_extern K_static K_constraint constraint_override_specifiers_opt IDENTIFIER ';'
      { pform_class_constraint_prototype(@3, true, $4, $5); delete[] $5; }
  ;

constraint_set /* IEEE1800-2005 A.1.9 */
  : constraint_expression
      { $$ = new std::list<PExpr*>();
	if ($1) $$->push_back($1);
      }
  | '{' constraint_expression_list '}'
      { $$ = $2; }
  ;

/* ========= Covergroup grammar (functional coverage) ========= */

covergroup_item_list_opt
  :
      { $$ = nullptr; }
  | covergroup_item_list
      { $$ = $1; }
  ;

covergroup_item_list
  : covergroup_item_list covergroup_item
      { if ($2) $1->push_back($2);
	$$ = $1;
      }
  | covergroup_item
      { $$ = new std::list<class_type_t::pform_coverpoint_t*>();
	if ($1) $$->push_back($1);
      }
  ;

/* Labeled coverpoint: "cp: coverpoint expr { ... }" */
covergroup_item
  : data_type_or_implicit_no_opt IDENTIFIER ':' K_coverpoint expression coverpoint_iff_opt '{' bins_item_list_opt '}'
      { class_type_t::pform_coverpoint_t* cp = new class_type_t::pform_coverpoint_t();
	cp->type  = $1;
	cp->label = lex_strings.make($2);
	cp->expr  = $5;
	cp->iff_expr = $6;
	if ($8) {
	      for (auto* b : *$8) if (b) { cp->bins.push_back(std::move(*b)); delete b; }
	      delete $8;
	}
	cp->options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	delete[] $2;
	$$ = cp;
	}
  | data_type_or_implicit_no_opt IDENTIFIER ':' K_coverpoint expression coverpoint_iff_opt ';'
      { class_type_t::pform_coverpoint_t* cp = new class_type_t::pform_coverpoint_t();
	cp->type  = $1;
	cp->label = lex_strings.make($2);
	cp->expr  = $5;
	cp->iff_expr = $6;
	delete[] $2;
	$$ = cp;
	}
  | IDENTIFIER ':' K_coverpoint expression coverpoint_iff_opt '{' bins_item_list_opt '}'
      { class_type_t::pform_coverpoint_t* cp = new class_type_t::pform_coverpoint_t();
	cp->label = lex_strings.make($1);
	cp->expr  = $4;
	cp->iff_expr = $5;
	if ($7) {
	      for (auto* b : *$7) if (b) { cp->bins.push_back(std::move(*b)); delete b; }
	      delete $7;
	}
	cp->options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	delete[] $1;
	$$ = cp;
      }
  /* Labeled coverpoint without bins block: "cp: coverpoint expr;" (auto-bins) */
  | IDENTIFIER ':' K_coverpoint expression coverpoint_iff_opt ';'
      { class_type_t::pform_coverpoint_t* cp = new class_type_t::pform_coverpoint_t();
	cp->label = lex_strings.make($1);
	cp->expr  = $4;
	cp->iff_expr = $5;
	delete[] $1;
	$$ = cp;
      }
  /* Unlabeled coverpoint: "coverpoint expr { ... }" */
  | K_coverpoint expression coverpoint_iff_opt '{' bins_item_list_opt '}'
      { class_type_t::pform_coverpoint_t* cp = new class_type_t::pform_coverpoint_t();
	cp->label = pform_coverpoint_implicit_name_($2);
	cp->expr  = $2;
	cp->iff_expr = $3;
	if ($5) {
	      for (auto* b : *$5) if (b) { cp->bins.push_back(std::move(*b)); delete b; }
	      delete $5;
	}
	cp->options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	$$ = cp;
      }
  /* Unlabeled coverpoint without bins block: "coverpoint expr;" (auto-bins) */
  | K_coverpoint expression coverpoint_iff_opt ';'
      { class_type_t::pform_coverpoint_t* cp = new class_type_t::pform_coverpoint_t();
	cp->label = pform_coverpoint_implicit_name_($2);
	cp->expr  = $2;
	cp->iff_expr = $3;
	$$ = cp;
      }
  /* option.foo = expr; and type_option.foo = expr; (covergroup level) */
  | IDENTIFIER '.' IDENTIFIER '=' expression ';'
      { cov_option_set_(pending_cg_options_, @1, $1, $3, $5); $$ = nullptr; }
  /* cross declaration.  I1 (Phase 62g): captures the contributing coverpoint
     names into pending_crosses_ for the surrounding covergroup to pick up.
     M11-3: named cross-body bins (binsof selects) are captured too. */
  | K_cross cross_item_list coverpoint_iff_opt ';'
      { class_type_t::pform_cross_t cx;
	cx.label = perm_string();
	if ($2) for (auto& item : *$2) {
	      cx.cp_labels.push_back(item.label);
	      cx.cp_exprs.push_back(item.expr);
	      item.expr = nullptr;
	}
	cx.iff_expr = $3;
	cx.bins = std::move(pending_cross_bins_);
	pending_cross_bins_.clear();
	cx.options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	pending_crosses_.push_back(std::move(cx));
	delete $2;
	$$ = nullptr; }
  | K_cross cross_item_list coverpoint_iff_opt '{'
	  { pform_cross_scope_begin_(@4, *$2); }
	cross_body_opt '}' semicolon_opt
      { class_type_t::pform_cross_t cx;
	pform_cross_scope_end_();
	cx.value_type = pending_cross_value_type_;
	pending_cross_value_type_ = nullptr;
	if ($2) for (auto& item : *$2) {
	      cx.cp_labels.push_back(item.label);
	      cx.cp_exprs.push_back(item.expr);
	      item.expr = nullptr;
	}
	cx.iff_expr = $3;
	cx.bins = std::move(pending_cross_bins_);
	pending_cross_bins_.clear();
	cx.options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	pending_crosses_.push_back(std::move(cx));
	delete $2;
	$$ = nullptr; }
  | IDENTIFIER ':' K_cross cross_item_list coverpoint_iff_opt ';'
      { class_type_t::pform_cross_t cx;
	cx.label = lex_strings.make($1);
	if ($4) for (auto& item : *$4) {
	      cx.cp_labels.push_back(item.label);
	      cx.cp_exprs.push_back(item.expr);
	      item.expr = nullptr;
	}
	cx.iff_expr = $5;
	cx.bins = std::move(pending_cross_bins_);
	pending_cross_bins_.clear();
	cx.options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	pending_crosses_.push_back(std::move(cx));
	delete[] $1; delete $4;
	$$ = nullptr; }
  | TYPE_IDENTIFIER ':' K_cross cross_item_list coverpoint_iff_opt ';'
      { class_type_t::pform_cross_t cx;
	cx.label = lex_strings.make($1.text);
	if ($4) for (auto& item : *$4) {
	      cx.cp_labels.push_back(item.label);
	      cx.cp_exprs.push_back(item.expr);
	      item.expr = nullptr;
	}
	cx.iff_expr = $5;
	cx.bins = std::move(pending_cross_bins_);
	pending_cross_bins_.clear();
	cx.options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	pending_crosses_.push_back(std::move(cx));
	delete[] $1.text; delete $4;
	$$ = nullptr; }
  | IDENTIFIER ':' K_cross cross_item_list coverpoint_iff_opt '{'
	  { pform_cross_scope_begin_(@6, *$4); }
	cross_body_opt '}' semicolon_opt
      { class_type_t::pform_cross_t cx;
	pform_cross_scope_end_();
	cx.value_type = pending_cross_value_type_;
	pending_cross_value_type_ = nullptr;
	cx.label = lex_strings.make($1);
	if ($4) for (auto& item : *$4) {
	      cx.cp_labels.push_back(item.label);
	      cx.cp_exprs.push_back(item.expr);
	      item.expr = nullptr;
	}
	cx.iff_expr = $5;
	cx.bins = std::move(pending_cross_bins_);
	pending_cross_bins_.clear();
	cx.options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	pending_crosses_.push_back(std::move(cx));
	delete[] $1; delete $4;
	$$ = nullptr; }
  | TYPE_IDENTIFIER ':' K_cross cross_item_list coverpoint_iff_opt '{'
	  { pform_cross_scope_begin_(@6, *$4); }
	cross_body_opt '}' semicolon_opt
      { class_type_t::pform_cross_t cx;
	pform_cross_scope_end_();
	cx.value_type = pending_cross_value_type_;
	pending_cross_value_type_ = nullptr;
	cx.label = lex_strings.make($1.text);
	if ($4) for (auto& item : *$4) {
	      cx.cp_labels.push_back(item.label);
	      cx.cp_exprs.push_back(item.expr);
	      item.expr = nullptr;
	}
	cx.iff_expr = $5;
	cx.bins = std::move(pending_cross_bins_);
	pending_cross_bins_.clear();
	cx.options = std::move(pending_cp_options_);
	pending_cp_options_.clear();
	pending_crosses_.push_back(std::move(cx));
	delete[] $1.text; delete $4;
	$$ = nullptr; }
  /* Error recovery: skip unrecognized covergroup items LOUDLY (M11) */
  | error ';'
      { cerr << @1 << ": sorry: unsupported covergroup item was "
	     << "ignored (functional coverage for it is not collected)."
	     << endl;
	yyerrok; $$ = nullptr; }
  ;

semicolon_opt
  :
  | ';'
  ;

/* M11: optional iff (guard) on a coverpoint â€” gates sampling. */
coverpoint_iff_opt
  :                            { $$ = nullptr; }
  | K_iff '(' expression ')'   { $$ = $3; }
  ;

bins_item_list_opt
  :
      { $$ = nullptr; }
  | bins_item_list
      { $$ = $1; }
  ;

bins_item_list
  : bins_item_list bins_item
      { if ($2) $1->push_back($2);
	$$ = $1;
      }
  | bins_item
      { $$ = new std::list<class_type_t::pform_cov_bins_t*>();
	if ($1) $$->push_back($1);
      }
  ;

/* bins_name: identifier (true/false/etc are plain IDENTIFIER in our lexer) */
bins_name
  : IDENTIFIER   { $$ = $1; }
  | K_default    { $$ = dup_cstr("default"); }
  ;

/* M11: one factored bins_item covering explicit/arrayed/wildcard/
   default/transition bins with optional with() filters. Everything
   unrecognized is a LOUD sorry, never a silent drop. */
bins_keyword
  : K_bins           { $$ = 0; }
  | K_ignore_bins    { $$ = 1; }
  | K_illegal_bins   { $$ = 2; }
  ;

bins_with_opt
  :                                { $$ = nullptr; }
  | K_with '(' expression ')'     { $$ = $3; }
  ;

bins_iff_opt
  :                                { $$ = nullptr; }
  | K_iff '(' expression ')'      { $$ = $3; }
  ;

bins_item
  : bins_keyword bins_name '=' '{' inside_range_list '}' bins_with_opt bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	cov_bins_set_ranges_(b, $5);
	b->with_expr = $7;
	b->iff_expr = $8;
	delete[] $2;
	$$ = b;
      }
  | K_wildcard bins_keyword bins_name '=' '{' inside_range_list '}' bins_with_opt bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($3);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$2;
	b->wildcard = true;
	cov_bins_set_ranges_(b, $6);
	b->with_expr = $8;
	b->iff_expr = $9;
	delete[] $3;
	$$ = b;
      }
  | K_wildcard bins_keyword bins_name '[' ']' '=' '{' inside_range_list '}' bins_with_opt bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($3);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$2;
	b->wildcard = true;
	b->arrayed = true;
	cov_bins_set_ranges_(b, $8);
	b->with_expr = $10;
	b->iff_expr = $11;
	delete[] $3;
	$$ = b;
      }
  | K_wildcard bins_keyword bins_name '[' expression ']' '=' '{' inside_range_list '}' bins_with_opt bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($3);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$2;
	b->wildcard = true;
	b->arrayed = true;
	b->array_size = $5;
	cov_bins_set_ranges_(b, $9);
	b->with_expr = $11;
	b->iff_expr = $12;
	delete[] $3;
	$$ = b;
      }
  /* arrayed bins: name[] (one bin per value) and name[N] (N bins) */
  | bins_keyword bins_name '[' ']' '=' '{' inside_range_list '}' bins_with_opt bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	cov_bins_set_ranges_(b, $7);
	b->with_expr = $9;
	b->iff_expr = $10;
	delete[] $2;
	$$ = b;
      }
  | bins_keyword bins_name '[' expression ']' '=' '{' inside_range_list '}' bins_with_opt bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->array_size = $4;
	cov_bins_set_ranges_(b, $8);
	b->with_expr = $10;
	b->iff_expr = $11;
	delete[] $2;
	$$ = b;
      }
  /* A set_covergroup_expression yielding an unpacked array or queue. */
  | bins_keyword bins_name '[' ']' '=' IDENTIFIER bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->set_expr = new PEIdent(lex_strings.make($6), @6.lexical_pos);
	FILE_NAME(b->set_expr, @6);
	b->iff_expr = $7;
	delete[] $6;
	delete[] $2;
	$$ = b;
      }
  | bins_keyword bins_name '[' expression ']' '=' IDENTIFIER bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->array_size = $4;
	b->set_expr = new PEIdent(lex_strings.make($7), @7.lexical_pos);
	FILE_NAME(b->set_expr, @7);
	b->iff_expr = $8;
	delete[] $7;
	delete[] $2;
	$$ = b;
      }
  /* Values of the containing coverpoint selected by a with(item)
     predicate, as arrayed bins (IEEE 1800-2023 19.5.1.1). */
  | bins_keyword bins_name '[' ']' '=' IDENTIFIER K_with '(' expression ')' bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->source_coverpoint = lex_strings.make($6);
	b->with_expr = $9;
	b->iff_expr = $11;
	delete[] $2;
	delete[] $6;
	$$ = b;
      }
  | bins_keyword bins_name '[' expression ']' '=' IDENTIFIER K_with '(' expression ')' bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->array_size = $4;
	b->source_coverpoint = lex_strings.make($7);
	b->with_expr = $10;
	b->iff_expr = $12;
	delete[] $2;
	delete[] $7;
	$$ = b;
      }
  /* Values of a named coverpoint selected by a with(item) predicate. */
  | bins_keyword bins_name '=' bins_name K_with '(' expression ')' bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->source_coverpoint = lex_strings.make($4);
	b->with_expr = $7;
	b->iff_expr = $9;
	delete[] $2;
	delete[] $4;
	$$ = b;
      }
  /* Transition bins: bins b = (v => v), (v => v => v), ...; */
  | bins_keyword bins_name '=' transition_seq_list bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->trans_seqs = std::move(*$4);
	b->iff_expr = $5;
	delete $4;
	delete[] $2;
	$$ = b;
      }
  | bins_keyword bins_name '[' ']' '=' transition_seq_list bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->trans_seqs = std::move(*$6);
	b->iff_expr = $7;
	delete $6;
	delete[] $2;
	$$ = b;
      }
  | K_wildcard bins_keyword bins_name '=' transition_seq_list bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($3);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$2;
	b->wildcard = true;
	b->trans_seqs = std::move(*$5);
	b->iff_expr = $6;
	delete $5;
	delete[] $3;
	$$ = b;
      }
  | K_wildcard bins_keyword bins_name '[' ']' '=' transition_seq_list bins_iff_opt ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($3);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$2;
	b->wildcard = true;
	b->arrayed = true;
	b->trans_seqs = std::move(*$7);
	b->iff_expr = $8;
	delete $7;
	delete[] $3;
	$$ = b;
	  }
  /* Default bins compose with all three bin kinds. */
  | bins_keyword bins_name '[' ']' '=' K_default ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->arrayed = true;
	b->is_default = true;
	delete[] $2;
	$$ = b;
      }
  | bins_keyword bins_name '=' K_default ';'
      { class_type_t::pform_cov_bins_t* b = new class_type_t::pform_cov_bins_t();
	b->name = lex_strings.make($2);
	b->kind = (class_type_t::pform_cov_bins_t::kind_t)$1;
	b->is_default = true;
	delete[] $2;
	$$ = b;
      }
  | bins_keyword bins_name '=' K_default K_sequence ';'
      { cerr << @4 << ": sorry: 'default sequence' bins are not "
	     << "supported; the bin is ignored." << endl;
	delete[] $2;
	$$ = nullptr;
      }
  /* Coverpoint option: option.field = expr; */
  | IDENTIFIER '.' IDENTIFIER '=' expression ';'
      { cov_option_set_(pending_cp_options_, @1, $1, $3, $5); $$ = nullptr; }
  /* Error recovery for unrecognized bins forms â€” LOUD (M11) */
  | error ';'
      { cerr << @1 << ": sorry: unsupported bins declaration was "
	     << "ignored (functional coverage for it is not collected)."
	     << endl;
	yyerrok; $$ = nullptr; }
  ;

/* IEEE 1800-2017 19.6: a cross item is a coverpoint or variable identifier.
   Retain the historical hierarchical-expression extension in older language
   modes, but reject it in editions that specify the identifier-only syntax. */
cross_item_list
  : hierarchy_identifier
      { $$ = new std::list<class_type_t::pform_cross_t::item_t>();
	class_type_t::pform_cross_t::item_t item;
	if (generation_flag >= GN_VER2017 && $1->size() != 1) {
	      yyerror(@1, "error: A cross item shall be a coverpoint or variable identifier (IEEE 1800-2017/2023 19.6).");
	}
	const name_component_t&root = $1->front();
	if ($1->size() == 1 && root.index.empty() && !root.local_scope) {
	      item.label = root.name;
	} else {
	      std::string generated = "__implicit_cross_"
		    + std::to_string(pending_cross_expr_serial_++);
	      item.label = lex_strings.make(generated.c_str());
	      item.expr = new PEIdent(*$1, @1.lexical_pos);
	      FILE_NAME(item.expr, @1);
	}
	$$->push_back(item);
	delete $1;
	}
  | cross_item_list ',' hierarchy_identifier
      { class_type_t::pform_cross_t::item_t item;
	if (generation_flag >= GN_VER2017 && $3->size() != 1) {
	      yyerror(@3, "error: A cross item shall be a coverpoint or variable identifier (IEEE 1800-2017/2023 19.6).");
	}
	const name_component_t&root = $3->front();
	if ($3->size() == 1 && root.index.empty() && !root.local_scope) {
	      item.label = root.name;
	} else {
	      std::string generated = "__implicit_cross_"
		    + std::to_string(pending_cross_expr_serial_++);
	      item.label = lex_strings.make(generated.c_str());
	      item.expr = new PEIdent(*$3, @3.lexical_pos);
	      FILE_NAME(item.expr, @3);
	}
	$1->push_back(item);
	delete $3;
	$$ = $1;
      }
  ;

/* cross_body_opt: body of bins/ignore_bins/illegal_bins items inside
   cross { }.  M11-3: captured as select trees for elaboration. */
cross_body_opt
  : /* empty */
  | cross_body_opt K_illegal_bins bins_name '=' cross_bins_expr bins_iff_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_ILLEGAL;
	cb.select = $5;
	cb.iff_expr = $6;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  | cross_body_opt K_ignore_bins bins_name '=' cross_bins_expr bins_iff_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_IGNORE;
	cb.select = $5;
	cb.iff_expr = $6;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  | cross_body_opt K_bins bins_name '=' cross_bins_expr bins_iff_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_NORMAL;
	cb.select = $5;
	cb.iff_expr = $6;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  | cross_body_opt K_bins bins_name '=' hierarchy_identifier attribute_list_opt argument_list_parens cross_matches_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_NORMAL;
	cb.set_expr = pform_make_call_function(@5, *$5, *$7);
	if ($8) { cb.matches_expr = $8->expr; $8->expr = nullptr;
	  cb.matches_all = $8->all; delete $8; }
	delete $5;
	pform_discard_call_attributes($6);
	delete $7;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  | cross_body_opt K_illegal_bins bins_name '=' hierarchy_identifier attribute_list_opt argument_list_parens ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_ILLEGAL;
	cb.set_expr = pform_make_call_function(@5, *$5, *$7);
	delete $5;
	pform_discard_call_attributes($6);
	delete $7;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  | cross_body_opt K_ignore_bins bins_name '=' hierarchy_identifier attribute_list_opt argument_list_parens ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_IGNORE;
	cb.set_expr = pform_make_call_function(@5, *$5, *$7);
	delete $5;
	pform_discard_call_attributes($6);
	delete $7;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  /* IEEE 1800-2017/2023 19.6.1.4: an array literal can provide a
     CrossQueueType set expression directly, without a function call. */
  | cross_body_opt K_bins bins_name '=' assignment_pattern bins_iff_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_NORMAL;
	cb.set_expr = $5;
	cb.set_expr_is_literal = true;
	cb.iff_expr = $6;
	pending_cross_bins_.push_back(cb);
	delete[] $3; }
  /* IEEE 1800-2017 19.6.1: filter cross tuples with a predicate over the
     contributing coverpoint values. Keep the source cross name so a typo
     cannot silently select tuples from the surrounding declaration. */
  | cross_body_opt K_illegal_bins bins_name '=' bins_name K_with '(' expression ')' cross_matches_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_ILLEGAL;
	cb.with_cross = lex_strings.make($5);
	cb.with_expr = $8;
	if ($10) { cb.matches_expr = $10->expr; $10->expr = nullptr;
	  cb.matches_all = $10->all; delete $10; }
	pending_cross_bins_.push_back(cb);
	delete[] $3; delete[] $5; }
  | cross_body_opt K_ignore_bins bins_name '=' bins_name K_with '(' expression ')' cross_matches_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_IGNORE;
	cb.with_cross = lex_strings.make($5);
	cb.with_expr = $8;
	if ($10) { cb.matches_expr = $10->expr; $10->expr = nullptr;
	  cb.matches_all = $10->all; delete $10; }
	pending_cross_bins_.push_back(cb);
	delete[] $3; delete[] $5; }
  | cross_body_opt K_bins bins_name '=' bins_name K_with '(' expression ')' cross_matches_opt ';'
      { class_type_t::pform_cross_t::cross_bin_t cb;
	cb.name = lex_strings.make($3);
	cb.kind = class_type_t::pform_cross_t::cross_bin_t::BIN_NORMAL;
	cb.with_cross = lex_strings.make($5);
	cb.with_expr = $8;
	if ($10) { cb.matches_expr = $10->expr; $10->expr = nullptr;
	  cb.matches_all = $10->all; delete $10; }
	pending_cross_bins_.push_back(cb);
	delete[] $3; delete[] $5; }
  | cross_body_opt IDENTIFIER '.' IDENTIFIER '=' expression ';'
      { cov_option_set_(pending_cp_options_, @2, $2, $4, $6); }
  | cross_body_opt function_declaration
      { current_function = pending_cross_outer_function_; }
  | cross_body_opt error ';'
      { cerr << @2 << ": sorry: unsupported cross body item was "
	     << "ignored." << endl;
	yyerrok; }
  ;

/* The matches policy is evaluated against each candidate cross-bin tuple. */
cross_matches_clause
  : K_matches number
      { $$ = new class_type_t::pform_cross_t::matches_t;
	PENumber*value = new PENumber($2);
	FILE_NAME(value, @2);
	$$->expr = value; }
  | K_matches hierarchy_identifier
      { $$ = new class_type_t::pform_cross_t::matches_t;
	PEIdent*value = pform_new_ident(@2, *$2);
	FILE_NAME(value, @2);
	$$->expr = value;
	delete $2; }
  | K_matches '$'
      { $$ = new class_type_t::pform_cross_t::matches_t;
	$$->all = true; }
  ;

cross_matches_opt
  : %empty { $$ = nullptr; }
  | cross_matches_clause { $$ = $1; }
  ;

/* cross_bins_expr: binsof-based set expression for cross body items.
   Keep suffix binding explicit: with wraps one subtree before && or
   || combines it, so repeated suffixes cannot overwrite one another. */
cross_bins_expr
  : cross_bins_or { $$ = $1; }
  ;

cross_bins_or
  : cross_bins_or K_LOR cross_bins_and
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_OR;
	s->a = $1; s->b = $3; $$ = s; }
  | cross_bins_and { $$ = $1; }
  ;

cross_bins_and
  : cross_bins_and K_LAND cross_bins_with
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_AND;
	s->a = $1; s->b = $3; $$ = s; }
  | cross_bins_with { $$ = $1; }
  ;

cross_bins_with
  : cross_bins_with K_with '(' expression ')' cross_matches_opt
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_WITH;
	s->a = $1; s->with_expr = $4;
	if ($6) { s->matches_expr = $6->expr; $6->expr = nullptr;
	  s->matches_all = $6->all; delete $6; }
	$$ = s; }
  | cross_bins_unary { $$ = $1; }
  ;

cross_bins_unary
  : '!' cross_bins_condition %prec UNARY_PREC
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_NOT;
	s->a = $2; $$ = s; }
  | cross_bins_primary { $$ = $1; }
  ;

cross_bins_primary
  : hierarchy_identifier attribute_list_opt argument_list_parens
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_SET;
	s->set_expr = pform_make_call_function(@1, *$1, *$3);
	delete $1;
	pform_discard_call_attributes($2);
	delete $3;
	$$ = s; }
  | cross_bins_condition { $$ = $1; }
  | '(' cross_bins_expr ')'
      { $$ = $2; }
  ;

cross_bins_condition
  : K_binsof '(' IDENTIFIER ')'
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_BINSOF;
	s->cp_name = lex_strings.make($3);
	delete[] $3;
	$$ = s; }
  | K_binsof '(' IDENTIFIER '.' IDENTIFIER ')'
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_BINSOF;
	s->cp_name = lex_strings.make($3);
	s->bin_name = lex_strings.make($5);
	delete[] $3; delete[] $5;
	$$ = s; }
  | K_binsof '(' IDENTIFIER ')' K_intersect '{' inside_range_list '}'
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_BINSOF;
	s->cp_name = lex_strings.make($3);
	if ($7) {
	      for (auto& r : *$7) {
		    if (r.is_range)
			  s->intersect_ranges.push_back(std::make_pair(r.lo, r.hi));
		    else if (!r.is_range && r.hi) {
			  s->intersect_ranges.push_back(std::make_pair(r.hi, r.hi));
			  r.hi = nullptr;
		    }
	      }
	      delete $7;
	}
	delete[] $3;
	$$ = s; }
  | K_binsof '(' IDENTIFIER '.' IDENTIFIER ')' K_intersect '{' inside_range_list '}'
      { auto*s = new class_type_t::pform_cross_t::select_t();
	s->op = class_type_t::pform_cross_t::select_t::SEL_BINSOF;
	s->cp_name = lex_strings.make($3);
	s->bin_name = lex_strings.make($5);
	if ($9) {
	      for (auto& r : *$9) {
		    if (r.is_range)
			  s->intersect_ranges.push_back(std::make_pair(r.lo, r.hi));
		    else if (!r.is_range && r.hi) {
			  s->intersect_ranges.push_back(std::make_pair(r.hi, r.hi));
			  r.hi = nullptr;
		    }
	      }
	      delete $9;
	}
	delete[] $3; delete[] $5;
	$$ = s; }
  ;


/* transition_seq_list: one or more transition sequences (v=>v), ... .
   Keep each term's value-set alternatives and repetition metadata intact;
   elaboration can then choose a compact automaton representation. */
transition_seq_list
  : '(' transition_list ')'
      { $$ = new std::vector<std::vector<
		class_type_t::pform_cov_trans_term_t>>();
	$$->push_back(std::move(*$2));
	delete $2; }
  | transition_seq_list ',' '(' transition_list ')'
	{ $1->push_back(std::move(*$4));
	delete $4;
	$$ = $1; }
  ;

/* One transition term is a set of values/ranges with an optional repeat. */
transition_term
  : transition_step_set
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_ONCE); }
  | transition_step_set K_LBSTAR expression ']'
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_CONSECUTIVE,
		$3, $3); }
  | transition_step_set K_LBSTAR expression ':' expression ']'
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_CONSECUTIVE,
		$3, $5); }
  | transition_step_set K_LBGOTO expression ']'
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_GOTO,
		$3, $3); }
  | transition_step_set K_LBGOTO expression ':' expression ']'
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_GOTO,
		$3, $5); }
  | transition_step_set K_LBEQ expression ']'
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_NONCONSECUTIVE,
		$3, $3); }
  | transition_step_set K_LBEQ expression ':' expression ']'
      { $$ = cov_transition_term_($1,
		class_type_t::pform_cov_trans_term_t::TRANS_NONCONSECUTIVE,
		$3, $5); }
  ;

/* One transition step is a set of values/ranges. */
transition_step_set
  : trans_step
      { $$ = new std::list<inside_range_t>();
	inside_range_t r;
	r.lo = $1->first;
	r.hi = $1->second;
	r.is_range = r.lo != r.hi;
	$$->push_back(r);
	delete $1; }
  | transition_step_set ',' trans_step
      { inside_range_t r;
	r.lo = $3->first;
	r.hi = $3->second;
	r.is_range = r.lo != r.hi;
	$1->push_back(r);
	delete $3;
	$$ = $1; }
  ;

/* transition_list is kept as a collection of already-expanded simple
   sequences. PExpr endpoints are parse-form arena objects and are shared
   read-only when one prefix participates in several Cartesian products. */
transition_list
  : transition_term
      { $$ = new std::vector<class_type_t::pform_cov_trans_term_t>();
	$$->push_back(std::move(*$1));
	delete $1; }
  | transition_list K_EG transition_term
      { $1->push_back(std::move(*$3));
	delete $3;
	$$ = $1; }
  ;

trans_step
  : expression
      { $$ = new std::pair<PExpr*,PExpr*>($1, $1); }
  | '[' expression ':' expression ']'
      { $$ = new std::pair<PExpr*,PExpr*>($2, $4); }
  | '[' expression ':' '$' ']'
      { $$ = new std::pair<PExpr*,PExpr*>($2, nullptr); }
  | '[' '$' ':' expression ']'
      { $$ = new std::pair<PExpr*,PExpr*>(nullptr, $4); }
  ;

/* ========= End covergroup grammar ========= */

data_declaration /* IEEE1800-2005: A.2.1.3 */
   : attribute_list_opt K_const_opt data_type list_of_variable_decl_assignments ';'
      { data_type_t *data_type = $3;
	if (!data_type) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @3);
	}
	pform_makewire(@3, 0, str_strength, $4, NetNet::IMPLICIT_REG, data_type,
		       $1, $2);
      }
  | attribute_list_opt K_const_opt K_var data_type_or_implicit list_of_variable_decl_assignments ';'
      { data_type_t *data_type = $4;
	if (!data_type) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @3);
	}
	pform_make_var(@3, $5, data_type, $1, $2);
      }
    /* IEEE 1800-2017 6.23: `var type(...) name;`. As with the typedef
       alternative above, this is its own narrow, K_var-prefixed
       alternative rather than a `data_type` addition. Measured with
       `bison -d -v --report=state`, this exact shape costs zero
       conflicts; the same shape WITHOUT the leading `var` (plain
       `type(a) c;`) was tried too and costs +1 reduce/reduce (it lands
       in an already-51-way-ambiguous declaration-start state), so that
       bare form is deliberately not accepted -- `var` is required. */
  | attribute_list_opt K_const_opt K_var K_type '(' expression ')' list_of_variable_decl_assignments ';'
      { data_type_t*dt;
	if (PETypename*tn = dynamic_cast<PETypename*>($6))
	      dt = new type_reference_t(tn->get_type());
	else
	      dt = new type_reference_t($6);
	FILE_NAME(dt, @4);
	pform_make_var(@4, $8, dt, $1, $2);
      }
  | attribute_list_opt K_event event_variable_list ';'
      { if ($3) pform_make_events(@2, $3);
      }
  | attribute_list_opt package_import_declaration
  ;

package_scope
  : PACKAGE_IDENTIFIER K_SCOPE_RES
      { lex_in_package_scope($1);
        $$ = $1;
      }
  ;

/* Keep the package lexer context active through the member token, then carry
   the complete prefix to both type and class-scope consumers. This lets the
   parser decide after the common `pkg::type` prefix whether `)` ends a type
   actual or `#`/`::` continues a scoped reference. */
package_type_identifier_base
  : package_scope TYPE_IDENTIFIER
      { lex_in_package_scope(0);
	$$.text = $2.text;
	$$.type = $2.type;
	$$.package = $1;
	$$.type_args = 0;
      }
  ;

package_type_identifier
  : package_type_identifier_base
      { $$ = $1; }
  | package_type_identifier_base type_parameter_value
      { $$ = $1;
	$$.type_args = $2;
      }
  ;

ps_type_identifier /* IEEE1800-2017: A.9.3 */
 : TYPE_IDENTIFIER
      { $$ = pform_make_type_reference(@1, $1.type);
	delete[]$1.text;
      }
  | package_type_identifier
      { $$ = pform_make_type_reference(@1, $1.type, $1.package, $1.type_args);
	delete[] $1.text;
      }
  ;

/* Data types that can have packed dimensions directly attached to it */
packed_array_data_type /* IEEE1800-2005: A.2.2.1 */
  : enum_data_type
      { $$ = $1; }
  | struct_data_type
      { $$ = $1; }
  | class_scoped_type_identifier
      { $$ = $1; }
  | ps_type_identifier type_parameter_value
      { if (typeref_t*tmp = dynamic_cast<typeref_t*>($1))
	      tmp->set_parameter_values($2);
	else
	      delete_parmvalue_t($2);
	$$ = $1;
      }
  | ps_type_identifier
  ;

simple_packed_type /* Integer and vector types */
  : integer_vector_type unsigned_signed_opt dimensions_opt
      { vector_type_t*tmp = new vector_type_t($1, $2, $3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | atom_type signed_unsigned_opt
      { atom_type_t*tmp = new atom_type_t($1, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_time unsigned_signed_opt
      { atom_type_t*tmp = new atom_type_t(atom_type_t::TIME, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

data_type /* IEEE1800-2005: A.2.2.1 */
  : simple_packed_type
      { $$ = $1;
      }
  | non_integer_type
      { real_type_t*tmp = new real_type_t($1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | packed_array_data_type dimensions_opt
      { if ($2) {
	      parray_type_t*tmp = new parray_type_t($1, $2);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
        } else {
	      $$ = $1;
        }
      }
  | K_string
      { string_type_t*tmp = new string_type_t;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  /* IEEE 1800-2023 6.23 permits type(this) as a class self type,
     including in a function return type and a declaration without var. */
  | K_type '(' K_this ')'
      { PEIdent*ident = new PEIdent(perm_string::literal(THIS_TOKEN), UINT_MAX);
	FILE_NAME(ident, @3);
	type_reference_t*tmp = new type_reference_t(ident);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_virtual virtual_interface_type
      { FILE_NAME($2, @1);
	$$ = $2;
      }
  ;

virtual_interface_identifier
  : TYPE_IDENTIFIER
      { $$ = $1; }
  | IDENTIFIER
      { $$.text = $1;
	$$.type = nullptr;
      }
  | K_interface TYPE_IDENTIFIER
      { $$ = $2;
	@$ = @2;
      }
  | K_interface IDENTIFIER
      { $$.text = $2;
	$$.type = nullptr;
	@$ = @2;
      }
  ;

virtual_interface_type
  : virtual_interface_identifier parameter_value_opt
      { if ($1.type
	    && dynamic_cast<const interface_type_t*>(
		  $1.type->get_data_type()) == nullptr)
	      yyerror(@1, "error: virtual may only be used with interface types.");
	interface_type_t*tmp =
	      new interface_type_t(lex_strings.make($1.text), true);
	FILE_NAME(tmp, @1);
	tmp->set_parameter_values($2);
	delete[] $1.text;
	$$ = tmp;
      }
  | virtual_interface_identifier parameter_value_opt '.' IDENTIFIER
      { if ($1.type
	    && dynamic_cast<const interface_type_t*>(
		  $1.type->get_data_type()) == nullptr)
	      yyerror(@1, "error: virtual may only be used with interface types.");
	interface_type_t*tmp =
	      new interface_type_t(lex_strings.make($1.text), true);
	FILE_NAME(tmp, @1);
	tmp->set_parameter_values($2);
	tmp->modport = lex_strings.make($4);
	delete[] $1.text;
	delete[] $4;
	$$ = tmp;
      }
  ;

/* Data type or nothing, but not implicit */
data_type_opt
  : data_type { $$ = $1; }
  | { $$ = 0; }

  /* The data_type_or_implicit rule is a little more complex then the
     rule documented in the IEEE format syntax in order to allow for
     signaling the special case that the data_type is completely
     absent. The context may need that information to decide to resort
     to left context. */

scalar_vector_opt /*IEEE1800-2005: optional support for packed array */
  : K_vectored
      { /* Ignore */ }
  | K_scalared
      { /* Ignore */ }
  |
      { /* Ignore */ }
  ;

data_type_or_implicit /* IEEE1800-2005: A.2.2.1 */
  : data_type_or_implicit_no_opt
  | { $$ = nullptr; }

data_type_or_implicit_no_opt
  : data_type
      { $$ = $1; }
  | signing dimensions_opt
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, $1, $2);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | scalar_vector_opt dimensions
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, $2);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  ;

/* IEEE 1800-2017 A.2.2.1: interconnect accepts only an implicit data
 * type (signing and packed dimensions), never an explicit logic/typedef. */
interconnect_implicit_type
  :
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @$);
	$$ = tmp;
      }
  | K_signed dimensions_opt
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, true, $2);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_unsigned dimensions_opt
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, $2);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | dimensions
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, $1);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_vectored dimensions
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, $2);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_scalared dimensions
      { vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, $2);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;


data_type_or_void
  : data_type
      { $$ = $1; }
  | K_void
      { void_type_t*tmp = new void_type_t;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

data_type_or_implicit_or_void
  : data_type_or_implicit
      { $$ = $1; }
  | TYPE_IDENTIFIER type_parameter_value dimensions_opt
      { typeref_t*type = pform_make_type_reference(@1, $1.type);
	type->set_parameter_values($2);
	delete[] $1.text;
	if ($3) {
	      $$ = new parray_type_t(type, $3);
	      FILE_NAME($$, @1);
	} else {
	      $$ = type;
	}
      }
  | parameterized_class_scoped_type_identifier dimensions_opt
      { if ($2) {
	      $$ = new parray_type_t($1, $2);
	      FILE_NAME($$, @1);
	} else {
	      $$ = $1;
	}
      }
  | K_void
      { void_type_t*tmp = new void_type_t;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

deferred_immediate_assertion_item /* IEEE1800-2012: A.6.10 */
  : block_identifier_opt deferred_immediate_assertion_statement
      { pform_sva_clear_assertion_label();
	pform_sva_pop_immediate_assertion_context();
	Statement*item = $2;
	/* IEEE 1800-2017 16.3: a statement label creates a named
	   begin-end block around the assertion. Apart from making %m and
	   hierarchy correct, retaining this distinct scope preserves the
	   assertion identity needed by future cancellation support. */
	if ($1 && item) {
	      PBlock*scope = pform_push_block_scope(@1, $1, PBlock::BL_SEQ);
	      scope->deferred_assertion_label_scope();
	      pform_pop_scope();
	      std::vector<Statement*> body(1, item);
	      scope->set_statement(body);
	      item = scope;
	}
	delete[] $1;
	/* IEEE 1800-2017 16.4: a deferred immediate assertion item is
	   equivalent to an always_comb containing the assertion. Keep the
	   behavior in the current Module/PGenerate scope so generate items
	   are elaborated once per generated instance. */
	if (item) {
	      pform_checker_note_static_deferred(@2);
	      PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_COMB, item, 0);
	      FILE_NAME(tmp, @2);
	}
      }
  ;

deferred_immediate_assertion_statement /* IEEE1800-2012 A.6.10 */
  : assert_or_assume deferred_mode '(' expression ')' statement_or_null %prec less_than_K_else
      {
	if (gn_supported_assertions_flag) {
	      $$ = pform_make_deferred_assertion(@1, @$, $4, $6, 0, $1, $2 != 0);
	} else {
	      if (gn_unsupported_assertions_flag) {
		    yyerror(@1, "sorry: Deferred assertions are not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      }
	      delete $4;
	      delete $6;
	      $$ = 0;
	}
      }
  | assert_or_assume deferred_mode '(' expression ')' K_else statement_or_null
      {
	if (gn_supported_assertions_flag) {
	      /* Preserve an explicit null else action. A null pointer in the
	         factory means that the else arm was omitted and therefore
	         requests the standard default $error action. */
	      Statement*fail = $7;
	      if (!fail) {
		    fail = new PNoop;
		    FILE_NAME(fail, @6);
	      }
	      $$ = pform_make_deferred_assertion(@1, @$, $4, 0, fail, $1, $2 != 0);
	} else {
	      if (gn_unsupported_assertions_flag) {
		    yyerror(@1, "sorry: Deferred assertions are not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      }
	      delete $4;
	      delete $7;
	      $$ = 0;
	}
      }
  | assert_or_assume deferred_mode '(' expression ')' statement_or_null K_else statement_or_null
      {
	if (gn_supported_assertions_flag) {
	      /* As above, distinguish an explicit null else arm from a
	         syntactically absent else arm. */
	      Statement*fail = $8;
	      if (!fail) {
		    fail = new PNoop;
		    FILE_NAME(fail, @7);
	      }
	      $$ = pform_make_deferred_assertion(@1, @$, $4, $6, fail, $1, $2 != 0);
	} else {
	      if (gn_unsupported_assertions_flag) {
		    yyerror(@1, "sorry: Deferred assertions are not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      }
	      delete $4;
	      delete $6;
	      delete $8;
	      $$ = 0;
	}
      }
  | K_cover deferred_mode '(' expression ')' statement_or_null
      {
	if (gn_supported_assertions_flag) {
	      $$ = pform_make_deferred_cover(@1, @$, $4, $6, $2 != 0);
	} else {
	      delete $4;
	      delete $6;
	      $$ = 0;
	      if (gn_unsupported_assertions_flag) {
		    yyerror(@1, "sorry: Deferred assertions are not supported."
			    " Try -gno-assertions or -gsupported-assertions"
			    " to turn this message off.");
	      }
	}
      }
  | assert_or_assume deferred_mode '(' error ')' statement_or_null %prec less_than_K_else
      { yyerror(@1, "error: Malformed conditional expression.");
	delete $6;
	$$ = 0;
      }
  | assert_or_assume deferred_mode '(' error ')' K_else statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	delete $7;
	$$ = 0;
      }
  | assert_or_assume deferred_mode '(' error ')' statement_or_null K_else statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	delete $6;
	delete $8;
	$$ = 0;
      }
  | K_cover deferred_mode '(' error ')' statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	delete $6;
	$$ = 0;
      }
  ;

deferred_mode
  : '#' DEC_NUMBER
      { if (!$2->is_zero()) {
	      yyerror(@2, "error: Delay value must be zero for deferred assertion.");
	}
        delete $2;
	$$ = 0; }
  | K_final
      { $$ = 1; }
  ;

  /* NOTE: The "module" rule of the description combines the
     module_declaration, program_declaration, and interface_declaration
     rules from the standard description. */

description /* IEEE1800-2005: A.1.2 */
  : module
  | extern_module_declaration
  | udp_primitive
  | config_declaration
  | nature_declaration
  | package_declaration
  | discipline_declaration
  | package_item
  | bind_directive
  | KK_attribute '(' IDENTIFIER ',' STRING ',' STRING ')'
      { perm_string tmp3 = lex_strings.make($3);
	pform_set_type_attrib(tmp3, $5, $7);
	delete[] $3;
	delete[] $5;
      }
  | ';'
      { }
  ;

description_list
  : description
  | description_list description
  ;

  /* SystemVerilog bind directive (IEEE 1800-2017/2023: A.1.4 / 23.11).
     Module/interface targets, selected hierarchical instance targets,
     relative instance targets, and target instance lists all feed the
     same pending-bind list. Resolve them only after every source file
     has been parsed (pform_apply_binds). */
bind_directive
  : /* Bind to a specific hierarchical instance (IEEE 1800-2017/2023
     Syntax 23-9). Keep the path structured so constant selects on
     generate scopes and module instance arrays survive parsing:
       bind top.g[1].u <bound_module> <instance> (...);
       bind children[2] <bound_module> <instance> (...);
     A one-component, unselected name is disambiguated after parsing:
     a local instance wins over a same-named module/interface type. */
    K_bind bind_instance_path IDENTIFIER parameter_value_opt gate_instance_list ';'
      { perm_string target;
	std::list<pform_name_t>*paths = 0;
	if ($2->size() == 1 && $2->front().index.empty()) {
	      target = $2->front().name;
	} else {
	      target = lex_strings.make("");
	      paths = new std::list<pform_name_t>;
	      paths->push_back(*$2);
	}
	pform_bind_directive(@1, target, lex_strings.make($3),
			     $4, $5, paths);
	delete $2;
	delete[]$3;
      }
  | K_bind bind_root_instance_path IDENTIFIER parameter_value_opt gate_instance_list ';'
      { std::list<pform_name_t>*paths = new std::list<pform_name_t>;
	paths->push_back(*$2);
	pform_bind_directive(@1, lex_strings.make(""), lex_strings.make($3),
			     $4, $5, paths);
	delete $2;
	delete[]$3;
      }
  | K_bind bind_instance_path TYPE_IDENTIFIER parameter_value_opt gate_instance_list ';'
      { perm_string target;
	std::list<pform_name_t>*paths = 0;
	if ($2->size() == 1 && $2->front().index.empty()) {
	      target = $2->front().name;
	} else {
	      target = lex_strings.make("");
	      paths = new std::list<pform_name_t>;
	      paths->push_back(*$2);
	}
	pform_bind_directive(@1, target, lex_strings.make($3.text),
			     $4, $5, paths);
	delete $2;
	delete[]$3.text;
      }
  | K_bind bind_root_instance_path TYPE_IDENTIFIER parameter_value_opt gate_instance_list ';'
      { std::list<pform_name_t>*paths = new std::list<pform_name_t>;
	paths->push_back(*$2);
	pform_bind_directive(@1, lex_strings.make(""),
			     lex_strings.make($3.text), $4, $5, paths);
	delete $2;
	delete[]$3.text;
      }
  /* Bind with a target instance list:
       bind <target_module> : <inst>[, <inst>...] <bound_module> ...;
     Entries use hierarchical lookup from the directive's containing
     generate/module scope, or an absolute path rooted at a module/interface
     definition. They are never resolved by a global terminal-name search. */
  | K_bind IDENTIFIER ':' bind_instance_path_list IDENTIFIER parameter_value_opt gate_instance_list ';'
      { pform_bind_directive(@1, lex_strings.make($2),
			     lex_strings.make($5), $6, $7, $4);
	delete[]$2;
	delete[]$5;
      }
  | K_bind IDENTIFIER ':' bind_instance_path_list TYPE_IDENTIFIER parameter_value_opt gate_instance_list ';'
      { pform_bind_directive(@1, lex_strings.make($2),
			     lex_strings.make($5.text), $6, $7, $4);
	delete[]$2;
	delete[]$5.text;
      }
  | K_bind TYPE_IDENTIFIER ':' bind_instance_path_list IDENTIFIER parameter_value_opt gate_instance_list ';'
      { pform_bind_directive(@1, lex_strings.make($2.text),
			     lex_strings.make($5), $6, $7, $4);
	delete[]$2.text;
	delete[]$5;
      }
  | K_bind TYPE_IDENTIFIER ':' bind_instance_path_list TYPE_IDENTIFIER parameter_value_opt gate_instance_list ';'
      { pform_bind_directive(@1, lex_strings.make($2.text),
			     lex_strings.make($5.text), $6, $7, $4);
	delete[]$2.text;
	delete[]$5.text;
      }
  | K_bind IDENTIFIER ':' error ';'
      { yyerror(@1, "error: malformed bind target instance list. "
	        "Supported: bind <module> : <inst>[, <inst>...] "
	        "<module> <instance> (...); constant instance-array "
	        "selects are allowed.");
	delete[]$2;
      }
  | K_bind IDENTIFIER error ';'
      { yyerror(@1, "sorry: this bind directive form is not supported "
	        "yet. Supported: bind <target_module> <module> [#(...)] "
	        "<instance> (...);");
	delete[]$2;
      }
  ;

  /* Hierarchical instance path for bind directives. This deliberately
     accepts only bit selects: Syntax 23-9 permits constant_bit_select,
     not part-select or indexed-part-select forms. Constancy and range
     are checked against the elaborated instance hierarchy. */
bind_instance_path
  : IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	delete[]$1;
      }
  | TYPE_IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1.text)));
	delete[]$1.text;
      }
  | bind_instance_path '.' IDENTIFIER
      { pform_name_t*tmp = $1;
	tmp->push_back(name_component_t(lex_strings.make($3)));
	delete[]$3;
	$$ = tmp;
      }
  | bind_instance_path '.' TYPE_IDENTIFIER
      { pform_name_t*tmp = $1;
	tmp->push_back(name_component_t(lex_strings.make($3.text)));
	delete[]$3.text;
	$$ = tmp;
      }
  | bind_instance_path '[' expression ']'
      { pform_name_t*tmp = $1;
	index_component_t select;
	select.sel = index_component_t::SEL_BIT;
	select.msb = $3;
	tmp->back().index.push_back(select);
	$$ = tmp;
      }
  ;

bind_root_instance_path
  : SYSTEM_IDENTIFIER '.' bind_instance_path
      { if (strcmp($1, "$root") != 0)
	      yyerror(@1, "error: Only $root may prefix a bind target path.");
	name_component_t root(lex_strings.make("$root"));
	$3->push_front(root);
	delete[]$1;
	$$ = $3;
      }
  ;

bind_instance_path_list
  : bind_instance_path
      { std::list<pform_name_t>*tmp = new std::list<pform_name_t>;
	tmp->push_back(*$1);
	delete $1;
	$$ = tmp;
      }
  | bind_root_instance_path
      { std::list<pform_name_t>*tmp = new std::list<pform_name_t>;
	tmp->push_back(*$1);
	delete $1;
	$$ = tmp;
      }
  | bind_instance_path_list ',' bind_instance_path
      { std::list<pform_name_t>*tmp = $1;
	tmp->push_back(*$3);
	delete $3;
	$$ = tmp;
      }
  | bind_instance_path_list ',' bind_root_instance_path
      { std::list<pform_name_t>*tmp = $1;
	tmp->push_back(*$3);
	delete $3;
	$$ = tmp;
      }
  ;


   /* This implements the [ : IDENTIFIER ] part of the constructor
      rule documented in IEEE1800-2005: A.1.8 */
endnew_opt : ':' K_new | ;

  /* The dynamic_array_new rule is kinda like an expression, but it is
     treated differently by rules that use this "expression". Watch out! */

dynamic_array_new /* IEEE1800-2005: A.2.4 */
  : K_new '[' expression ']'
      { $$ = new PENewArray($3, 0);
	FILE_NAME($$, @1);
      }
  | K_new '[' expression ']' '(' expression ')'
      { $$ = new PENewArray($3, $6);
	FILE_NAME($$, @1);
      }
  ;

for_step /* IEEE1800-2005: A.6.8 */
  : lpvalue '=' expression
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '=' expression
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | for_step ',' lpvalue '=' expression
      { PAssign*tmp = new PAssign($3, $5);
	FILE_NAME(tmp, @3);
	$$ = append_for_step_stmt(@1, $1, tmp);
      }
  | for_step ',' parameterized_scoped_identifier '=' expression
      { PAssign*tmp = new PAssign($3, $5);
	FILE_NAME(tmp, @3);
	$$ = append_for_step_stmt(@1, $1, tmp);
      }
  | inc_or_dec_expression
      { $$ = pform_compressed_assign_from_inc_dec(@1, $1); }
  | for_step ',' inc_or_dec_expression
      { Statement*tmp = pform_compressed_assign_from_inc_dec(@3, $3);
	$$ = append_for_step_stmt(@1, $1, tmp);
      }
  | compressed_statement
      { $$ = $1; }
  | for_step ',' compressed_statement
      { $$ = append_for_step_stmt(@1, $1, $3); }
  ;

for_step_opt
  : for_step { $$ = $1; }
  | { $$ = nullptr; }
  ;

  /* The function declaration rule matches the function declaration
     header, then pushes the function scope. This causes the
     definitions in the func_body to take on the scope of the function
     instead of the module. */
function_declaration /* IEEE1800-2005: A.2.6 */
  /* Parser fallback for constructor-shaped declarations when the
     generic function path is chosen (helps avoid grammar ambiguity
     regressions introduced by temporary scoped-method support). */
  : K_function lifetime_opt K_new
      { recover_stale_function_scope(@1);
	current_function = pform_push_function_scope(@1, "new", $2);
      }
    tf_port_list_parens_opt ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endfunction endnew_opt
      { current_function->set_ports($5);
	pform_set_constructor_return(current_function);
	pform_set_this_class(@3, current_function);
	current_function_set_statement(@3, $8);
	pform_pop_scope();
	current_function = 0;
      }

  | function_declaration_header ';'
    tf_item_list_opt statement_or_null_list_opt K_endfunction
      { current_function->set_ports($3);
	current_function_set_statement($4? @4 : @1, $4);
	pform_set_this_class(@1, current_function);
	pform_pop_scope();
	current_function = 0;
      }
    label_opt
      { check_end_label(@7, "function", $1, $7);
	delete[]$1;
      }

  | function_declaration_header '(' tf_port_list_opt ')' ';'
    block_item_decls_opt statement_or_null_list_opt K_endfunction
      { current_function->set_ports($3);
	current_function_set_statement($7? @7 : @1, $7);
	pform_set_this_class(@1, current_function);
	pform_pop_scope();
	current_function = 0;
	if ($3 == 0) {
	      pform_requires_sv(@1, "Functions with no ports");
	}
      }
    label_opt
      { check_end_label(@10, "function", $1, $10);
	delete[]$1;
      }

  /* Detect and recover from some errors. */

  | K_function lifetime_opt K_new error K_endfunction endnew_opt
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	yyerror(@1, "error: Syntax error defining constructor.");
	yyerrok;
      }

  | function_declaration_header error K_endfunction
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	yyerror(@1, "error: Syntax error defining function.");
	yyerrok;
      }
    label_opt
      { check_end_label(@5, "function", $1, $5);
	delete[]$1;
      }

  ;

function_declaration_header
  : K_function lifetime_opt data_type_or_implicit_or_void function_identifier
      { recover_stale_function_scope(@1);
	LexicalScope::lifetime_t lifetime = $2;
	if (pending_cross_scope_active_
	    && lifetime == LexicalScope::INHERITED)
	      lifetime = LexicalScope::AUTOMATIC;
	current_function = pform_push_function_scope(@1, $4, lifetime,
					      pending_cross_scope_active_);
	pform_cross_bind_function_types_(current_function);
	current_function->set_return($3);
	$$ = $4;
	@$ = @4;
      }
  | K_function lifetime_opt data_type_or_implicit_or_void function_identifier '.' function_identifier
      { recover_stale_function_scope(@1);
	pform_requires_sv(@1, "Interface-port-qualified function definition");
	current_function = pform_push_interface_function_scope(@1, $4, $6, $2);
	current_function->set_return($3);
	$$ = $6;
	@$ = @6;
	delete[] $4;
      }
  | method_function_keyword lifetime_opt data_type_or_implicit_or_void function_identifier
      { recover_stale_function_scope(@1);
	LexicalScope::lifetime_t lifetime = $2;
	if (pending_cross_scope_active_
	    && lifetime == LexicalScope::INHERITED)
	      lifetime = LexicalScope::AUTOMATIC;
	current_function = pform_push_function_scope(@1, $4, lifetime,
					      pending_cross_scope_active_);
	current_function->set_method_override_specifiers($1);
	pform_cross_bind_function_types_(current_function);
	current_function->set_return($3);
	$$ = $4;
	@$ = @4;
      }
  ;

function_identifier
  : IDENTIFIER
  | FUNCTION_IDENTIFIER
  ;

genvar_iteration /* IEEE1800-2012: A.4.2 */
  : IDENTIFIER '=' expression
      { $$.text = $1;
        $$.expr = $3;
      }
  | IDENTIFIER compressed_operator expression
      { $$.text = $1;
        $$.expr = pform_genvar_compressed(@1, $1, $2, $3);;
      }
  | IDENTIFIER K_INCR
      { $$.text = $1;
        $$.expr = pform_genvar_inc_dec(@1, $1, true);
      }
  | IDENTIFIER K_DECR
      { $$.text = $1;
        $$.expr = pform_genvar_inc_dec(@1, $1, false);
      }
  | K_INCR IDENTIFIER
      { $$.text = $2;
        $$.expr = pform_genvar_inc_dec(@1, $2, true);
      }
  | K_DECR IDENTIFIER
      { $$.text = $2;
        $$.expr = pform_genvar_inc_dec(@1, $2, false);
      }
  ;

import_export /* IEEE1800-2012: A.2.9 */
  : K_import { $$ = true; }
  | K_export { $$ = false; }
  ;

implicit_class_handle /* IEEE1800-2005: A.8.4 */
  : K_this '.' { $$ = pform_create_this(); }
  | K_super '.' { $$ = pform_create_super(); }
  | K_this '.' K_super '.' { $$ = pform_create_super(); }
  ;

/* `this` or `super` followed by an identifier */
class_hierarchy_identifier
  : implicit_class_handle hierarchy_identifier
      { $1->splice($1->end(), *$2);
	delete $2;
	$$ = $1;
      }
  ;

  /* SystemVerilog adds support for the increment/decrement
     expressions, which look like a++, --a, etc. These are primaries
     but are in their own rules because they can also be
     statements. Note that the operator can only take l-value
     expressions. */

inc_or_dec_expression /* IEEE1800-2005: A.4.3 */
  : K_INCR lpvalue %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('I', $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_INCR parameterized_scoped_identifier %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('I', $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | lpvalue K_INCR %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('i', $1);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | parameterized_scoped_identifier K_INCR %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('i', $1);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | K_DECR lpvalue %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('D', $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_DECR parameterized_scoped_identifier %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('D', $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | lpvalue K_DECR %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('d', $1);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | parameterized_scoped_identifier K_DECR %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('d', $1);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  ;

inside_value_range
  : expression
      { inside_range_t*r = new inside_range_t;
	r->lo = nullptr;  r->hi = $1;  r->is_range = false;
	$$ = r;
      }
  | '[' expression ':' expression ']'
      { inside_range_t*r = new inside_range_t;
	r->lo = $2;  r->hi = $4;  r->is_range = true;
	$$ = r;
      }
  /* [lo:$] â€” $ means maximum value in bins/inside context */
  | '[' expression ':' '$' ']'
      { inside_range_t*r = new inside_range_t;
	r->lo = $2;  r->hi = nullptr;  r->is_range = true;
	$$ = r;
      }
  /* [$:hi] */
  | '[' '$' ':' expression ']'
      { inside_range_t*r = new inside_range_t;
	r->lo = nullptr;  r->hi = $4;  r->is_range = true;
	$$ = r;
      }
  | '[' expression K_PLUS_MINUS expression ']'
      { $$ = pform_tolerance_range_(@1, $2, $4, false);
      }
  | '[' expression K_PLUS_PERCENT_MINUS expression ']'
      { $$ = pform_tolerance_range_(@1, $2, $4, true);
      }
  ;

inside_range_list
  : inside_range_list ',' inside_value_range
      { $1->push_back(*$3);  delete $3;  $$ = $1; }
  | inside_value_range
      { $$ = new std::list<inside_range_t>();
	$$->push_back(*$1);  delete $1;
      }
  ;

inside_expression /* IEEE1800-2005 A.8.3 */
  : expression K_inside '{' inside_range_list '}'
      { PEInside*tmp = new PEInside($1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  ;

integer_vector_type /* IEEE1800-2005: A.2.2.1 */
  : K_reg   { $$ = IVL_VT_LOGIC; } /* A synonym for logic. */
  | K_bit   { $$ = IVL_VT_BOOL; }
  | K_logic { $$ = IVL_VT_LOGIC; }
  | K_bool  { $$ = IVL_VT_BOOL; } /* Icarus Verilog xtypes extension */
  ;

join_keyword /* IEEE1800-2005: A.6.3 */
  : K_join
      { $$ = PBlock::BL_PAR; }
  | K_join_none
      { $$ = PBlock::BL_JOIN_NONE; }
  | K_join_any
      { $$ = PBlock::BL_JOIN_ANY; }
  ;

fork_block_start
  : K_fork label_opt
      { $$ = $2; }
  | IDENTIFIER ':' K_fork
      { pform_requires_sv(@1, "Statement label");
	$$ = $1;
      }
  ;

begin_scope_start
  : K_begin label_opt
      { $$ = pform_start_procedural_block(@1, $2, PBlock::BL_SEQ); }
  ;

labeled_begin_scope_start
  : IDENTIFIER ':' K_begin
      { $$ = pform_start_procedural_block(@1, $1, PBlock::BL_SEQ); }
  ;

labeled_statement_scope_start
  : IDENTIFIER ':'
      { pform_requires_sv(@1, "Statement label");
	$$ = pform_start_procedural_block(@1, $1, PBlock::BL_SEQ);
      }
  ;

compat_begin_scope_start
  : ')' K_begin label_opt
      { $$ = pform_start_procedural_block(@2, $3, PBlock::BL_SEQ); }
  ;

fork_scope_start
  : fork_block_start
      { $$ = pform_start_procedural_block(@1, $1, PBlock::BL_PAR); }
  ;

jump_statement /* IEEE1800-2005: A.6.5 */
  : K_break ';'
      { PBreak*tmp = new PBreak;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_continue ';'
      { PContinue*tmp = new PContinue;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_return ';'
      { PReturn*tmp = new PReturn(0);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_return expression ';'
      { PReturn*tmp = new PReturn($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

lifetime /* IEEE1800-2005: A.2.1.3 */
  : K_automatic { $$ = LexicalScope::AUTOMATIC; }
  | K_static    { $$ = LexicalScope::STATIC; }
  ;

lifetime_opt /* IEEE1800-2005: A.2.1.3 */
  : lifetime { $$ = $1; }
  |          { $$ = LexicalScope::INHERITED; }
  ;

method_function_keyword
  : K_function dynamic_override_specifiers
      {
	pform_check_method_override_interface_class_(@2);
	$$ = $2;
      }
  ;

method_task_keyword
  : K_task dynamic_override_specifiers
      {
	pform_check_method_override_interface_class_(@2);
	$$ = $2;
      }
  ;

class_item_method_function_keyword
  : K_function { $$ = 0; }
  | method_function_keyword { $$ = $1; }
  ;

class_item_method_task_keyword
  : K_task { $$ = 0; }
  | method_task_keyword { $$ = $1; }
  ;

dynamic_override_specifiers
  : ':' K_initial { $$ = METHOD_OVERRIDE_INITIAL; }
  | ':' K_extends { $$ = METHOD_OVERRIDE_EXTENDS; }
  | ':' K_final { $$ = METHOD_OVERRIDE_FINAL; }
  | dynamic_override_specifiers ':' K_initial
      { if ($1 & METHOD_OVERRIDE_INITIAL)
	      yyerror(@3, "error: Duplicate ':initial' method override specifier.");
	if ($1 & METHOD_OVERRIDE_EXTENDS)
	      yyerror(@3, "error: ':initial' and ':extends' are mutually exclusive method override specifiers.");
	if ($1 & METHOD_OVERRIDE_FINAL)
	      yyerror(@3, "error: ':initial' must precede ':final' in method override specifiers.");
	$$ = $1 | METHOD_OVERRIDE_INITIAL;
      }
  | dynamic_override_specifiers ':' K_extends
      { if ($1 & METHOD_OVERRIDE_EXTENDS)
	      yyerror(@3, "error: Duplicate ':extends' method override specifier.");
	if ($1 & METHOD_OVERRIDE_INITIAL)
	      yyerror(@3, "error: ':initial' and ':extends' are mutually exclusive method override specifiers.");
	if ($1 & METHOD_OVERRIDE_FINAL)
	      yyerror(@3, "error: ':extends' must precede ':final' in method override specifiers.");
	$$ = $1 | METHOD_OVERRIDE_EXTENDS;
      }
  | dynamic_override_specifiers ':' K_final
      { if ($1 & METHOD_OVERRIDE_FINAL)
	      yyerror(@3, "error: Duplicate ':final' method override specifier.");
	$$ = $1 | METHOD_OVERRIDE_FINAL;
      }
  ;

constraint_override_specifiers_opt
  : { $$ = 0; }
  | constraint_override_specifiers { $$ = $1; }
  ;

constraint_override_specifiers
  : ':' K_initial { $$ = class_type_t::CONSTRAINT_OVERRIDE_INITIAL; }
  | ':' K_extends { $$ = class_type_t::CONSTRAINT_OVERRIDE_EXTENDS; }
  | ':' K_final { $$ = class_type_t::CONSTRAINT_OVERRIDE_FINAL; }
  | ':' K_initial ':' K_final
      { $$ = class_type_t::CONSTRAINT_OVERRIDE_INITIAL
	     | class_type_t::CONSTRAINT_OVERRIDE_FINAL; }
  | ':' K_extends ':' K_final
      { $$ = class_type_t::CONSTRAINT_OVERRIDE_EXTENDS
	     | class_type_t::CONSTRAINT_OVERRIDE_FINAL; }
  ;

/* Open the provisional loop scope immediately after `for ('. Anonymous enum
   literals and other data-type side effects must be registered in the same
   implicit scope as the declared variable, not in the enclosing block. The
   non-declaring header path releases this provisional scope before its body. */
for_loop_prefix
  : K_for '('
      { $$ = pform_start_for_loop_scope(@1, nullptr); }
  | IDENTIFIER ':' K_for '('
      { pform_requires_sv(@1, "Statement label");
	$$ = pform_start_for_loop_scope(@3, $1);
	delete[] $1;
      }
  | TYPE_IDENTIFIER ':' K_for '('
      { pform_requires_sv(@1, "Statement label");
	$$ = pform_start_for_loop_scope(@3, $1.text);
	delete[] $1.text;
      }
  ;

for_nondeclaration_header
  : for_loop_prefix lpvalue '=' expression ';' expression_opt ';'
    for_step_opt ')'
      { $$ = pform_prepare_for_nondeclaration(
	      $1, FOR_INIT_ASSIGNMENT, $2, $4, $6, $8);
	$1 = nullptr;
      }
  | for_loop_prefix parameterized_scoped_identifier '=' expression ';'
    expression_opt ';' for_step_opt ')'
      { $$ = pform_prepare_for_nondeclaration(
	      $1, FOR_INIT_SCOPED_ASSIGNMENT, $2, $4, $6, $8);
	$1 = nullptr;
      }
  | for_loop_prefix ';' expression_opt ';' for_step_opt ')'
      { $$ = pform_prepare_for_nondeclaration(
	      $1, FOR_INIT_EMPTY, nullptr, nullptr, $3, $5);
	$1 = nullptr;
      }

  /* Indexed assignment to a class/package-scoped static member. These spell
     the same symbols as the dimensioned class-scoped declaration above, so
     LALR shares one state through `dimensions' and separates them on the
     following token: an identifier continues a declaration, `=' lands here.
     `dimensions' is deliberately not optional; the undimensioned assignment
     stays on the existing parameterized_scoped_identifier alternative. */
  | for_loop_prefix TYPE_IDENTIFIER K_SCOPE_RES identifier_name dimensions
    '=' expression ';' expression_opt ';' for_step_opt ')'
      { PExpr*lval = pform_make_for_scoped_indexed_lvalue(
	      @2, $2.text, $4, $5, nullptr);
	delete[] $2.text;
	delete[] $4;
	$$ = pform_prepare_for_nondeclaration(
	      $1, FOR_INIT_SCOPED_ASSIGNMENT, lval, $7, $9, $11);
	$1 = nullptr;
      }

  | for_loop_prefix TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES
    identifier_name dimensions '=' expression ';' expression_opt ';'
    for_step_opt ')'
      { PExpr*lval = pform_make_for_scoped_indexed_lvalue(
	      @2, $2.text, $5, $6, $3);
	delete[] $2.text;
	delete[] $5;
	$$ = pform_prepare_for_nondeclaration(
	      $1, FOR_INIT_SCOPED_ASSIGNMENT, lval, $8, $10, $12);
	$1 = nullptr;
      }

  | for_loop_prefix package_type_identifier K_SCOPE_RES identifier_name
    dimensions '=' expression ';' expression_opt ';' for_step_opt ')'
      { PExpr*lval = pform_make_for_scoped_indexed_lvalue(
	      @2, $2.text, $4, $5, $2.type_args);
	delete[] $2.text;
	delete[] $4;
	$$ = pform_prepare_for_nondeclaration(
	      $1, FOR_INIT_SCOPED_ASSIGNMENT, lval, $7, $9, $11);
	$1 = nullptr;
      }
  ;

/* Named header carrier for a declaring for-loop. Besides making ownership
   explicit, this gives Bison a real symbol whose destructor can roll back
   and release the implicit lexical scope if the following body is malformed. */
for_variable_declaration_prefix
  : for_loop_prefix for_var_decl_list ';'
      { $$ = pform_install_for_variable_declarations($1, $2);
	$1 = nullptr;
	$2 = nullptr;
      }
  ;

for_variable_declaration_header
  : for_variable_declaration_prefix expression_opt ';' for_step_opt ')'
      { $$ = pform_attach_for_loop_control($1, $2, $4);
	$1 = nullptr;
      }
  ;

  /* Loop statements are kinds of statements. */

foreach_statement_start
  : K_foreach
      { $$ = nullptr; }
  | IDENTIFIER ':' K_foreach
      { pform_requires_sv(@1, "Statement label");
	$$ = $1;
      }
  ;

loop_statement /* IEEE1800-2005: A.6.8 */
  : for_nondeclaration_header statement_or_null
      { $$ = pform_finish_for_nondeclaration($1, $2);
	$1 = nullptr;
      }

      /* IEEE 1800-2017/2023 12.7 and 12.7.1: every item is declared,
         one declaration may contain same-type comma continuations, and a
         later comma may start another declaration with a distinct data
         type. The midrule creates the implicit scope before parsing the
         body; declaration initializers have already been transferred into
         that scope's ordered per-entry initializer list. */
  | for_variable_declaration_header statement_or_null
      { $$ = pform_finish_for_variable_declarations($1, $2);
	$1 = nullptr;
      }

  | K_forever statement_or_null
      { PForever*tmp = new PForever($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  | K_repeat '(' expression ')' statement_or_null
      { PRepeat*tmp = new PRepeat($3, $5);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  | K_while '(' expression ')' statement_or_null
      { PWhile*tmp = new PWhile($3, $5);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  | K_do statement_or_null K_while '(' expression ')' ';'
      { PDoWhile*tmp = new PDoWhile($5, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

      // When matching a foreach loop, implicitly create a named block
      // to hold the definitions for the index variables.
  | foreach_statement_start '(' foreach_array_identifier '[' loop_variables ']' ')'
      { 
	pform_start_foreach_scope(@1, $1);

	pform_make_foreach_declarations(@1, $3, $5);
      }
    statement_or_null
      { PForeach*tmp_for = 0;
	bool supported_target = true;
	for (pform_name_t::const_iterator cur = $3->begin()
		   ; cur != $3->end() ; ++cur) {
	      if (!cur->index.empty()) {
		    supported_target = false;
		    break;
	      }
	}
	if (supported_target) {
	      tmp_for = pform_make_foreach(@1, *$3, $5, $9);
	} else {
		      pform_requires_sv(@1, "foreach over hierarchical array target");
		      warn_count += 1;
		      delete $5;
		      delete $9;
		}
	delete $3;

	pform_pop_scope();
	PBlock*tmp_blk = current_block_stack.top();
	current_block_stack.pop();
	if (tmp_for) {
	      vector<Statement*>tmp_for_list(1);
	      tmp_for_list[0] = tmp_for;
	      tmp_blk->set_statement(tmp_for_list);
	}
	$$ = tmp_blk;
      }

      // A selected outer dimension followed by the looped dimensions:
      // foreach (key[0][i]). This is distinct from foreach(key[,i]): the
      // first form fixes the outer index and iterates the selected value.
  | foreach_statement_start '(' foreach_array_identifier '[' expression ']' '['
    loop_variables ']' ')'
      {
	pform_start_foreach_scope(@1, $1);

	/* Attach the fixed-selector index onto the array name NOW (not in
	   the final action below, after the body is parsed) so
	   pform_make_foreach_declarations sees a properly-indexed
	   array_name and can resolve the trailing loop variable's real
	   declared type (e.g. `string' for a string-keyed associative
	   array) through foreach_index_type_t's "selected" branch, the
	   same helper the undotted selected-prefix rule above uses. A
	   bare `int' fallback here silently mistypes the loop variable for
	   any non-int-keyed associative target, which the vvp code
	   generator's %aa/first/str vs. %aa/first/sv opcode choice depends
	   on -- getting this wrong doesn't fail loudly, it just iterates
	   zero elements (confirmed with a real runtime check, not just a
	   compile check; see DD-040). */
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_BIT;
	itmp.msb = $5;
	itmp.lsb = nullptr;
	$3->back().index.push_back(itmp);
	pform_make_foreach_declarations(@1, $3, $8);
      }
    statement_or_null
      { PForeach*tmp_for = pform_make_foreach(@1, *$3, $8, $12);
	delete $3;

	pform_pop_scope();
	PBlock*tmp_blk = current_block_stack.top();
	current_block_stack.pop();
	std::vector<Statement*>tmp_for_list(1);
	tmp_for_list[0] = tmp_for;
	tmp_blk->set_statement(tmp_for_list);
	$$ = tmp_blk;
      }

      // Support foreach(arr[const].member[var]): fixed outer index, loop over
      // the inner member array. E.g. foreach (paths[0].slices[i]).
  | foreach_statement_start '(' foreach_array_identifier '[' expression ']' '.'
    foreach_array_identifier '[' loop_variables ']' ')'
      {
	pform_start_foreach_scope(@1, $1);

        index_component_t itmp;
        itmp.sel = index_component_t::SEL_BIT;
        itmp.msb = $5;
        itmp.lsb = nullptr;
        $3->back().index.push_back(itmp);
        $3->splice($3->end(), *$8);
        pform_make_foreach_declarations(@1, $3, $10);
      }
    statement_or_null
      { /* paths[0].slices[i] â€” hierarchical target with a selected prefix */
	pform_name_t*tmp_name = $3;
	delete $8;

	PForeach*tmp_for = pform_make_foreach(@1, *tmp_name, $10, $14);
	delete tmp_name;

	pform_pop_scope();
	PBlock*tmp_blk = current_block_stack.top();
	current_block_stack.pop();
	vector<Statement*>tmp_for_list(1);
	tmp_for_list[0] = tmp_for;
	tmp_blk->set_statement(tmp_for_list);
	$$ = tmp_blk;
      }

      // A bare selected-prefix identifier reduces through loop_variables
      // because of the foreach header ambiguity. It is a selector expression,
      // not an additional loop-variable declaration (12.7.3).
  | foreach_statement_start '(' foreach_array_identifier '[' loop_variables ']' '.'
    foreach_array_identifier '[' loop_variables ']' ')'
      {
	pform_start_foreach_scope(@1, $1);

        if ($5->size() == 1 && !$5->front().nil()) {
              index_component_t itmp;
              itmp.sel = index_component_t::SEL_BIT;
              itmp.msb = new PEIdent($5->front(), @5.lexical_pos);
              FILE_NAME(itmp.msb, @5);
              itmp.lsb = nullptr;
              $3->back().index.push_back(itmp);
              $3->splice($3->end(), *$8);
              pform_make_foreach_declarations(@1, $3, $10);
        } else {
              pform_make_foreach_declarations(@1, nullptr, $10);
        }
      }
    statement_or_null
      { bool prefix_ok = $5->size() == 1 && !$5->front().nil();
        if (!prefix_ok)
              yyerror(@1, "error: A selected foreach prefix requires one index expression.");

	PForeach*tmp_for = 0;
	if (prefix_ok) {
	      tmp_for = pform_make_foreach(@1, *$3, $10, $14);

	} else {
	      delete $10;
	      delete $14;
	}
	delete $5;
	delete $8;
	delete $3;

	pform_pop_scope();
	PBlock*tmp_blk = current_block_stack.top();
	current_block_stack.pop();
	if (tmp_for) {
	      vector<Statement*>tmp_for_list(1);
	      tmp_for_list[0] = tmp_for;
	      tmp_blk->set_statement(tmp_for_list);
	}
	$$ = tmp_blk;
      }

      // The undotted counterpart of the selected-prefix rule just above:
      // `foreach (arr[id][msg])' where `arr' is a nested associative/
      // unpacked array and `id' already denotes a value in an enclosing
      // scope, selecting one nested sub-array rather than declaring a
      // fresh loop variable (IEEE 1800-2017/2023 12.7.3: "It shall be an
      // error for any loop variable to have the same identifier as the
      // array" implies an outer-scope identifier reused here is a
      // selector, not a redeclaration). The bare identifier still
      // reduces through `loop_variables' for the same 1-token-lookahead
      // reason the dotted form's comment explains; there is just no `.
      // foreach_array_identifier' between the two bracket groups here.
      // Real, unmodified OpenTitan DV source relies on exactly this
      // shape (hw/dv/sv/dv_utils/dv_report_catcher.sv: `foreach
      // (m_changed_sev[id][msg])' over a `uvm_severity
      // m_changed_sev[string][string]' where `id' is already a local
      // variable). Confirmed independently: slang (--std 1800-2017)
      // accepts it, 0 errors.
  | foreach_statement_start '(' foreach_array_identifier foreach_selector_prefixes '['
    loop_variables ']' ')'
      {
	pform_start_foreach_scope(@1, $1);

	  /* Every selector in `arr[bank][part][i]' is checked the same way.
	     The shape check alone (single non-nil identifier) cannot tell a
	     genuine selector from a plain typo'd/undeclared second loop
	     variable -- both look identical to the parser. IEEE 1800-2017/
	     2023 12.7.3 draws the line by whether that identifier is
	     "already declared in a scope enclosing the foreach statement";
	     check that now, while `id' is still just a name and before
	     anything downstream can quietly treat an unresolved reference
	     as a valid (if degraded) index expression. */
        bool shape_ok = true;
        bool declared_ok = true;
        for (perm_string name : *$4) {
              if (name.nil()) {
                    shape_ok = declared_ok = false;
                    continue;
              }
              if (pform_name_visible_in_enclosing_scope(@4, name))
                    continue;
              declared_ok = false;
              cerr << @4 << ": error: '" << name << "' is not a "
                      "declared variable in any enclosing scope; a "
                      "foreach selector prefix (`array[" << name
                   << "][...]') must name one, not introduce a new loop "
                      "variable here." << endl;
              error_count += 1;
        }
        if (declared_ok) {
              for (perm_string name : *$4) {
                    index_component_t itmp;
                    itmp.sel = index_component_t::SEL_BIT;
                    itmp.msb = new PEIdent(name, @4.lexical_pos);
                    FILE_NAME(itmp.msb, @4);
                    itmp.lsb = nullptr;
                    $3->back().index.push_back(itmp);
              }
              pform_make_foreach_declarations(@1, $3, $6);
        } else {
              pform_make_foreach_declarations(@1, nullptr, $6);
        }
        if (!shape_ok)
              yyerror(@1, "error: A selected foreach prefix requires one index expression.");
        // Keep the verdict for the final action; the prefix names have
        // been consumed into the array name's index list above.
        $4->clear();
        if (!declared_ok) $4->push_back(perm_string());
      }
    statement_or_null
      { // An undeclared or malformed selector already reported its error.
	bool declared_ok = $4->empty();

	PForeach*tmp_for = 0;
	if (declared_ok) {
	      tmp_for = pform_make_foreach(@1, *$3, $6, $10);
	} else {
	      delete $6;
	      delete $10;
	}
	delete $4;
	delete $3;

	pform_pop_scope();
	PBlock*tmp_blk = current_block_stack.top();
	current_block_stack.pop();
	if (tmp_for) {
	      vector<Statement*>tmp_for_list(1);
	      tmp_for_list[0] = tmp_for;
	      tmp_blk->set_statement(tmp_for_list);
	}
	$$ = tmp_blk;
      }

  /* Error forms for loop statements. */

  /* These recover from a malformed loop header. They must spell the shared
     `for_loop_prefix' carrier rather than `K_for \'(\'' directly: a second
     literal spelling would leave both the carrier\'s reduction and these
     alternatives live in the state after `for (\', and Bison would then
     prefer the shift. That silently diverts every declaration-led header
     (TYPE_IDENTIFIER, PACKAGE_IDENTIFIER, ...) and, through
     `%precedence IDENTIFIER\', the ordinary lvalue header as well, into an
     lpvalue that only these error rules can complete. Reducing the carrier
     unconditionally is what keeps 12.7.1 declarations reachable at all.

     A successful reduction here does not run the `for_loop_prefix\'
     destructor, so each alternative releases the provisional scope itself. */
  | for_loop_prefix lpvalue '=' expression ';' expression_opt ';' error ')'
    statement_or_null
      { const struct vlltype for_loc = $1->loc;
	pform_destroy_for_variable_scope($1);
	$1 = nullptr;
	delete $2;
	delete $4;
	delete $6;
	delete $10;
	$$ = 0;
	yyerror(for_loc, "error: Error in for loop step assignment.");
      }

  | for_loop_prefix lpvalue '=' expression ';' error ';' for_step_opt ')'
    statement_or_null
      { const struct vlltype for_loc = $1->loc;
	pform_destroy_for_variable_scope($1);
	$1 = nullptr;
	delete $2;
	delete $4;
	delete $8;
	delete $10;
	$$ = 0;
	yyerror(for_loc, "error: Error in for loop condition expression.");
      }

  | for_loop_prefix error ';' expression_opt ';' for_step_opt ')'
    statement_or_null
      { /* Recovery fallback for a for-loop initializer that is neither a
	   legal 12.7.1 declaration nor a legal assignment. */
	const struct vlltype for_loc = $1->loc;
	pform_destroy_for_variable_scope($1);
	$1 = nullptr;
	yyerrok;
	check_for_loop(for_loc, nullptr, $4, $6);
	PForStatement*tmp = new PForStatement(nullptr, nullptr, $4, $6, $8);
	FILE_NAME(tmp, for_loc);
	warn_count += 1;
	cerr << for_loc << ": warning: unsupported for-loop initializer syntax ignored." << endl;
	$$ = tmp;
      }

  | for_loop_prefix error ')' statement_or_null
      { const struct vlltype for_loc = $1->loc;
	pform_destroy_for_variable_scope($1);
	$1 = nullptr;
	delete $4;
	$$ = 0;
	yyerror(for_loc, "error: Incomprehensible for loop.");
      }

  | K_while '(' error ')' statement_or_null
      { $$ = 0;
	yyerror(@1, "error: Error in while loop condition.");
      }

  | K_do statement_or_null K_while '(' error ')' ';'
      { $$ = 0;
	yyerror(@1, "error: Error in do/while loop condition.");
      }

  | foreach_statement_start '(' foreach_array_identifier '[' error ']' ')' statement_or_null
      { $$ = 0;
        yyerror(@4, "error: Errors in foreach loop variables list.");
	delete $3;
      }
  ;


list_of_variable_decl_assignments /* IEEE1800-2005 A.2.3 */
  : variable_decl_assignment
      { std::list<decl_assignment_t*>*tmp = new std::list<decl_assignment_t*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | list_of_variable_decl_assignments ',' variable_decl_assignment
      { std::list<decl_assignment_t*>*tmp = $1;
	tmp->push_back($3);
	$$ = tmp;
      }
  ;

initializer_opt
 : '=' expression { $$ = $2; }
 | { $$ = nullptr; }
 ;

/* IEEE 1800-2017 6.20.2.1 permits the symbolic unbounded value only in
   parameter assignments (and as the argument of $isunbounded). Keep `$'
   out of general expr_primary: placing it there makes queue/open-range `$'
   ambiguous in sixteen parser states and also accepts it as an ordinary
   numeric expression. */
parameter_initializer_opt
 : initializer_opt
 | '=' '$'
     { pform_requires_sv(@2, "unbounded parameter value");
	PEUnbounded*tmp = new PEUnbounded;
	FILE_NAME(tmp, @2);
	$$ = tmp;
     }
 ;

var_decl_initializer_opt
 : initializer_opt
 | '=' class_new { $$ = $2; }
 | '=' dynamic_array_new { $$ = $2; }
 ;

variable_decl_assignment /* IEEE1800-2005 A.2.3 */
  : IDENTIFIER dimensions_opt var_decl_initializer_opt
      { if ($3 && pform_peek_scope()->var_init_needs_explicit_lifetime()
	    && (var_lifetime == LexicalScope::INHERITED)) {
	      cerr << @1 << ": warning: Static variable initialization requires "
			    "explicit lifetime in this context." << endl;
	      warn_count += 1;
	}

	decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { lex_strings.make($1), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	if ($2) {
	      tmp->index = *$2;
	      delete $2;
	}
	tmp->expr.reset($3);
	delete[]$1;
	$$ = tmp;
      }
  /* Allow a TYPE_IDENTIFIER as a variable name â€” it shadows the type in local scope */
  | TYPE_IDENTIFIER dimensions_opt var_decl_initializer_opt
      { if ($3 && pform_peek_scope()->var_init_needs_explicit_lifetime()
	    && (var_lifetime == LexicalScope::INHERITED)) {
	      cerr << @1 << ": warning: Static variable initialization requires "
			    "explicit lifetime in this context." << endl;
	      warn_count += 1;
	}

	decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { lex_strings.make($1.text), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	if ($2) {
	      tmp->index = *$2;
	      delete $2;
	}
	tmp->expr.reset($3);
	delete[]$1.text;
	$$ = tmp;
      }
  /* A package name occupies a separate namespace, so it remains a valid
     declarator even though the lexer classifies it for package references. */
  | PACKAGE_IDENTIFIER dimensions_opt var_decl_initializer_opt
      { if ($3 && pform_peek_scope()->var_init_needs_explicit_lifetime()
	    && (var_lifetime == LexicalScope::INHERITED)) {
	      cerr << @1 << ": warning: Static variable initialization requires "
			    "explicit lifetime in this context." << endl;
	      warn_count += 1;
	}

	decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { $1->pscope_name(), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	if ($2) {
	      tmp->index = *$2;
	      delete $2;
	}
	tmp->expr.reset($3);
	$$ = tmp;
      }
  ;


  /* The fixed selectors of `foreach (arr[bank][part][i])': each bracket
     group names one variable already declared in an enclosing scope
     (IEEE 1800-2017/2023 12.7.3). A malformed group becomes a nil entry
     so the consumer can report it. The groups parse through
     loop_variables for the one-token-lookahead reason given above. */
foreach_selector_prefixes
  : '[' loop_variables ']'
      { std::list<perm_string>*tmp = new std::list<perm_string>;
	tmp->push_back($2->size() == 1 ? $2->front() : perm_string());
	delete $2;
	$$ = tmp;
      }
  | foreach_selector_prefixes '[' loop_variables ']'
      { $1->push_back($3->size() == 1 ? $3->front() : perm_string());
	delete $3;
	$$ = $1;
      }
  ;

loop_variables /* IEEE1800-2005: A.6.8 */
  : loop_variables ',' IDENTIFIER
      { std::list<perm_string>*tmp = $1;
	tmp->push_back(lex_strings.make($3));
	delete[]$3;
	$$ = tmp;
      }
  | loop_variables ',' TYPE_IDENTIFIER
      { std::list<perm_string>*tmp = $1;
	tmp->push_back(lex_strings.make($3.text));
	delete[]$3.text;
	$$ = tmp;
      }
  | loop_variables ','
      { std::list<perm_string>*tmp = $1;
	tmp->push_back(perm_string());
	$$ = tmp;
      }
  | IDENTIFIER
      { std::list<perm_string>*tmp = new std::list<perm_string>;
	tmp->push_back(lex_strings.make($1));
	delete[]$1;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER
      { std::list<perm_string>*tmp = new std::list<perm_string>;
	tmp->push_back(lex_strings.make($1.text));
	delete[]$1.text;
	$$ = tmp;
      }
  |
      { std::list<perm_string>*tmp = new std::list<perm_string>;
	tmp->push_back(perm_string());
	$$ = tmp;
      }
  ;

method_qualifier /* IEEE1800-2005: A.1.8 */
  : /* explicit virtual task/function forms are parsed directly */
  ;

method_qualifier_opt
  :
  ;

modport_declaration /* IEEE1800-2012: A.2.9 */
  : K_modport
      { if (!pform_in_interface())
	      yyerror(@1, "error: modport declarations are only allowed "
			  "in interfaces.");
      }
    modport_item_list ';'

modport_item_list
  : modport_item
  | modport_item_list ',' modport_item
  ;

modport_item
  : IDENTIFIER
      { pform_start_modport_item(@1, $1); }
    '(' modport_ports_list ')'
      { pform_end_modport_item(@1); }
  ;

  /* The modport_ports_list is a LALR(2) grammar. When the parser sees a
     ',' it needs to look ahead to the next token to decide whether it is
     a continuation of the preceding modport_ports_declaration, or the
     start of a new modport_ports_declaration. bison only supports LALR(1),
     so we have to handcraft a mini parser for this part of the syntax.
     last_modport_port holds the state for this mini parser.*/

modport_ports_list
  : modport_ports_declaration
  | modport_ports_list ',' modport_ports_declaration
  | modport_ports_list ',' named_expression
      { if (last_modport_port.type == MP_SIMPLE) {
	      pform_add_modport_port(@3, last_modport_port.direction,
				     $3->name, $3->parm);
	} else {
	      yyerror(@3, "error: modport expression not allowed here.");
	}
	delete $3;
      }
  | modport_ports_list ',' modport_tf_port
	      { if (last_modport_port.type != MP_TF) {
		      yyerror(@3, "error: task/function declaration not allowed here.");
		      pform_discard_modport_tf_prototype();
		} else
		      pform_commit_modport_tf_prototype(
			    @3, last_modport_port.is_import);
	      }
  | modport_ports_list ',' IDENTIFIER
      { if (last_modport_port.type == MP_SIMPLE) {
	      pform_add_modport_port(@3, last_modport_port.direction,
				     lex_strings.make($3), 0);
	} else if (last_modport_port.type == MP_TF) {
	      pform_add_modport_tf_port(@3, last_modport_port.is_import,
					lex_strings.make($3));
	} else {
	      yyerror(@3, "error: List of identifiers not allowed here.");
	}
	delete[] $3;
      }
  | modport_ports_list ','
      { yyerror(@2, "error: Superfluous comma in port declaration list."); }
  ;

modport_ports_declaration
  : attribute_list_opt port_direction IDENTIFIER
      { last_modport_port.type = MP_SIMPLE;
	last_modport_port.direction = $2;
	pform_add_modport_port(@3, $2, lex_strings.make($3), 0);
	delete[] $3;
	delete $1;
      }
  | attribute_list_opt port_direction named_expression
      { last_modport_port.type = MP_SIMPLE;
	last_modport_port.direction = $2;
	pform_add_modport_port(@3, $2, $3->name, $3->parm);
	delete $3;
	delete $1;
      }
  /* Task/function modport ports (IEEE 1800-2017/2023 25.7). An import
     identifies an interface subroutine. An export instead names a provider
     in the module connected to the interface port; keep that polarity for
     elaboration even though qualified provider definitions are not yet
     representable by this parser. */
  | attribute_list_opt import_export IDENTIFIER
      { last_modport_port.type = MP_TF;
	last_modport_port.is_import = $2;
	pform_add_modport_tf_port(@3, $2, lex_strings.make($3));
	delete[] $3;
	delete $1;
      }
  | attribute_list_opt import_export modport_tf_port
      { last_modport_port.type = MP_TF;
	last_modport_port.is_import = $2;
	pform_commit_modport_tf_prototype(@3, $2);
	delete $1;
      }
  | attribute_list_opt K_clocking IDENTIFIER
      { last_modport_port.type = MP_CLOCKING;
	last_modport_port.direction = NetNet::NOT_A_PORT;
	pform_add_modport_clocking_port(@3, lex_strings.make($3));
	delete[] $3;
	delete $1;
      }
  ;

modport_tf_port
  : K_task IDENTIFIER
      { pform_start_modport_tf_prototype(@2); }
    tf_port_list_parens_opt
      { pform_finish_modport_tf_prototype(
	      @2, lex_strings.make($2), false, nullptr, $4);
	delete[] $2;
      }
  | K_function data_type_or_void function_identifier
      { pform_start_modport_tf_prototype(@3); }
    tf_port_list_parens_opt
      { pform_finish_modport_tf_prototype(
	      @3, lex_strings.make($3), true, $2, $5);
	delete[] $3;
      }
  ;

clocking_declaration /* IEEE 1800-2017 14.3: legal in module, interface,
                        program, and checker scope. */
  : K_clocking IDENTIFIER event_control ';'
      { pform_start_clocking_block(@2, $2, $3); }
    clocking_items_opt K_endclocking label_opt
      { check_end_label(@8, "clocking", pform_clocking_block_name(), $8);
        pform_end_clocking_block(@7); }
  /* 14.12: named default clocking declaration. */
  | K_default K_clocking IDENTIFIER event_control ';'
      { pform_start_clocking_block(@3, $3, $4, true); }
    clocking_items_opt K_endclocking label_opt
      { check_end_label(@9, "clocking", pform_clocking_block_name(), $9);
        pform_end_clocking_block(@8); }
  /* 14.12: anonymous default clocking declaration. */
  | K_default K_clocking event_control ';'
      { pform_start_clocking_block(@2, 0, $3, true); }
    clocking_items_opt K_endclocking label_opt
      { check_end_label(@8, "clocking", nullptr, $8);
        pform_end_clocking_block(@7); }
  /* A.1.4 module_or_generate_item_declaration: `default clocking id;`
     selects a clocking block declared elsewhere in this scope. */
  | K_default K_clocking IDENTIFIER ';'
      { pform_set_default_clocking_ref(@3, $3); }
  /* IEEE 1800-2017 14.14: global clocking. Declares only the clocking
     event (no items); referenced as $global_clock. */
  | K_global K_clocking IDENTIFIER event_control ';'
      { pform_start_clocking_block(@3, $3, $4, false, true); }
    clocking_items_opt K_endclocking label_opt
      { check_end_label(@9, "clocking", pform_clocking_block_name(), $9);
        pform_end_clocking_block(@8); }
  | K_global K_clocking event_control ';'
      { pform_start_clocking_block(@2, 0, $3, false, true); }
    clocking_items_opt K_endclocking label_opt
      { check_end_label(@8, "clocking", nullptr, $8);
        pform_end_clocking_block(@7); }
  /* M9 (IEEE 1800-2017 16.15): `default disable iff expr;` applies to
     every concurrent assertion in this module that lacks its own
     disable clause.
     The grammar (A.2.10) is
        default disable iff expression_or_dist ;
     with NO parentheses. Requiring them rejected the ordinary spelling
     -- OpenTitan's tlul_assert.sv writes
        default disable iff disable_sva || !rst_ni;
     -- as "Invalid module item", and the parser then failed to recover
     for the rest of the module, so every later assertion in the file
     reported an error too. A parenthesized expression is still just an
     expression, so the previous form keeps working. */
  | K_default K_disable K_iff expression ';'
      { pform_sva_set_default_disable(@2, $4); }
  | property_declaration
  | sequence_declaration
  /* SV `sequence ... endsequence` and `property ... endproperty` â€”
     parameterized/complex forms are parsed and dropped via bison
     error recovery so SVA-rich modules still compile. */
  | K_sequence error K_endsequence
      { if (gn_supported_assertions_flag) {
              /* silently recover */
              error_count -= 1; /* offset the error from `error` token */
        }
        yyerrok;
      }
  | K_property error K_endproperty
      { if (gn_supported_assertions_flag) {
              error_count -= 1;
        }
        yyerrok;
      }

  /* IEEE 1800-2017 A.6.11. Directions and skews (14.4) are recorded
     per signal; input #1step samples the Preponed value, numeric
     input skews sample a delayed shadow, output skews delay the
     drive landing. Edge qualifiers on skews are recorded but not
     applied. */
/* Reuse the property declaration forms supported at module-like scope,
   without making clocking-block declarations legal in package/$unit scope. */
sequence_declaration /* IEEE 1800-2017/2023 16.8 */
  : K_sequence IDENTIFIER ';' sva_seq_expr ';' K_endsequence
      { pform_sva_declare_sequence(@2, $2, $4);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_seq_expr ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@8, "sequence", $2, $8);
	pform_sva_declare_sequence(@2, $2, $4);
	delete[] $2;
      }
  /* Sequence-level and/or are valid sequence_expr bodies too. Keep the
     combinator tree in the property-shaped sequence representation. */
  | K_sequence IDENTIFIER ';' sva_seq_comb ';' K_endsequence
      { pform_sva_declare_sequence_spec(@2, $2, $4);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_seq_comb ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@8, "sequence", $2, $8);
	pform_sva_declare_sequence_spec(@2, $2, $4);
	delete[] $2;
      }
  /* A throughout expression wraps a composite sequence in a tree, so keep
     the property-shaped declaration representation. */
  | K_sequence IDENTIFIER ';' sva_throughout_has_op ';' K_endsequence
      { pform_sva_declare_sequence_spec(@2, $2, $4);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_throughout_has_op ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@8, "sequence", $2, $8);
	pform_sva_declare_sequence_spec(@2, $2, $4);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_grouped_seq_concat ';'
      K_endsequence sva_sequence_end_label_opt
      { check_end_label(@7, "sequence", $2, $7);
	pform_sva_declare_sequence_spec(@2, $2, $4);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_seq_prefix_comb ';'
      K_endsequence sva_sequence_end_label_opt
      { check_end_label(@7, "sequence", $2, $7);
	pform_sva_declare_sequence_spec(@2, $2, $4);
	delete[] $2;
      }
  /* A sequence_expr can carry a leading clocking_event and can itself be a
     multiclocked/combinator sequence.  Preserve the property-shaped IR. */
  | K_sequence IDENTIFIER ';' event_control property_expr ';' K_endsequence
      { sva_property_t*p = $5;
	if (p) p->clk_evt = $4; else delete $4;
	pform_sva_declare_sequence_spec(@2, $2, p);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' event_control property_expr ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@9, "sequence", $2, $9);
	sva_property_t*p = $5;
	if (p) p->clk_evt = $4; else delete $4;
	pform_sva_declare_sequence_spec(@2, $2, p);
	delete[] $2;
      }
  /* A composite sequence is itself a sequence_expr and may continue through
     ##delay into an ordinary linear suffix. Keep this declaration-scoped
     route separate from property_expr: making it a global property rule
     creates broad ambiguities with every linear `sva_seq_expr ## ...'. */
  | K_sequence IDENTIFIER ';' event_control sva_seq_comb_concat ';' K_endsequence
      { sva_property_t*p = $5;
	if (p) p->clk_evt = $4; else delete $4;
	pform_sva_declare_sequence_spec(@2, $2, p);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' event_control sva_seq_comb_concat ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@9, "sequence", $2, $9);
	sva_property_t*p = $5;
	if (p) p->clk_evt = $4; else delete $4;
	pform_sva_declare_sequence_spec(@2, $2, p);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations event_control
      property_expr ';' K_endsequence
      { sva_property_t*p = $6;
	if (p) p->clk_evt = $5; else delete $5;
	pform_sva_declare_sequence_spec(@2, $2, p);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations event_control
      property_expr ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@10, "sequence", $2, $10);
	sva_property_t*p = $6;
	if (p) p->clk_evt = $5; else delete $5;
	pform_sva_declare_sequence_spec(@2, $2, p);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations sva_seq_expr ';' K_endsequence
      { pform_sva_declare_sequence(@2, $2, $5);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations sva_seq_expr ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@9, "sequence", $2, $9);
	pform_sva_declare_sequence(@2, $2, $5);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations sva_seq_comb ';' K_endsequence
      { pform_sva_declare_sequence_spec(@2, $2, $5);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations sva_seq_comb ';' K_endsequence ':' IDENTIFIER
      { check_end_label(@9, "sequence", $2, $9);
	pform_sva_declare_sequence_spec(@2, $2, $5);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations sva_grouped_seq_concat ';'
      K_endsequence sva_sequence_end_label_opt
      { check_end_label(@8, "sequence", $2, $8);
	pform_sva_declare_sequence_spec(@2, $2, $5);
	delete[] $2;
      }
  | K_sequence IDENTIFIER ';' sva_int_local_declarations sva_seq_prefix_comb ';'
      K_endsequence sva_sequence_end_label_opt
      { check_end_label(@8, "sequence", $2, $8);
	pform_sva_declare_sequence_spec(@2, $2, $5);
	delete[] $2;
      }
  | K_sequence IDENTIFIER '(' sva_sequence_formals ')' ';'
      sva_seq_expr ';' K_endsequence sva_sequence_end_label_opt
      { check_end_label(@10, "sequence", $2, $10);
	pform_sva_declare_sequence_p(@2, $2, $4, nullptr, $7);
	delete[] $2;
      }
  | K_sequence IDENTIFIER '(' sva_sequence_formals ')' ';'
      event_control sva_seq_expr ';' K_endsequence sva_sequence_end_label_opt
      { check_end_label(@11, "sequence", $2, $11);
	pform_sva_declare_sequence_p(@2, $2, $4, $7, $8);
	delete[] $2;
      }
  | K_sequence IDENTIFIER '(' sva_sequence_formals ')' ';'
      sva_int_local_declarations sva_seq_expr ';'
      K_endsequence sva_sequence_end_label_opt
      { check_end_label(@11, "sequence", $2, $11);
	pform_sva_declare_sequence_p(@2, $2, $4, nullptr, $8);
	delete[] $2;
      }
  | K_sequence IDENTIFIER '(' sva_sequence_formals ')' ';'
      sva_int_local_declarations event_control sva_seq_expr ';'
      K_endsequence sva_sequence_end_label_opt
      { check_end_label(@12, "sequence", $2, $12);
	pform_sva_declare_sequence_p(@2, $2, $4, $8, $9);
	delete[] $2;
      }
  ;

sva_sequence_end_label_opt
  : ':' IDENTIFIER { @$ = @2; $$ = $2; }
  | { $$ = nullptr; }
  ;

property_declaration
  : K_property IDENTIFIER ';' property_spec ';' K_endproperty
      { pform_sva_declare_property(@2, $2, $4);
	delete[] $2;
      }
  | K_property IDENTIFIER ';' property_spec ';' K_endproperty ':' IDENTIFIER
      { check_end_label(@8, "property", $2, $8);
	pform_sva_declare_property(@2, $2, $4);
	delete[] $2;
      }
  | K_property IDENTIFIER ';' sva_int_local_declarations event_control
      property_spec_disable_iff_opt property_expr ';' K_endproperty
      { sva_property_t*p = $7;
	if (p) { p->clk_evt = $5; p->disable_iff_expr = $6; }
	else { delete $5; delete $6; }
	pform_sva_declare_property(@2, $2, p);
	delete[] $2;
      }
  | K_property IDENTIFIER ';' sva_int_local_declarations event_control
      property_spec_disable_iff_opt property_expr ';' K_endproperty ':' IDENTIFIER
      { sva_property_t*p = $7;
	check_end_label(@11, "property", $2, $11);
	if (p) { p->clk_evt = $5; p->disable_iff_expr = $6; }
	else { delete $5; delete $6; }
	pform_sva_declare_property(@2, $2, p);
	delete[] $2;
      }
  | K_property IDENTIFIER ';' sva_int_local_declarations
      property_spec_disable_iff_opt property_expr ';' K_endproperty
      { sva_property_t*p = $6;
	if (p) p->disable_iff_expr = $5; else delete $5;
	pform_sva_declare_property(@2, $2, p);
	delete[] $2;
      }
  | K_property IDENTIFIER ';' sva_int_local_declarations
      property_spec_disable_iff_opt property_expr ';' K_endproperty ':' IDENTIFIER
      { sva_property_t*p = $6;
	check_end_label(@10, "property", $2, $10);
	if (p) p->disable_iff_expr = $5; else delete $5;
	pform_sva_declare_property(@2, $2, p);
	delete[] $2;
      }
  | K_property IDENTIFIER sva_property_formal_declaration
      property_spec ';' K_endproperty
      { pform_sva_declare_property_p(@2, $2, $3, $4);
	delete[] $2;
      }
  | K_property IDENTIFIER sva_property_formal_declaration
      property_spec ';' K_endproperty ':' IDENTIFIER
      { check_end_label(@8, "property", $2, $8);
	pform_sva_declare_property_p(@2, $2, $3, $4);
	delete[] $2;
      }
  | K_property IDENTIFIER sva_property_formal_declaration
      sva_int_local_declarations property_spec ';' K_endproperty
      { pform_sva_declare_property_p(@2, $2, $3, $5);
	delete[] $2;
      }
  | K_property IDENTIFIER sva_property_formal_declaration
      sva_int_local_declarations property_spec ';' K_endproperty ':' IDENTIFIER
      { check_end_label(@9, "property", $2, $9);
	pform_sva_declare_property_p(@2, $2, $3, $5);
	delete[] $2;
      }
  ;


clocking_item
  : K_input clocking_skew_opt list_of_identifiers ';'
      {
	    for (std::list<pform_ident_t>::iterator cur = $3->begin()
		       ; cur != $3->end() ; ++cur)
		  pform_add_clocking_signal(@3, cur->first, NetNet::PINPUT,
					    $2, 0);
	    delete $2;
	    delete $3;
      }
  | K_output clocking_skew_opt list_of_identifiers ';'
      {
	    for (std::list<pform_ident_t>::iterator cur = $3->begin()
		       ; cur != $3->end() ; ++cur)
		  pform_add_clocking_signal(@3, cur->first, NetNet::POUTPUT,
					    0, $2);
	    delete $2;
	    delete $3;
      }
  /* clocking_direction: `input [skew] output [skew] ids;` â€” the same
     signals are sampled on read and driven on write. */
  | K_input clocking_skew_opt K_output clocking_skew_opt list_of_identifiers ';'
      {
	    for (std::list<pform_ident_t>::iterator cur = $5->begin()
		       ; cur != $5->end() ; ++cur)
		  pform_add_clocking_signal(@5, cur->first, NetNet::PINOUT,
					    $2, $4);
	    delete $2;
	    delete $4;
	    delete $5;
      }
  | K_inout list_of_identifiers ';'
      {
	    for (std::list<pform_ident_t>::iterator cur = $2->begin()
		       ; cur != $2->end() ; ++cur)
		  pform_add_clocking_signal(@2, cur->first, NetNet::PINOUT,
					    0, 0);
	    delete $2;
      }
  | K_inout IDENTIFIER '=' expression ';'
      {
	    pform_add_clocking_signal(@2, lex_strings.make($2),
				      NetNet::PINOUT, 0, 0, $4);
	    delete[] $2;
      }
  /* IEEE 1800-2017 A.6.11 clocking_decl_assign: `input a = expr;`
     declares a clockvar sampling an arbitrary (typically
     hierarchical) signal. Single-name form; the signal-path shape is
     supported, other expressions are diagnosed at elaboration. */
  | K_input clocking_skew_opt IDENTIFIER '=' expression ';'
      {
	    pform_add_clocking_signal(@3, lex_strings.make($3),
				      NetNet::PINPUT, $2, 0, $5);
	    delete $2;
	    delete[] $3;
      }
  | K_output clocking_skew_opt IDENTIFIER '=' expression ';'
      {
	    pform_add_clocking_signal(@3, lex_strings.make($3),
				      NetNet::POUTPUT, 0, $2, $5);
	    delete $2;
	    delete[] $3;
      }
  /* default_skew items: set the block's default skews (14.4.2). */
  | K_default K_input clocking_skew ';'
      { pform_set_clocking_default_skews(@2, $3, 0);
	delete $3;
      }
  | K_default K_output clocking_skew ';'
      { pform_set_clocking_default_skews(@2, 0, $3);
	delete $3;
      }
  | K_default K_input clocking_skew K_output clocking_skew ';'
      { pform_set_clocking_default_skews(@2, $3, $5);
	delete $3;
	delete $5;
      }
  /* IEEE 1800-2017/2023 14.3 and A.6.11: assertion_item_declaration
     is also a clocking_item. The declaration handler associates its SVA
     scope and implicit leading clock with this block. */
  | attribute_list_opt
      { pform_set_clocking_assertion_item(true); }
    clocking_assertion_item
      { pform_set_clocking_assertion_item(false);
	pform_discard_call_attributes($1);
      }
  ;

clocking_assertion_item
  : property_declaration
  | sequence_declaration
  | let_declaration
  ;

  /* IEEE 1800-2017 A.6.11:
     clocking_skew ::= edge_identifier [delay_control] | delay_control */
clocking_skew
  : '#' delay_value_simple
      { $$ = new pform_clocking_skew_t;
	$$->delay = $2;
      }
  | '#' '(' delay_value ')'
      { $$ = new pform_clocking_skew_t;
	$$->delay = $3;
      }
  | '#' K_1step
      { $$ = new pform_clocking_skew_t;
	$$->one_step = true;
      }
  | K_posedge clocking_skew_delay_opt
      { $$ = $2 ? $2 : new pform_clocking_skew_t;
	$$->edge = 'p';
      }
  | K_negedge clocking_skew_delay_opt
      { $$ = $2 ? $2 : new pform_clocking_skew_t;
	$$->edge = 'n';
      }
  | K_edge clocking_skew_delay_opt
      { $$ = $2 ? $2 : new pform_clocking_skew_t;
	$$->edge = 'e';
      }
  ;

clocking_skew_delay_opt
  : '#' delay_value_simple
      { $$ = new pform_clocking_skew_t;
	$$->delay = $2;
      }
  | '#' '(' delay_value ')'
      { $$ = new pform_clocking_skew_t;
	$$->delay = $3;
      }
  | '#' K_1step
      { $$ = new pform_clocking_skew_t;
	$$->one_step = true;
      }
  |
      { $$ = 0; }
  ;

clocking_skew_opt
  : clocking_skew { $$ = $1; }
  |               { $$ = 0; }
  ;

clocking_items
  : clocking_items clocking_item
  | clocking_item
  ;

clocking_items_opt
  : clocking_items
  |
  ;

non_integer_type /* IEEE1800-2005: A.2.2.1 */
  : K_real { $$ = real_type_t::REAL; }
  | K_realtime { $$ = real_type_t::REAL; }
  | K_shortreal { $$ = real_type_t::SHORTREAL; }
  ;

number
  : BASED_NUMBER
      { $$ = $1; based_size = 0;}
  | DEC_NUMBER
      { $$ = $1; based_size = 0;}
  | DEC_NUMBER BASED_NUMBER
      { $$ = pform_verinum_with_size($1,$2, @2.text, @2.first_line);
	based_size = 0; }
  | UNBASED_NUMBER
      { $$ = $1; based_size = 0;}
  | DEC_NUMBER UNBASED_NUMBER
      { yyerror(@1, "error: Unbased SystemVerilog literal cannot have a size.");
	$$ = $1; based_size = 0;}
  ;

open_range_list /* IEEE1800-2005 A.2.11 */
  : open_range_list ',' value_range
  | value_range
  ;

package_declaration /* IEEE1800-2005 A.1.2 */
  : K_package lifetime_opt IDENTIFIER ';'
      { pform_start_package_declaration(@1, $3, $2); }
    timeunits_declaration_opt
      { pform_set_scope_timescale(@1); }
    package_item_list_opt
    K_endpackage
      { pform_end_package_declaration(@1); }
    label_opt
      { check_end_label(@11, "package", $3, $11);
	delete[]$3;
      }
  /* A second declaration of an already-declared package name reaches the
     parser as PACKAGE_IDENTIFIER. Parse it normally so that
     pform_end_package_declaration reports the duplicate (IEEE 1800-2017
     3.13) instead of a bare syntax error. */
  | K_package lifetime_opt PACKAGE_IDENTIFIER ';'
      { pform_start_package_declaration(@1, $3->pscope_name().str(), $2); }
    timeunits_declaration_opt
      { pform_set_scope_timescale(@1); }
    package_item_list_opt
    K_endpackage
      { pform_end_package_declaration(@1); }
    label_opt
      { check_end_label(@11, "package", $3->pscope_name().str(), $11); }
  ;

module_package_import_list_opt
  :
  | package_import_list
  ;

package_import_list
  : package_import_declaration
  | package_import_list package_import_declaration
  ;

package_import_declaration /* IEEE1800-2005 A.2.1.3 */
  : K_import package_import_item_list ';'
      { }
  ;

/* IEEE1800 DPI declarations (35.4, A.2.6). Imported functions and
 * tasks get real linkage: the code generator synthesizes a marshaling
 * body that dispatches to the named C symbol. The optional
 * c_identifier alias form binds a C name different from the SV name.
 * Exports are diagnosed as unsupported (loud sorry), never silently
 * dropped. */
dpi_function_import_property_opt
  :                     { $$ = 0; }
  | K_context           { $$ = 2; }
  | K_pure              { $$ = 1; }
  | K_context K_pure    { $$ = 3; }
  | K_pure K_context    { $$ = 3; }
  ;

dpi_import_export_declaration
  : K_import STRING dpi_function_import_property_opt K_function
    data_type_or_void function_identifier
      { assert(current_function == 0);
	pform_check_deprecated_dpi_spec_(@1, $2);
	current_function = pform_push_function_scope(@4, $6, LexicalScope::INHERITED);
	current_function->set_dpi_import($6, $3 & 1, $3 & 2,
	                                 strcmp($2, "DPI") == 0);
      }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($8);
	current_function->set_return($5);
	pform_check_dpi_import_c_identifier_(@6, $6);
	pform_check_dpi_linkage_version_(@1, $6, $2);
	pform_check_pure_dpi_function_(@4, $3 & 1, $5, $8);
	pform_pop_scope();
	current_function = 0;
	if ($2) delete[] $2;
	delete[] $6;
      }
  | K_import STRING dpi_function_import_property_opt IDENTIFIER '=' K_function
    data_type_or_void function_identifier
      { assert(current_function == 0);
	pform_check_deprecated_dpi_spec_(@1, $2);
	current_function = pform_push_function_scope(@6, $8, LexicalScope::INHERITED);
	current_function->set_dpi_import($4, $3 & 1, $3 & 2,
	                                 strcmp($2, "DPI") == 0);
      }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($10);
	current_function->set_return($7);
	pform_check_dpi_import_c_identifier_(@4, $4);
	pform_check_dpi_linkage_version_(@1, $4, $2);
	pform_check_pure_dpi_function_(@6, $3 & 1, $7, $10);
	pform_pop_scope();
	current_function = 0;
	if ($2) delete[] $2;
	delete[] $4;
	delete[] $8;
      }
  | K_import STRING dpi_function_import_property_opt K_task IDENTIFIER
      { assert(current_task == 0);
	pform_check_deprecated_dpi_spec_(@1, $2);
	if ($3 & 1) yyerror(@4, "error: A DPI import task cannot be declared "
			    "pure (IEEE1800-2017 35.4).");
	current_task = pform_push_task_scope(@4, $5, LexicalScope::INHERITED);
	current_task->set_dpi_import($5, false, $3 & 2,
	                             strcmp($2, "DPI") == 0);
      }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($7);
	pform_check_dpi_import_c_identifier_(@5, $5);
	pform_check_dpi_linkage_version_(@1, $5, $2);
	pform_pop_scope();
	current_task = 0;
	if ($2) delete[] $2;
	delete[] $5;
      }
  | K_import STRING dpi_function_import_property_opt IDENTIFIER '=' K_task IDENTIFIER
      { assert(current_task == 0);
	pform_check_deprecated_dpi_spec_(@1, $2);
	if ($3 & 1) yyerror(@6, "error: A DPI import task cannot be declared "
			    "pure (IEEE1800-2017 35.4).");
	current_task = pform_push_task_scope(@6, $7, LexicalScope::INHERITED);
	current_task->set_dpi_import($4, false, $3 & 2,
	                             strcmp($2, "DPI") == 0);
      }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($9);
	pform_check_dpi_import_c_identifier_(@4, $4);
	pform_check_dpi_linkage_version_(@1, $4, $2);
	pform_pop_scope();
	current_task = 0;
	if ($2) delete[] $2;
	delete[] $4;
	delete[] $7;
      }
  | K_export STRING K_function function_identifier ';'
      { pform_check_dpi_linkage_version_(@1, $4, $2);
	pform_set_dpi_export(@1, $4, $4, false, strcmp($2, "DPI") == 0);
	if ($2) delete[] $2;
	delete[] $4;
      }
  | K_export STRING IDENTIFIER '=' K_function function_identifier ';'
      { pform_check_dpi_linkage_version_(@1, $3, $2);
	pform_set_dpi_export(@1, $3, $6, false, strcmp($2, "DPI") == 0);
	if ($2) delete[] $2;
	delete[] $3;
	delete[] $6;
      }
  | K_export STRING K_task IDENTIFIER ';'
      { pform_check_dpi_linkage_version_(@1, $4, $2);
	pform_set_dpi_export(@1, $4, $4, true, strcmp($2, "DPI") == 0);
	if ($2) delete[] $2;
	delete[] $4;
      }
  | K_export STRING IDENTIFIER '=' K_task IDENTIFIER ';'
      { pform_check_dpi_linkage_version_(@1, $3, $2);
	pform_set_dpi_export(@1, $3, $6, true, strcmp($2, "DPI") == 0);
	if ($2) delete[] $2;
	delete[] $3;
	delete[] $6;
      }
  ;

package_import_item
  : package_scope IDENTIFIER
      { lex_in_package_scope(0);
	pform_package_import(@1, $1, $2);
	delete[]$2;
      }
  | package_scope TYPE_IDENTIFIER
      { lex_in_package_scope(0);
	pform_package_import(@1, $1, $2.text);
	delete[]$2.text;
      }
  | package_scope NETTYPE_IDENTIFIER
      { lex_in_package_scope(0);
	pform_package_import(@1, $1, $2.text);
	delete[]$2.text;
      }
  | package_scope '*'
      { lex_in_package_scope(0);
        pform_package_import(@1, $1, 0);
      }
  /* A name that is not a known package. The lexer only produces
     PACKAGE_IDENTIFIER for a package it has already seen, so an import
     of one that was never compiled does not match package_scope above
     and used to die as a bare `syntax error'. At module scope that came
     out as "Invalid module item", inside a subroutine as "Syntax error
     defining function" -- blaming the enclosing construct rather than
     the import -- and at package scope it was FATAL ("I give up"),
     taking every later diagnostic with it.

     That is the single most misleading diagnostic in a large build: one
     missing file in a compile list is reported as broken syntax
     somewhere else entirely. Say what is actually wrong. */
  | IDENTIFIER K_SCOPE_RES '*'
      { cerr << @1 << ": error: Unknown package `" << $1
	     << "' in import. Is its source in the compile list?" << endl;
	error_count += 1;
	delete[]$1;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER
      { cerr << @1 << ": error: Unknown package `" << $1
	     << "' in import of `" << $1 << "::" << $3 << "'. "
	     << "Is its source in the compile list?" << endl;
	error_count += 1;
	delete[]$1;
	delete[]$3;
      }
  ;

package_import_item_list
  : package_import_item_list',' package_import_item
  | package_import_item
  ;

package_export_declaration /* IEEE1800-2017 A.2.1.3 */
  : K_export package_export_item_list ';'
  | K_export '*' K_SCOPE_RES '*' ';' { pform_package_export(@$, nullptr, nullptr); }
  ;

package_export_item
  : PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_package_export(@2, $1, $3);
	delete[] $3;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { pform_package_export(@2, $1, $3.text);
	delete[] $3.text;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES NETTYPE_IDENTIFIER
      { pform_package_export(@2, $1, $3.text);
	delete[] $3.text;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES '*'
      { pform_package_export(@2, $1, nullptr);
      }
  ;

package_export_item_list
  : package_export_item_list ',' package_export_item
  | package_export_item
  ;

package_item /* IEEE1800-2005 A.1.10 */
  : timeunits_declaration
  /* IEEE 1800-2017/2023 17.2 permits checker declarations in packages. */
  | checker_declaration
  /* Named properties and sequences are assertion declarations in package
     and $unit scope too (IEEE 1800-2017/2023 16.8, 16.12). */
  | property_declaration
  | sequence_declaration
  | let_declaration
  | parameter_declaration
  | type_declaration
  | package_function_declaration
  | package_task_declaration
  | data_declaration
  /* Package nets cannot have declaration assignments (26.2). */
  | attribute_list_opt net_type data_type_or_implicit delay3_opt net_variable_list ';'
      { data_type_t*data_type = $3;
        pform_check_net_data_type(@2, $2, $3);
        if (!data_type) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
        }
        pform_set_net_delay(@2, $4, $5);
        pform_set_data_type(@2, data_type, $5, $2, $1);
        delete $1;
      }
  | attribute_list_opt net_type drive_strength data_type_or_implicit delay3_opt net_variable_list ';'
      { data_type_t*data_type = $4;
        pform_check_net_data_type(@2, $2, $4);
        if (!data_type) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
        }
        pform_set_net_delay(@2, $5, $6);
        pform_set_data_type(@2, data_type, $6, $2, $1);
        delete $1;
      }
  | attribute_list_opt net_type charge_strength data_type_or_implicit delay3_opt net_variable_list ';'
      { data_type_t*data_type = $4;
        pform_check_net_data_type(@2, $2, $4);
        if ($2 != NetNet::TRIREG) {
	      yyerror(@3, "error: A charge strength shall only be used with "
		      "a trireg net (IEEE 1800-2023 6.3.2.1).");
	      pform_set_charge_strength(IVL_DR_MEDIUM);
	}
        if (!data_type) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
        }
        pform_set_net_delay(@2, $5, $6);
        pform_set_data_type(@2, data_type, $6, $2, $1);
        delete $1;
      }
  | attribute_list_opt NETTYPE_IDENTIFIER delay1_opt net_variable_list ';'
      { pform_requires_sv(@2, "User-defined net declaration");
        pform_set_nettype_referenced(@2, $2.type);
        pform_set_nettype_wires(@2, $2.type, $4, $1);
        if ($3) {
	      yyerror(@3, "sorry: User-defined net delays are not supported.");
	      delete $3;
        }
        delete[] $2.text;
      }
  | class_declaration
  | package_import_export_declaration
  | package_constraint_declaration
  | package_covergroup_declaration
  /* M5-4: a bare package-/`$unit`-scope virtual-interface variable
     (`virtual bus_if v;`). As at module scope (see module_item), the
     generic route (data_declaration -> data_type -> K_virtual
     TYPE_IDENTIFIER) is unreachable here â€” after K_virtual the parser
     state only expects K_class (class_declaration). These dedicated
     alternatives give that state the TYPE_IDENTIFIER/IDENTIFIER shifts. */
  | K_virtual virtual_interface_type list_of_variable_decl_assignments ';'
      { FILE_NAME($2, @1);
	pform_make_var(@1, $3, $2, nullptr, false);
      }
  ;

/* Package-scope covergroup (IEEE 1800-2017 Â§19.3).
   Use a factored non-terminal for the (port_list) prefix to avoid duplicate MRAs
   which cause LALR reduce/reduce conflicts. */
package_cg_port_prefix
  : K_covergroup IDENTIFIER
      { /* The real covergroup class is registered by
           pform_standalone_covergroup when the declaration completes
           (before any use of the type). A stub class registered here
           would DUPLICATE that registration â€” the stub's empty
           netclass shadowed the real one and every instance silently
           collected no coverage. */
        /* Unbound scope for the constructor port list */
        current_function = pform_push_function_scope_unbound(@2, $2, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt
      { if ($4) current_function->set_ports($4);
	cov_capture_ctor_ports_(@1, $4, pending_cg_ctor_names_,
				pending_cg_ctor_types_,
				pending_cg_ctor_is_ref_,
				pending_cg_ctor_defaults_);
        $$ = $2; /* pass name up for deletion */ }
  ;

package_covergroup_declaration
  : K_covergroup IDENTIFIER ';' covergroup_item_list_opt K_endgroup
      { /* M11-1: real package-scope covergroup type (19.3). */
        pform_standalone_covergroup(@1, $2, $4);
        delete[] $2; }
    label_opt { if ($7) delete[] $7; }
  | K_covergroup IDENTIFIER '@' '(' event_expression_list ')' ';' covergroup_item_list_opt K_endgroup
      { pform_standalone_covergroup(@1, $2, $8, $5);
        delete[] $2; }
    label_opt { if ($11) delete[] $11; }
  | K_covergroup IDENTIFIER '@' '@' '(' block_event_expression_list ')' ';' covergroup_item_list_opt K_endgroup
      { pform_standalone_covergroup(@1, $2, $9, $6);
        delete[] $2; }
    label_opt { if ($12) delete[] $12; }
  | package_cg_port_prefix ';' covergroup_item_list_opt K_endgroup
      {
        pform_pop_scope(); current_function = 0;
        pform_standalone_covergroup(@2, $1, $3, nullptr, nullptr, nullptr,
				    pending_cg_ctor_names_,
				    pending_cg_ctor_types_,
				    pending_cg_ctor_is_ref_,
				    pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
        delete[] $1; }
    label_opt { if ($6) delete[] $6; }
  | package_cg_port_prefix K_with K_function function_identifier
      { pform_pop_scope();
        current_function = pform_push_function_scope_unbound(@4, $4, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt ';' covergroup_item_list_opt K_endgroup
      { /* M11-4: real with-function-sample covergroup (19.8.1).
           Constructor formals from the prefix were parsed but are
           not modeled (same as the plain ctor-args form above). */
        if (strcmp($4, "sample") != 0)
              yyerror(@4, "error: The covergroup `with function` method must be named `sample` (IEEE 1800-2017 19.8.1).");
        std::vector<perm_string>*formals__ = 0;
        std::vector<PWire*>*ftypes__ = 0;
	std::vector<PExpr*>*fdefaults__ = 0;
        if ($6) {
              formals__ = new std::vector<perm_string>;
              ftypes__ = new std::vector<PWire*>;
	      fdefaults__ = new std::vector<PExpr*>;
              for (size_t idx__ = 0; idx__ < $6->size(); idx__ += 1)
                    if ((*$6)[idx__].port) {
                          formals__->push_back((*$6)[idx__].port->basename());
                          ftypes__->push_back((*$6)[idx__].port);
			  fdefaults__->push_back((*$6)[idx__].defe);
                    }
              current_function->set_ports($6);
        }
        pform_pop_scope(); current_function = 0;
        pform_standalone_covergroup(@2, $1, $8, nullptr, formals__, ftypes__,
				    pending_cg_ctor_names_,
				    pending_cg_ctor_types_,
				    pending_cg_ctor_is_ref_,
				    pending_cg_ctor_defaults_, fdefaults__);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
        delete[] $1; delete[] $4; }
    label_opt { if ($11) delete[] $11; }
  | package_cg_port_prefix ';' error K_endgroup label_opt
      { pform_pop_scope(); current_function = 0; yyerrok;
	delete pending_cg_ctor_names_;
	delete pending_cg_ctor_types_;
	delete pending_cg_ctor_is_ref_;
	delete pending_cg_ctor_defaults_;
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
        delete[] $1; if ($5) delete[] $5; }
  | package_cg_port_prefix K_with K_function function_identifier
      { pform_pop_scope();
        current_function = pform_push_function_scope_unbound(@4, $4, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt ';' error K_endgroup label_opt
      { pform_pop_scope(); current_function = 0; yyerrok;
	delete pending_cg_ctor_names_;
	delete pending_cg_ctor_types_;
	delete pending_cg_ctor_is_ref_;
	delete pending_cg_ctor_defaults_;
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
        delete[] $1; delete[] $4; if ($6) delete $6; if ($10) delete[] $10; }
  ;

/* Out-of-class constraint body: constraint ClassName::name { ... } */
package_constraint_declaration
  : K_static_opt K_constraint constraint_override_specifiers_opt
	TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      '{' constraint_block_item_list_opt '}'
      { if (!pform_reenter_class_scope(@4, $4.text))
	      yyerror(@4, "error: Unable to resolve class scope for %s.", $4.text);
	pform_class_constraint(@2, $1, $3, $6, $8, true);
	pform_leave_class_scope(@4);
	delete[] $4.text; delete[] $6;
      }
  | K_static_opt K_constraint constraint_override_specifiers_opt
	IDENTIFIER K_SCOPE_RES IDENTIFIER
      '{' constraint_block_item_list_opt '}'
      { if (!pform_reenter_class_scope(@4, $4))
	      yyerror(@4, "error: Unable to resolve class scope for %s.", $4);
	pform_class_constraint(@2, $1, $3, $6, $8, true);
	pform_leave_class_scope(@4);
	delete[] $4; delete[] $6;
      }
  | K_static_opt K_constraint constraint_override_specifiers_opt
	TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER '{' error '}'
      { yyerror(@8, "error: Errors in the constraint block item list.");
	delete[] $4.text; delete[] $6;
      }
  | K_static_opt K_constraint constraint_override_specifiers_opt
	IDENTIFIER K_SCOPE_RES IDENTIFIER '{' error '}'
      { yyerror(@8, "error: Errors in the constraint block item list.");
	delete[] $4; delete[] $6;
      }
  ;

package_import_export_declaration
  : package_import_declaration
  | package_export_declaration
  | dpi_import_export_declaration
  ;

/* Package scope can contain out-of-class method implementations
   (function foo_class::bar(...); ... endfunction). Ordinary and scoped
   declarations are separated below so module scope can share only the
   latter productions without destabilizing class-item parsing. */
package_function_declaration
  : function_declaration
  | scoped_function_declaration
  ;

/* Out-of-class method bodies are legal in every enclosing declaration scope,
   including module scope. Keep the scoped-only productions factored out so
   module_item can reuse them without duplicating ordinary function parsing. */
scoped_function_declaration
  : K_function lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES K_new
      { assert(current_function == 0);
	if (!pform_reenter_class_scope(@3, $3.text))
	      yyerror(@3, "error: Unable to resolve class scope for %s.", $3.text);
	current_function = pform_push_function_scope_unbound(@1, "new", $2);
      }
    '(' tf_port_list_opt ')' ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endfunction
      { current_function->set_ports($8);
	/* A failed class-scope lookup already emitted the required error. Do
	 * not turn that source error into an internal assertion here. */
	if (pform_in_class())
	      pform_set_constructor_return(current_function);
	pform_set_this_class(@3, current_function);
	current_function_set_statement($12 ? @12 : @3, $12);
	pform_bind_extern_func(current_function);
	pform_pop_scope();
	current_function = 0;
	pform_leave_class_scope(@3);
      }
    label_opt
      { delete[] $3.text; }
  | K_function lifetime_opt IDENTIFIER K_SCOPE_RES K_new
      { assert(current_function == 0);
	if (!pform_reenter_class_scope(@3, $3))
	      yyerror(@3, "error: Unable to resolve class scope for %s.", $3);
	current_function = pform_push_function_scope_unbound(@1, "new", $2);
      }
    '(' tf_port_list_opt ')' ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endfunction
      { current_function->set_ports($8);
	if (pform_in_class())
	      pform_set_constructor_return(current_function);
	pform_set_this_class(@3, current_function);
	current_function_set_statement($12 ? @12 : @3, $12);
	pform_bind_extern_func(current_function);
	pform_pop_scope();
	current_function = 0;
	pform_leave_class_scope(@3);
      }
    label_opt
      { delete[] $3; }
  | scoped_function_header '(' tf_port_list_opt ')' ';'
    block_item_decls_opt statement_or_null_list_opt K_endfunction
      { current_function->set_ports($3);
	pform_set_this_class(@1, current_function);
	current_function_set_statement($7 ? @7 : @1, $7);
	pform_bind_extern_func(current_function);
	pform_pop_scope();
	current_function = 0;
	pform_leave_class_scope(@1);
      }
    label_opt
  | scoped_function_header ';'
    block_item_decls_opt statement_or_null_list_opt K_endfunction
      { current_function->set_ports(new std::vector<pform_tf_port_t>);
	pform_set_this_class(@1, current_function);
	current_function_set_statement($4 ? @4 : @1, $4);
	pform_bind_extern_func(current_function);
	pform_pop_scope();
	current_function = 0;
	pform_leave_class_scope(@1);
      }
    label_opt
  | scoped_function_header error K_endfunction
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	pform_leave_class_scope(@1);
	yyerror(@1, "error: Syntax error defining scoped function.");
	yyerrok;
      }
    label_opt
  | K_function lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES K_new error K_endfunction
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	pform_leave_class_scope(@3);
	yyerror(@1, "error: Syntax error defining scoped constructor.");
	yyerrok;
      }
    label_opt
      { delete[] $3.text; }
  | K_function lifetime_opt IDENTIFIER K_SCOPE_RES K_new error K_endfunction
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	pform_leave_class_scope(@3);
	yyerror(@1, "error: Syntax error defining scoped constructor.");
	yyerrok;
      }
    label_opt
      { delete[] $3; }
  | K_function lifetime_opt data_type_or_implicit_or_void TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER error K_endfunction
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	pform_leave_class_scope(@4);
	yyerror(@1, "error: Syntax error defining scoped function.");
	yyerrok;
      }
    label_opt
      { delete[] $4.text;
	delete[] $6;
      }
  | K_function lifetime_opt data_type_or_implicit_or_void IDENTIFIER K_SCOPE_RES IDENTIFIER error K_endfunction
      { if (current_function) {
	      pform_pop_scope();
	      current_function = 0;
	}
	pform_leave_class_scope(@4);
	yyerror(@1, "error: Syntax error defining scoped function.");
	yyerrok;
      }
    label_opt
      { delete[] $4;
	delete[] $6;
      }
scoped_function_header
  : K_function lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { assert(current_function == 0);
	if (!pform_reenter_class_scope(@3, $3.text))
	      yyerror(@3, "error: Unable to resolve class scope for %s.", $3.text);
	current_function = pform_push_function_scope_unbound(@1, $5, $2);
	@$ = @5;
	delete[] $3.text; delete[] $5;
      }
  | K_function lifetime_opt IDENTIFIER K_SCOPE_RES IDENTIFIER
      { assert(current_function == 0);
	if (!pform_reenter_class_scope(@3, $3))
	      yyerror(@3, "error: Unable to resolve class scope for %s.", $3);
	current_function = pform_push_function_scope_unbound(@1, $5, $2);
	@$ = @5;
	delete[] $3; delete[] $5;
      }
  | K_function lifetime_opt data_type_or_implicit_or_void TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { assert(current_function == 0);
	if (!pform_reenter_class_scope(@4, $4.text))
	      yyerror(@4, "error: Unable to resolve class scope for %s.", $4.text);
	current_function = pform_push_function_scope_unbound(@1, $6, $2);
	current_function->set_return($3);
	@$ = @6;
	delete[] $4.text; delete[] $6;
      }
  | K_function lifetime_opt data_type_or_implicit_or_void IDENTIFIER K_SCOPE_RES IDENTIFIER
      { assert(current_function == 0);
	if (!pform_reenter_class_scope(@4, $4))
	      yyerror(@4, "error: Unable to resolve class scope for %s.", $4);
	current_function = pform_push_function_scope_unbound(@1, $6, $2);
	current_function->set_return($3);
	@$ = @6;
	delete[] $4; delete[] $6;
      }
  ;

package_task_declaration
  : task_declaration
  | scoped_task_declaration
  ;

scoped_task_declaration
  : K_task lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { assert(current_task == 0);
	if (!pform_reenter_class_scope(@3, $3.text))
	      yyerror(@3, "error: Unable to resolve class scope for %s.", $3.text);
	current_task = pform_push_task_scope_unbound(@1, $5, $2);
      }
    '(' tf_port_list_opt ')' ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endtask
      { current_task->set_ports($8);
	pform_set_this_class(@5, current_task);
	current_task_set_statement(@5, $12);
	pform_bind_extern_task(current_task);
	pform_pop_scope();
	current_task = 0;
	pform_leave_class_scope(@3);
	if ($12) delete $12;
      }
    label_opt
      { delete[] $3.text;
	delete[] $5;
      }
  | K_task lifetime_opt IDENTIFIER K_SCOPE_RES IDENTIFIER
      { assert(current_task == 0);
	if (!pform_reenter_class_scope(@3, $3))
	      yyerror(@3, "error: Unable to resolve class scope for %s.", $3);
	current_task = pform_push_task_scope_unbound(@1, $5, $2);
      }
    '(' tf_port_list_opt ')' ';'
    block_item_decls_opt
    statement_or_null_list_opt
    K_endtask
      { current_task->set_ports($8);
	pform_set_this_class(@5, current_task);
	current_task_set_statement(@5, $12);
	pform_bind_extern_task(current_task);
	pform_pop_scope();
	current_task = 0;
	pform_leave_class_scope(@3);
	if ($12) delete $12;
      }
    label_opt
      { delete[] $3;
	delete[] $5;
      }
  | K_task lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER error K_endtask
      { if (current_task) {
	      pform_pop_scope();
	      current_task = 0;
	}
	pform_leave_class_scope(@3);
	yyerror(@1, "error: Syntax error defining scoped task.");
	yyerrok;
      }
    label_opt
      { delete[] $3.text;
	delete[] $5;
      }
  | K_task lifetime_opt IDENTIFIER K_SCOPE_RES IDENTIFIER error K_endtask
      { if (current_task) {
	      pform_pop_scope();
	      current_task = 0;
	}
	pform_leave_class_scope(@3);
	yyerror(@1, "error: Syntax error defining scoped task.");
	yyerrok;
      }
    label_opt
      { delete[] $3;
	delete[] $5;
      }
  ;

package_item_list
  : package_item_list package_item
  | package_item
  | package_item_list ';'
  | ';'
  | package_item_list nettype_declaration
  | nettype_declaration
  | package_item_list anonymous_program
  | anonymous_program
  ;

  /* IEEE 1800-2017/2023 24.6, A.1.11: an anonymous program declares
     programwide items in the enclosing package or compilation unit
     without opening a scope. The compilation-unit form is in the module
     rule, where `program' is already shifted as a module_start. */
anonymous_program
  : K_program ';'
      { pform_set_anonymous_program(true); }
    anonymous_program_item_list_opt K_endprogram
      { pform_set_anonymous_program(false); }
  ;

anonymous_program_item_list_opt
  : anonymous_program_item_list_opt anonymous_program_item
  |
  ;

anonymous_program_item
  : package_task_declaration
  | package_function_declaration
  | class_declaration
  | package_covergroup_declaration
  | ';'
  ;

package_item_list_opt : package_item_list | ;

port_direction /* IEEE1800-2005 A.1.3 */
  : K_input  { $$ = NetNet::PINPUT; }
  | K_output { $$ = NetNet::POUTPUT; }
  | K_inout  { $$ = NetNet::PINOUT; }
  | K_ref
      { $$ = NetNet::PREF;

	if (!pform_requires_sv(@1, "Reference port (ref)")) {
	      $$ = NetNet::PINPUT;
	}
      }
  ;

  /* port_direction_opt is used in places where the port direction is
     optional. The default direction is selected by the context,
     which needs to notice the PIMPLICIT direction. */

port_direction_opt
  : port_direction { $$ = $1; }
  |                { $$ = NetNet::PIMPLICIT; }
  ;

/* Preserve ref qualifiers separately from direction for edition gating and
   elaboration. */
tf_port_direction
  : port_direction
      { $$.direction = $1; $$.is_const = false; $$.is_ref_static = false; }
  | tf_port_ref_direction { $$ = $1; }
  ;

tf_port_ref_direction
  : K_const K_ref
      { $$.direction = NetNet::PREF; $$.is_const = true; $$.is_ref_static = false;
	if (!pform_requires_sv(@2, "Reference port (ref)")) {
	      $$.direction = NetNet::PINPUT;
	}
      }
  | K_ref K_const
	{ $$.direction = NetNet::PREF; $$.is_const = true; $$.is_ref_static = false;
	if (!pform_requires_sv(@1, "Reference port (ref)")) {
	      $$.direction = NetNet::PINPUT;
	}
      }
	| K_ref K_static
	  { $$.direction = NetNet::PREF; $$.is_const = false; $$.is_ref_static = true; }
	| K_const K_ref K_static
	  { $$.direction = NetNet::PREF; $$.is_const = true; $$.is_ref_static = true; }
	;

tf_port_direction_opt
  : tf_port_direction { $$ = $1; }
  | %empty
      { $$.direction = NetNet::PIMPLICIT; $$.is_const = false; $$.is_ref_static = false; }
  ;

procedural_assertion_statement /* IEEE1800-2012 A.6.10 */
  : block_identifier_opt concurrent_assertion_statement
      { /* IEEE 1800-2023 16.14.6: the statement queues a pending
	   instance where the procedure reaches it. */
	Statement*item = pform_sva_release_assertion(true);
	pform_sva_clear_assertion_label();
	pform_sva_pop_immediate_assertion_context();
	delete $2;
	bool queues = item != 0;
	if (!item) {
	      PBlock*empty = new PBlock(PBlock::BL_SEQ);
	      empty->concurrent_assertion_only();
	      item = empty;
	      FILE_NAME(item, @1);
	}
	if ($1) {
	      PBlock*scope = pform_push_block_scope(@1, $1, PBlock::BL_SEQ);
	      /* 16.14.6.4: `disable label' clears the pending instances
		 queued inside this scope, as for a deferred assertion. */
	      if (queues) scope->deferred_assertion_label_scope();
	      pform_pop_scope();
	      std::vector<Statement*> body(1, item);
	      scope->set_statement(body);
	      if (const PBlock*assertion = dynamic_cast<const PBlock*>(item))
		    if (assertion->is_concurrent_assertion_only())
			  scope->concurrent_assertion_only();
	      item = scope;
	}
	delete[] $1;
	$$ = item;
      }
  | block_identifier_opt simple_immediate_assertion_statement
      { pform_sva_clear_assertion_label();
	pform_sva_pop_immediate_assertion_context();
	Statement*item = $2;
	if (!item) {
	      item = new PBlock(PBlock::BL_SEQ);
	      FILE_NAME(item, @1);
	}
	if ($1) {
	      PBlock*scope = pform_push_block_scope(@1, $1, PBlock::BL_SEQ);
	      pform_pop_scope();
	      std::vector<Statement*> body(1, item);
	      scope->set_statement(body);
	      item = scope;
	}
	delete[] $1;
	$$ = item;
      }
  | block_identifier_opt deferred_immediate_assertion_statement
      { pform_sva_clear_assertion_label();
	pform_sva_pop_immediate_assertion_context();
	Statement*item = $2;
	if (!item) {
	      item = new PBlock(PBlock::BL_SEQ);
	      FILE_NAME(item, @1);
	}
	if ($1 && item) {
	      PBlock*scope = pform_push_block_scope(@1, $1, PBlock::BL_SEQ);
	      scope->deferred_assertion_label_scope();
	      pform_pop_scope();
	      std::vector<Statement*> body(1, item);
	      scope->set_statement(body);
	      item = scope;
	}
	delete[] $1;
	$$ = item;
      }
  /* IEEE 1800-2017 16.17: the `expect' statement blocks the process on a
     single property attempt, then runs the pass or the else action. */
  | K_expect '(' property_spec ')' statement_or_null %prec less_than_K_else
      { if (gn_supported_assertions_flag)
	      $$ = pform_make_expect(@1, @5, $3, $5, nullptr);
	else { pform_sva_destroy_property($3); delete $5; $$ = 0; }
      }
  | K_expect '(' property_spec ')' statement_or_null K_else statement_or_null
      { if (gn_supported_assertions_flag)
	      $$ = pform_make_expect(@1, @7, $3, $5, $7);
	else { pform_sva_destroy_property($3); delete $5; delete $7; $$ = 0; }
      }
  /* IEEE 1800-2017 A.6.10 action_block also permits an omitted pass
     statement followed directly by `else'.  Concurrent assertions already
     carried this alternative; `expect' accidentally did not, so the legal
       expect (property_spec) else fail_action;
     spelling desynchronized the procedural-statement parser. */
  | K_expect '(' property_spec ')' K_else statement_or_null
      { if (gn_supported_assertions_flag)
	      $$ = pform_make_expect(@1, @6, $3, nullptr, $6);
	else { pform_sva_destroy_property($3); delete $6; $$ = 0; }
      }
  ;

  /* Property formals retain their type and optional default actual. */
sva_property_formal_declaration
  : '(' sva_property_formal_list ')' ';'
      { pform_sva_begin_local_declarations();
	pform_sva_clear_decl_formals();
	for (const sva_property_formal_t&formal : *$2) {
	  pform_sva_note_decl_formal(formal.name.str());
	  if (formal.local_formal) pform_sva_add_local_formal(formal.name.str());
	}
	$$ = $2; }
  ;

sva_property_formal_list
  : sva_property_formal_list ',' IDENTIFIER sva_property_initializer_opt
      { sva_property_formal_t formal;
	formal.name = lex_strings.make($3);
	if (!$1->empty()) {
	      formal.formal_type = $1->back().formal_type;
	      formal.type = $1->back().type;
	      formal.local_formal = $1->back().local_formal;
	      formal.local_input = $1->back().local_input;
	      formal.local_bad_direction = $1->back().local_bad_direction;
	}
	formal.default_expr = $4;
	$1->push_back(formal); delete[]$3; $$ = $1; }
  | sva_property_formal_list ',' data_type IDENTIFIER sva_property_initializer_opt
      { sva_property_formal_t formal;
	formal.name = lex_strings.make($4); formal.type = $3;
	formal.formal_type = sva_property_formal_t::DATA_TYPE;
	formal.default_expr = $5;
	$1->push_back(formal); delete[]$4; $$ = $1; }
  | IDENTIFIER sva_property_initializer_opt
      { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	sva_property_formal_t formal;
	formal.name = lex_strings.make($1); formal.default_expr = $2;
	l->push_back(formal); delete[]$1; $$ = l; }
  | data_type IDENTIFIER sva_property_initializer_opt
      { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	sva_property_formal_t formal;
	formal.name = lex_strings.make($2); formal.type = $1;
	formal.formal_type = sva_property_formal_t::DATA_TYPE;
	formal.default_expr = $3;
	l->push_back(formal); delete[]$2; $$ = l; }
	| sva_property_formal_list ',' K_local K_input data_type IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($6);
	      formal.type = $5;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_input = true;
	      formal.default_expr = $7;
	      $1->push_back(formal); delete[]$6; $$ = $1; }
	| K_local K_input data_type IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.type = $3;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_input = true;
	      formal.default_expr = $5;
	      l->push_back(formal); delete[]$4; $$ = l; }
	| sva_property_formal_list ',' K_local data_type IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($5);
	      formal.type = $4;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_input = true;
	      formal.default_expr = $6;
	      $1->push_back(formal); delete[]$5; $$ = $1; }
	| K_local data_type IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($3);
	      formal.type = $2;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_input = true;
	      formal.default_expr = $4;
	      l->push_back(formal); delete[]$3; $$ = l; }
	| sva_property_formal_list ',' K_local K_inout data_type IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($6);
	      formal.type = $5;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_bad_direction = true;
	      formal.default_expr = $7;
	      $1->push_back(formal); delete[]$6; $$ = $1; }
	| K_local K_inout data_type IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.type = $3;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_bad_direction = true;
	      formal.default_expr = $5;
	      l->push_back(formal); delete[]$4; $$ = l; }
	| sva_property_formal_list ',' K_local K_output data_type IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($6);
	      formal.type = $5;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_bad_direction = true;
	      formal.default_expr = $7;
	      $1->push_back(formal); delete[]$6; $$ = $1; }
	| K_local K_output data_type IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.type = $3;
	      formal.formal_type = sva_property_formal_t::DATA_TYPE;
	      formal.local_formal = true;
	      formal.local_bad_direction = true;
	      formal.default_expr = $5;
	      l->push_back(formal); delete[]$4; $$ = l; }
	| sva_property_formal_list ',' K_untyped IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.default_expr = $5;
	      $1->push_back(formal); delete[]$4; $$ = $1; }
	| K_untyped IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($2); formal.default_expr = $3;
	      l->push_back(formal); delete[]$2; $$ = l; }
	| sva_property_formal_list ',' K_property IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.formal_type = sva_property_formal_t::PROPERTY;
	      formal.default_expr = $5;
	      $1->push_back(formal); delete[]$4; $$ = $1; }
	| K_property IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($2);
	      formal.formal_type = sva_property_formal_t::PROPERTY;
	      formal.default_expr = $3;
	      l->push_back(formal); delete[]$2; $$ = l; }
	| sva_property_formal_list ',' K_sequence IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.formal_type = sva_property_formal_t::SEQUENCE;
	      formal.default_expr = $5;
	      $1->push_back(formal); delete[]$4; $$ = $1; }
	| K_sequence IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($2);
	      formal.formal_type = sva_property_formal_t::SEQUENCE;
	      formal.default_expr = $3;
	      l->push_back(formal); delete[]$2; $$ = l; }
	| sva_property_formal_list ',' K_event IDENTIFIER sva_property_initializer_opt
	    { sva_property_formal_t formal;
	      formal.name = lex_strings.make($4);
	      formal.formal_type = sva_property_formal_t::EVENT;
	      formal.default_expr = $5;
	      $1->push_back(formal); delete[]$4; $$ = $1; }
	| K_event IDENTIFIER sva_property_initializer_opt
	    { std::list<sva_property_formal_t>*l = new std::list<sva_property_formal_t>;
	      sva_property_formal_t formal;
	      formal.name = lex_strings.make($2);
	      formal.formal_type = sva_property_formal_t::EVENT;
	      formal.default_expr = $3;
	      l->push_back(formal); delete[]$2; $$ = l; }
  ;

/* Record the formal names before the body is parsed: a cycle delay that
   names one becomes constant only after substitution (16.8.1). */
sva_sequence_formals
  : sva_sequence_formal_list
      { pform_sva_begin_local_declarations();
	pform_sva_clear_decl_formals();
	for (const sva_sequence_formal_t&formal : *$1) {
	  pform_sva_note_decl_formal(formal.name.str());
	  pform_sva_add_local_formal(formal.name.str(), formal.local_input);
	}
	$$ = $1; }
  ;

/* Named sequence formals include IEEE 1800-2017 16.8.2 local input
   arguments. Preserve the existing untyped substitution formals. */
sva_sequence_formal_list
  /* IEEE 1800-2017/2023 16.8: "A type shall apply to all formal arguments
     whose identifiers both follow the type and precede the next type". */
  : sva_sequence_formal_list ',' IDENTIFIER sva_property_initializer_opt
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($3);
	if (!$1->empty()) {
	      formal.local_input = $1->back().local_input;
	      formal.type = $1->back().type;
	      formal.sequence_type = $1->back().sequence_type;
	      formal.event_type = $1->back().event_type;
	}
	formal.default_expr = $4;
	$1->push_back(formal);
	delete[]$3;
	$$ = $1; }
  | IDENTIFIER initializer_opt
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($1);
	formal.default_expr = $2;
	l->push_back(formal);
	delete[]$1;
	$$ = l; }
  | sva_sequence_formal_list ',' data_type IDENTIFIER initializer_opt
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($4);
	formal.type = $3;
	formal.default_expr = $5;
	$1->push_back(formal);
	delete[]$4;
	$$ = $1; }
  | data_type IDENTIFIER initializer_opt
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($2);
	formal.type = $1;
	formal.default_expr = $3;
	l->push_back(formal);
	delete[]$2;
	$$ = l; }
  | sva_sequence_formal_list ',' K_untyped IDENTIFIER initializer_opt
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($4);
	formal.default_expr = $5;
	$1->push_back(formal);
	delete[]$4;
	$$ = $1; }
  | K_untyped IDENTIFIER initializer_opt
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($2);
	formal.default_expr = $3;
	l->push_back(formal);
	delete[]$2;
	$$ = l; }
  | sva_sequence_formal_list ',' K_sequence IDENTIFIER sva_property_initializer_opt
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($4);
	formal.sequence_type = true;
	formal.default_expr = $5;
	$1->push_back(formal);
	delete[]$4;
	$$ = $1; }
  | K_sequence IDENTIFIER sva_property_initializer_opt
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($2);
	formal.sequence_type = true;
	formal.default_expr = $3;
	l->push_back(formal);
	delete[]$2;
	$$ = l; }
  /* IEEE 1800-2017/2023 16.8.1(b): an event formal may carry an event
     expression default (`= posedge clk'), so use the property-formal
     initializer that admits an event actual as well as an expression. */
  | sva_sequence_formal_list ',' K_event IDENTIFIER sva_property_initializer_opt
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($4);
	formal.event_type = true;
	formal.default_expr = $5;
	$1->push_back(formal);
	delete[]$4;
	$$ = $1; }
  | K_event IDENTIFIER sva_property_initializer_opt
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($2);
	formal.event_type = true;
	formal.default_expr = $3;
	l->push_back(formal);
	delete[]$2;
	$$ = l; }
  | sva_sequence_formal_list ',' K_local K_input data_type IDENTIFIER
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($6);
	formal.local_input = true;
	formal.type = $5;
	$1->push_back(formal);
	delete[]$6;
	$$ = $1; }
  | K_local K_input data_type IDENTIFIER
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($4);
	formal.local_input = true;
	formal.type = $3;
	l->push_back(formal);
	delete[]$4;
	$$ = l; }
  | sva_sequence_formal_list ',' K_local data_type IDENTIFIER
      { sva_sequence_formal_t formal;
	formal.name = lex_strings.make($5);
	formal.local_input = true;
	formal.type = $4;
	$1->push_back(formal);
	delete[]$5;
	$$ = $1; }
  | K_local data_type IDENTIFIER
      { std::list<sva_sequence_formal_t>*l =
	      new std::list<sva_sequence_formal_t>;
	sva_sequence_formal_t formal;
	formal.name = lex_strings.make($3);
	formal.local_input = true;
	formal.type = $2;
	l->push_back(formal);
	delete[]$3;
	$$ = l; }
  ;

  /* Comma-separated identifiers sharing one assertion-local declaration
     (e.g. `logic [5:0] a, b;`), distinct from sva_formal_list only in
     which call sites consume it. */
sva_local_ident_list
  : sva_local_ident_list ',' IDENTIFIER
      { sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($3);
	$1->push_back(item); delete[]$3; $$ = $1; }
  | sva_local_ident_list ',' IDENTIFIER '=' expression
      { sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($3);
	item.lv_rhs = $5;
	$1->push_back(item); delete[]$3; $$ = $1; }
  | IDENTIFIER '=' expression
      { std::vector<sva_match_item_t>*l = new std::vector<sva_match_item_t>;
	sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($1);
	item.lv_rhs = $3;
	l->push_back(item); delete[]$1; $$ = l; }
  | IDENTIFIER
      { std::vector<sva_match_item_t>*l = new std::vector<sva_match_item_t>;
	sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($1);
	l->push_back(item); delete[]$1; $$ = l; }
  ;

sva_int_local_declarations
  : K_int sva_local_ident_list ';'
      { pform_sva_begin_local_declarations();
	for (std::vector<sva_match_item_t>::iterator it = $2->begin();
	     it != $2->end(); ++it)
	      { pform_sva_declare_int_local(@1, it->lv_name.str(), it->lv_rhs);
		it->lv_rhs = nullptr; }
	sva_destroy_parser_match_items_($2); $$ = 0; }
  | K_sva_logic_local dimensions sva_local_ident_list ';'
      { pform_sva_begin_local_declarations();
	for (std::vector<sva_match_item_t>::iterator it = $3->begin();
	     it != $3->end(); ++it) {
	      std::vector<sva_match_item_t>::iterator next = it; ++next;
	      pform_sva_declare_logic_local(@1, it->lv_name.str(), $2,
					     next == $3->end(), it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($3);
	$$ = 0; }
  | K_sva_logic_local sva_local_ident_list ';'
      { pform_sva_begin_local_declarations();
	for (std::vector<sva_match_item_t>::iterator it = $2->begin();
	     it != $2->end(); ++it) {
	      pform_sva_declare_logic_local(@1, it->lv_name.str(), nullptr,
					     true, it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($2);
	$$ = 0; }
  | K_sva_bit_local dimensions sva_local_ident_list ';'
      { pform_sva_begin_local_declarations();
	for (std::vector<sva_match_item_t>::iterator it = $3->begin();
	     it != $3->end(); ++it) {
	      std::vector<sva_match_item_t>::iterator next = it; ++next;
	      pform_sva_declare_bit_local(@1, it->lv_name.str(), $2,
					   next == $3->end(), it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($3); $$ = 0; }
  | K_sva_bit_local sva_local_ident_list ';'
      { pform_sva_begin_local_declarations();
	for (std::vector<sva_match_item_t>::iterator it = $2->begin();
	     it != $2->end(); ++it) {
	      pform_sva_declare_bit_local(@1, it->lv_name.str(), nullptr,
					   true, it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($2); $$ = 0; }
  | sva_int_local_declarations K_int sva_local_ident_list ';'
      { for (std::vector<sva_match_item_t>::iterator it = $3->begin();
	     it != $3->end(); ++it) {
	      pform_sva_declare_int_local(@2, it->lv_name.str(), it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($3); $$ = 0; }
  | sva_int_local_declarations K_sva_logic_local dimensions sva_local_ident_list ';'
      { for (std::vector<sva_match_item_t>::iterator it = $4->begin();
	     it != $4->end(); ++it) {
	      std::vector<sva_match_item_t>::iterator next = it; ++next;
	      pform_sva_declare_logic_local(@2, it->lv_name.str(), $3,
					     next == $4->end(), it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($4); $$ = 0; }
  | sva_int_local_declarations K_sva_logic_local sva_local_ident_list ';'
      { for (std::vector<sva_match_item_t>::iterator it = $3->begin();
	     it != $3->end(); ++it) {
	      pform_sva_declare_logic_local(@2, it->lv_name.str(), nullptr,
					     true, it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($3); $$ = 0; }
  | sva_int_local_declarations K_sva_bit_local dimensions sva_local_ident_list ';'
      { for (std::vector<sva_match_item_t>::iterator it = $4->begin();
	     it != $4->end(); ++it) {
	      std::vector<sva_match_item_t>::iterator next = it; ++next;
	      pform_sva_declare_bit_local(@2, it->lv_name.str(), $3,
					   next == $4->end(), it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($4); $$ = 0; }
  | sva_int_local_declarations K_sva_bit_local sva_local_ident_list ';'
      { for (std::vector<sva_match_item_t>::iterator it = $3->begin();
	     it != $3->end(); ++it) {
	      pform_sva_declare_bit_local(@2, it->lv_name.str(), nullptr,
					   true, it->lv_rhs);
	      it->lv_rhs = nullptr;
	}
	sva_destroy_parser_match_items_($3); $$ = 0; }
  ;

  /* IEEE 1800-2017/2023 A.2.10: cycle_delay_range's constant_primary
     alternative includes a parenthesized expression, not just a bare
     literal/identifier -- e.g. `##(time_window+1)` where time_window is
     a property formal argument. delay_value_simple lacks this form (it
     also backs ordinary `#' delay and specify-path delay contexts,
     which this addition intentionally leaves untouched); this SVA-only
     wrapper adds it just for the `##' cycle-delay operator. The
     downstream consumers (pform_sva_single_delay, pform_sva_tree_concat)
     already accept an arbitrary PExpr* and fall back to a graceful
     diagnostic when it isn't a resolvable constant -- confirmed via the
     pre-existing `##tw' (bare formal, no parens) path, which already
     reached that same fallback. */
sva_cycle_delay_value
  : delay_value_simple
      { if (PEIdent*id = dynamic_cast<PEIdent*>($1))
	      pform_bind_clocking_let(@1, id);
	$$ = $1;
      }
  | '(' expression ')'
      { $$ = $2; }
  ;

/* IEEE 1800-2017 16.13.1: a multiclocked sequence has exactly ##0 or ##1
   at the clock-flow boundary. The same-clock prefix and suffix keep their
   ordinary fixed-delay chains; the boundary stays explicit in the property
   IR so lowering can distinguish possibly-overlapping from strictly-after. */
sva_multiclock_seq
  : sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value event_control sva_seq_expr sva_mc_tail_opt
      { sva_property_t*p = new sva_property_t;
	PENumber*num = dynamic_cast<PENumber*>($3);
	p->mc_prefix = $1;
	p->seq = $5;
	p->seq_clk_evt = $4;
	p->mc_boundary = num ? num->value().as_long() : -2;
	p->mc_more = $6;
	p->op_type = 0;
	delete $3;
	$$ = p; }
  /* IEEE 1800-2017/2023 16.13.2 and 16.13.3: parentheses are transparent
     around a multiclocked subsequence. `((x ##1 @(d) y))' is the same
     sequence with redundant grouping, so reuse the inner carrier and keep
     its clocks and delays. */
  | '(' sva_multiclock_seq ')'
      { $$ = $2; }
  ;

/* M9-7 residual: any further clock changes after the first boundary
   above, e.g. the ` ##1 @(c3) c' tail of
   `@(c1) a ##1 @(c2) b ##1 @(c3) c'. Empty (the common single-boundary
   case) leaves `mc_more' null, so a property with at most one
   clock-flow change parses and lowers exactly as before. */
sva_mc_tail_opt
  : /* empty */
      { $$ = nullptr; }
  | sva_mc_tail
      { $$ = $1; }
  ;

sva_mc_tail
  : K_CYCLE_DELAY sva_cycle_delay_value event_control sva_seq_expr sva_mc_tail_opt
      { std::vector<sva_mc_seg_t>*l = $5 ? $5 : new std::vector<sva_mc_seg_t>;
	sva_mc_seg_t seg;
	PENumber*num = dynamic_cast<PENumber*>($2);
	seg.boundary = num ? num->value().as_long() : -2;
	seg.clk_evt = $3;
	seg.chain = $4;
	delete $2;
	l->insert(l->begin(), seg);
	$$ = l; }
  ;

/* Port connections accept the property_actual_arg syntax of IEEE
   1800-2017/2023 Annex A.2.10: ordinary expressions and event expressions
   keep their original PExpr, while temporal actuals carry their property IR
   with the caller scope and syntax kind. Keep this rule before the SVA
   expression atom so ordinary value syntax stays on the expression path. */
property_actual_arg
  : expression
      { $$ = $1;
	for (auto it = queue_last_placeholders.begin();
	     it != queue_last_placeholders.end(); ++it) {
	  if (it->last != $1) continue;
	  queue_last_placeholders.erase(it);
	  pform_requires_sv(@1, "unbounded parameter value");
	  PEUnbounded*value = new PEUnbounded;
	  FILE_NAME(value, @1);
	  $$ = value;
	  break;
	}
      }
  | checker_event_actual
      { $$ = $1; }
  | event_control property_expr
      { sva_property_t*p = pform_sva_apply_property_context(@1, $2, $1, nullptr);
        $$ = pform_sva_property_actual_arg(@$, p); }
  | property_expr
      { $$ = pform_sva_property_actual_arg(@$, $1); }
  ;

checker_event_actual
  : checker_event_actual_list
      { $$ = $1 ? new PEEventList(std::move(*$1)) : new PEEventList;
        FILE_NAME($$, @1);
        delete $1; }
  ;

checker_event_actual_list
  : event_actual_list
      { $$ = $1; }
  | event_actual_atom
      { $$ = $1; }
  | sva_or_has_op
      { $$ = pform_sva_take_actual_events(@1, $1); }
  | '(' checker_event_actual_list ')'
      { $$ = $2; }
  | checker_event_actual_list K_or event_actual_operand
      { $$ = pform_sva_join_actual_events($1, $3); }
  ;

/* An ungrouped implication or followed-by has lower precedence than
   iff and implies. Its left operand must still be a sequence. */
property_expr
  : sva_property_term %prec sva_property_low
  | sva_property_sequence_operator
  ;

sva_property_term
  : sva_property_sequence
  | sva_property_term_operator
  ;

sva_property_operator
  : sva_property_term_operator
  | sva_property_sequence_operator
  ;

sva_property_sequence
  : sva_seq_expr
      { sva_property_t*p = new sva_property_t;
	p->seq = $1; p->op_type = 0;
	$$ = p; }
  | sva_multiclock_seq
      { $$ = $1; }
  | sva_grouped_clocked_leaf
      { $$ = $1; }
  | '(' event_control sva_seq_expr sva_mc_tail ')'
      { sva_property_t*p = new sva_property_t;
        p->seq = $3;
        p->seq_clk_evt = $2;
        p->mc_more = $4;
        $$ = p; }
  /* A grouping pair around a complete composite sequence is transparent,
     including when that sequence continues through a cycle delay.  Keep the
     grouped prefix exact: a global `sva_seq_comb ## ...' alternative would
     overlap every ordinary linear sequence concatenation. */
  | sva_grouped_seq_concat
      { $$ = $1; }
  /* IEEE 1800-2017 16.9.6: `intersect' â€” both operands match over the
     same interval. For equal-length fixed operands this lowers to a
     per-cycle AND chain the linear engine handles directly. */
  /* IEEE 1800-2017/2023 16.9.1 Table 16-1: `within' is a sequence tier
     below `throughout' and above `intersect', left-associative. */
  | sva_seq_comb %prec sva_seq_comb_done
      { $$ = $1; }
  | sva_seq_prefix_comb
      { $$ = $1; }
  /* IEEE 1800-2017/2023 16.9.9: throughout is a right-associative
     sequence tier below ## and above intersect/and/or. */
  | sva_throughout_has_op %prec sva_seq_comb_done
      { $$ = $1; }
  | '(' sva_property_sequence ')'
      { $$ = $2; }
  ;

/* Property-only syntax can also appear as an actual or a formal default.
   Keep its kind here since a constructor can lower it to a plain chain. */
sva_property_sequence_operator
  /* IEEE 1800-2017/2023 16.13.3: a clocked subsequence keeps its internal
     clock flow within its parentheses. An enclosing implication resumes
     with the property clock after the group closes. */
  : '(' sva_multiclock_seq ')' K_PIPE_IMPL_OV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@4, 1, nullptr, nullptr, $2, $5); }
  | '(' sva_multiclock_seq ')' K_PIPE_IMPL_NOV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@4, 2, nullptr, nullptr, $2, $5); }
  | '(' sva_multiclock_seq ')' K_CYCLE_DELAY sva_cycle_delay_value
	sva_seq_expr K_PIPE_IMPL_OV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@7, 1, nullptr, nullptr, $2, $8, $5, $6); }
  | '(' sva_multiclock_seq ')' K_CYCLE_DELAY sva_cycle_delay_value
	sva_seq_expr K_PIPE_IMPL_NOV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@7, 2, nullptr, nullptr, $2, $8, $5, $6); }
  | sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value
	'(' sva_multiclock_seq ')' K_PIPE_IMPL_OV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@7, 1, $1, $3, $5, $8); }
  | sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value
	'(' sva_multiclock_seq ')' K_PIPE_IMPL_NOV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@7, 2, $1, $3, $5, $8); }
  | sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value
	'(' sva_multiclock_seq ')' K_CYCLE_DELAY sva_cycle_delay_value
	sva_seq_expr K_PIPE_IMPL_OV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@10, 1, $1, $3, $5, $11, $8, $9); }
  | sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value
	'(' sva_multiclock_seq ')' K_CYCLE_DELAY sva_cycle_delay_value
	sva_seq_expr K_PIPE_IMPL_NOV sva_seq_expr
      { $$ = pform_sva_multiclock_grouped_sequence_implication(
		@10, 2, $1, $3, $5, $11, $8, $9); }
  /* IEEE 1800-2017 A.2.10: the consequent is recursively a complete
     property_expr. Keeping this as the grammar's single ordinary
     implication rule is essential: `not', `always', `until', throughout,
     and another implication are all legal here, with or without grouping
     parentheses. pform_sva_paren_conseq consumes and contextualizes the
     nested property without losing its operator semantics. */
  | sva_seq_expr K_PIPE_IMPL_OV property_expr
      { $$ = pform_sva_paren_conseq(@2, 1, $1, $3); }
  /* IEEE 1800-2017 16.13.3 and 16.13.4(d): implication may follow a
     complete multiclocked sequence. All clock domains in that sequence
     remain part of the antecedent; the new event control begins the
     consequence domain. */
  | sva_multiclock_seq K_PIPE_IMPL_NOV event_control sva_seq_expr sva_mc_tail_opt
      { $$ = pform_sva_multiclock_sequence_implication(
		@2, 2, $1, $3, $4, $5); }
  | sva_multiclock_seq K_PIPE_IMPL_OV event_control sva_seq_expr sva_mc_tail_opt
      { $$ = pform_sva_multiclock_sequence_implication(
		@2, 1, $1, $3, $4, $5); }
  | sva_seq_expr K_PIPE_IMPL_NOV property_expr
      { $$ = pform_sva_paren_conseq(@2, 2, $1, $3); }
  /* IEEE 1800-2017/2023 16.12.9: followed-by requires both a sequence
     match and a consequent match, so preserve its non-vacuous sequence
     composition directly. The helper accepts sequence properties and
     retains a targeted diagnostic for other property operators that this
     lowering cannot evaluate recursively yet. */
  | sva_seq_expr K_FOLLOWED_BY_OV property_expr
      { $$ = pform_sva_followed_by(@2, 1, pform_sva_leaf_prop($1), $3); }
  | sva_seq_comb K_FOLLOWED_BY_OV property_expr
      { $$ = pform_sva_followed_by(@2, 1, $1, $3); }
  | sva_grouped_seq_comb K_FOLLOWED_BY_OV property_expr
      { $$ = pform_sva_followed_by(@2, 1, $1, $3); }
  | sva_seq_comb_concat K_FOLLOWED_BY_OV property_expr
      { $$ = pform_sva_followed_by(@2, 1, $1, $3); }
  | sva_seq_expr K_FOLLOWED_BY_NOV property_expr
      { $$ = pform_sva_followed_by(@2, 2, pform_sva_leaf_prop($1), $3); }
  | sva_seq_comb K_FOLLOWED_BY_NOV property_expr
      { $$ = pform_sva_followed_by(@2, 2, $1, $3); }
  | sva_grouped_seq_comb K_FOLLOWED_BY_NOV property_expr
      { $$ = pform_sva_followed_by(@2, 2, $1, $3); }
  | sva_seq_comb_concat K_FOLLOWED_BY_NOV property_expr
      { $$ = pform_sva_followed_by(@2, 2, $1, $3); }
  /* IEEE 1800-2017 16.13.3: multiclocked implication `@(c1) a |=> @(c2) b'
     â€” the consequent carries its own clocking event. The leading `@(c1)'
     is the property's clocking_event_opt; this event_control clocks the
     consequent. Lowered by a race-free request/ack counter handoff
     (automaton engine); other multiclock shapes are a loud sorry. */
  | sva_seq_expr K_PIPE_IMPL_NOV event_control sva_seq_expr sva_mc_tail_opt
      { sva_property_t*p = new sva_property_t;
	p->antecedent = $1; p->seq = $4; p->op_type = 2;
	p->seq_clk_evt = $3;
	p->mc_boundary = 1;
	p->mc_more = $5;
	$$ = p; }
  | sva_seq_expr K_PIPE_IMPL_OV event_control sva_seq_expr sva_mc_tail_opt
      { sva_property_t*p = new sva_property_t;
	p->antecedent = $1; p->seq = $4; p->op_type = 1;
	p->seq_clk_evt = $3;
	p->mc_boundary = 0;
	p->mc_more = $5;
	$$ = p; }
  /* IEEE 1800-2017/2023 16.9.7 and 16.12.7: a same-clock OR antecedent
     may produce multiple matches, each with its own consequent. Clause
     16.13.3 permits the later clock-flow chain. Keep this bounded to
     chains with at least two clock changes; the lowering preserves each
     fixed OR-branch match as a separate obligation. */
  | sva_seq_comb K_PIPE_IMPL_NOV event_control sva_seq_expr sva_mc_tail
      { $$ = pform_sva_multiclock_comb_antecedent(
		@2, 2, $1, $3, $4, $5); }
  | sva_seq_comb K_PIPE_IMPL_OV event_control sva_seq_expr sva_mc_tail
      { $$ = pform_sva_multiclock_comb_antecedent(
		@2, 1, $1, $3, $4, $5); }
  | sva_grouped_seq_comb K_PIPE_IMPL_NOV event_control sva_seq_expr sva_mc_tail
      { $$ = pform_sva_multiclock_comb_antecedent(
		@2, 2, $1, $3, $4, $5); }
  | sva_grouped_seq_comb K_PIPE_IMPL_OV event_control sva_seq_expr sva_mc_tail
      { $$ = pform_sva_multiclock_comb_antecedent(
		@2, 1, $1, $3, $4, $5); }
  /* IEEE 1800-2017 16.9.5-.7: sequence `and'/`or'/`intersect'. Regular-
     language combinators the linear engine cannot express: they build
     a stage-B combinator tree (`sva_seq_comb', below) for the
     automaton engine (IVL_SVA_NFA=1); without it the assertion is a
     loud sorry at lowering (previously these were raw syntax errors).
     The combinator layer nests arbitrarily with `and'/`intersect'
     binding tighter than `or' (16.9-1). A bare `sva_seq_expr' stays
     op 0 (above); `sva_seq_comb' requires >=1 operator, so there is no
     ambiguity with the op-0 rule. */
  /* IEEE 1800-2017 A.2.10 makes the antecedent of an implication a
     `sequence_expr', and 16.9.5 makes `sequence_expr or/and
     sequence_expr' one -- so `S1 or S2 |-> c' is LEGAL. A combinator
     tree cannot live in the flat antecedent chain, so the helper moves
     it into `ante_tree' for the NFA lowering. The two-tree form is
     handled below. Without these productions the form has no parse at
     all and a syntax error can desynchronize macro/generate parsing. */
  | sva_seq_comb K_PIPE_IMPL_OV sva_seq_expr
      { $$ = pform_sva_comb_antecedent_sorry(@2, 1, $1, $3); }
  | sva_seq_comb K_PIPE_IMPL_NOV sva_seq_expr
      { $$ = pform_sva_comb_antecedent_sorry(@2, 2, $1, $3); }
  /* Same shape with a property-operator consequent, e.g.
     `A and B |=> s_eventually(c)' -- how OpenTitan's TL-UL error
     assertions are written. */
  | sva_seq_comb K_PIPE_IMPL_OV K_s_eventually '(' sva_seq_expr ')'
      { $$ = pform_sva_comb_antecedent_sorry(@2, 1, $1, $5, true); }
  | sva_seq_comb K_PIPE_IMPL_NOV K_s_eventually '(' sva_seq_expr ')'
      { $$ = pform_sva_comb_antecedent_sorry(@2, 2, $1, $5, true); }
  /* Both operands are sequence combinator trees; retain both languages for
     the existing NFA implication composition instead of rejecting syntax. */
  | sva_seq_comb K_PIPE_IMPL_OV sva_seq_comb
      { $$ = pform_sva_tree_implication(@2, 1, $1, $3); }
  | sva_seq_comb K_PIPE_IMPL_NOV sva_seq_comb
      { $$ = pform_sva_tree_implication(@2, 2, $1, $3); }
  | sva_grouped_seq_comb K_PIPE_IMPL_OV sva_seq_comb
      { $$ = pform_sva_tree_implication(@2, 1, $1, $3); }
  | sva_grouped_seq_comb K_PIPE_IMPL_NOV sva_seq_comb
      { $$ = pform_sva_tree_implication(@2, 2, $1, $3); }
  | sva_grouped_seq_comb K_PIPE_IMPL_OV sva_seq_expr
      { $$ = pform_sva_comb_antecedent_sorry(@2, 1, $1, $3); }
  | sva_grouped_seq_comb K_PIPE_IMPL_NOV sva_seq_expr
      { $$ = pform_sva_comb_antecedent_sorry(@2, 2, $1, $3); }
  | sva_seq_comb K_PIPE_IMPL_OV sva_grouped_seq_comb
      { $$ = pform_sva_tree_implication(@2, 1, $1, $3); }
  | sva_seq_comb K_PIPE_IMPL_NOV sva_grouped_seq_comb
      { $$ = pform_sva_tree_implication(@2, 2, $1, $3); }
  | sva_seq_expr K_PIPE_IMPL_OV sva_grouped_seq_comb
      { $$ = pform_sva_comb_consequent_sorry(@2, 1, $1, $3); }
  | sva_seq_expr K_PIPE_IMPL_NOV sva_grouped_seq_comb
      { $$ = pform_sva_comb_consequent_sorry(@2, 2, $1, $3); }
  | sva_grouped_seq_comb K_PIPE_IMPL_OV sva_grouped_seq_comb
      { $$ = pform_sva_tree_implication(@2, 1, $1, $3); }
  | sva_grouped_seq_comb K_PIPE_IMPL_NOV sva_grouped_seq_comb
      { $$ = pform_sva_tree_implication(@2, 2, $1, $3); }
  /* 16.9.9 throughout sequence trees as implication antecedents and
     followed-by operands. Keep the clock-aware multiclock route and let
     the tree-implication builder consume the antecedent sequence tree. */
  | sva_throughout_has_op K_PIPE_IMPL_OV property_expr
      { $$ = pform_sva_throughout_implication(@2, 1, $1, $3); }
  | sva_throughout_has_op K_PIPE_IMPL_NOV property_expr
      { $$ = pform_sva_throughout_implication(@2, 2, $1, $3); }
  | sva_throughout_has_op K_PIPE_IMPL_OV event_control sva_seq_expr sva_mc_tail_opt
      { $$ = pform_sva_multiclock_comb_antecedent(
		@2, 1, $1, $3, $4, $5); }
  | sva_throughout_has_op K_PIPE_IMPL_NOV event_control sva_seq_expr sva_mc_tail_opt
      { $$ = pform_sva_multiclock_comb_antecedent(
		@2, 2, $1, $3, $4, $5); }
  | sva_throughout_has_op K_FOLLOWED_BY_OV property_expr
      { $$ = pform_sva_throughout_implication(@2, 1, $1, $3); }
  | sva_throughout_has_op K_FOLLOWED_BY_NOV property_expr
      { $$ = pform_sva_throughout_implication(@2, 2, $1, $3); }

  /* IEEE 1800-2017 16.12.10: the existing Boolean-only until lowering. */
  | sva_seq_expr K_until sva_seq_expr
      { $$ = pform_sva_binprop(@2, 4, $1, $3); }
  | sva_seq_expr K_until_with sva_seq_expr
      { $$ = pform_sva_binprop(@2, 5, $1, $3); }
  | sva_seq_expr K_s_until sva_seq_expr
      { $$ = pform_sva_binprop(@2, 6, $1, $3); }
  | sva_seq_expr K_s_until_with sva_seq_expr
      { $$ = pform_sva_binprop(@2, 7, $1, $3); }
  ;

sva_property_term_operator
  : sva_grouped_property_operator
      { $$ = $1; }
  /* IEEE 1800-2017/2023 16.12.3: negation â€” the property holds iff the
     sequence has NO match starting at any attempt point. */
  | K_not sva_property_term %prec sva_property_unary
      { $$ = pform_sva_prop_not(@1, $2); }
  /* IEEE 1800-2017 16.12.2: sequence property strength. `strong(seq)'
     requires every attempt to complete â€” an attempt still pending at end
     of simulation is a failure. `weak(seq)' is the explicit form of the
     default (a pending attempt neither fails nor succeeds). Both are
     lowered by the automaton engine; the legacy engine rejects `strong'
     loudly (it cannot carry the end-of-sim obligation). */
  | K_strong '(' sva_seq_expr ')'
      { sva_property_t*p = new sva_property_t;
	p->seq = $3; p->op_type = 0; p->strength = 1;
	p->explicit_sequence_strength = true;
	$$ = p; }
  | K_weak '(' sva_seq_expr ')'
      { sva_property_t*p = new sva_property_t;
	p->seq = $3; p->op_type = 0; p->strength = 0;
	p->explicit_sequence_strength = true;
	$$ = p; }
  /* IEEE 1800-2017 16.12.2 / 16.12.5: unary liveness operators over a
     boolean operand. `nexttime`/`s_nexttime` require p at the next
     cycle; `s_eventually` requires p to hold at some later cycle. */
  | K_nexttime sva_property_term %prec sva_property_unary
      { $$ = pform_sva_unprop(@1, 9, $2); }
  | K_s_nexttime sva_property_term %prec sva_property_unary
      { $$ = pform_sva_unprop(@1, 10, $2); }
  | K_s_eventually property_expr %prec sva_property_low
      { $$ = pform_sva_unprop(@1, 11, $2, -1, -1, 1); }
  /* Bounded `nexttime[n]' / `s_nexttime[n]' (16.12.10): p must hold n
     cycles from the attempt; n is a non-negative constant expression. */
  | K_nexttime '[' expression ']' sva_property_term %prec sva_property_unary
      { long nn = pform_sva_nexttime_index(@3, $3, "nexttime");
	$$ = pform_sva_unprop(@1, 9, $5, nn, nn); }
  | K_s_nexttime '[' expression ']' sva_property_term %prec sva_property_unary
      { long nn = pform_sva_nexttime_index(@3, $3, "s_nexttime");
	$$ = pform_sva_unprop(@1, 10, $5, nn, nn); }
  /* IEEE 1800-2017 16.12.7: `always' â€” p holds at every current and future
     cycle (safety). Unbounded and bounded `always [m:n]' / `s_always [m:n]'. */
  | K_always property_expr %prec sva_property_low
      { $$ = pform_sva_unprop(@1, 12, $2); }
  | K_always '[' expression ':' expression ']' property_expr %prec sva_property_low
      { $$ = make_always_range_(@1, false, $3, $5, $7); }
  | K_s_always '[' expression ':' expression ']' property_expr %prec sva_property_low
      { $$ = make_always_range_(@1, true, $3, $5, $7); }
  /* IEEE 1800-2017 16.12.6: bounded `eventually [m:n]' â€” p holds at some
     cycle in the window; strong `s_eventually [m:n]' adds the end-of-sim
     obligation. Unbounded `eventually' is illegal (must carry a range). */
  | K_eventually '[' expression ':' expression ']' property_expr %prec sva_property_low
      { $$ = make_eventually_range_(@1, false, $3, $5, $7); }
  | K_s_eventually '[' expression ':' expression ']' property_expr %prec sva_property_low
      { $$ = make_eventually_range_(@1, true, $3, $5, $7); }
  | K_eventually property_expr %prec sva_property_low
      { yyerror(@1, "error: unbounded `eventually' is not legal; use "
		    "`s_eventually' (or a bounded `eventually [m:n]').");
	pform_sva_destroy_property($2); $$ = 0; }
  /* IEEE 1800-2017 16.12.9: abort operators. `accept_on(c) p' aborts the
     evaluation to a PASS the moment c holds; `reject_on(c) p' aborts to a
     FAIL. The sync_ variants sample c at the clock (op 14 accept_on,
     15 reject_on, 16 sync_accept_on, 17 sync_reject_on). */
  | K_accept_on '(' expression_or_dist ')' property_expr %prec sva_property_low
      { $$ = pform_sva_abort(@1, 14, $3, $5); }
  | K_reject_on '(' expression_or_dist ')' property_expr %prec sva_property_low
      { $$ = pform_sva_abort(@1, 15, $3, $5); }
  | K_sync_accept_on '(' expression_or_dist ')' property_expr %prec sva_property_low
      { $$ = pform_sva_abort(@1, 16, $3, $5); }
  | K_sync_reject_on '(' expression_or_dist ')' property_expr %prec sva_property_low
      { $$ = pform_sva_abort(@1, 17, $3, $5); }
  /* IEEE 1800-2017/2023 16.12.8: both operands are properties. */
  | sva_property_term K_implies sva_property_term
      { $$ = pform_sva_prop_compose(@2, sva_property_t::PROP_IMPLIES, $1, $3); }
  | sva_property_term K_iff sva_property_term
      { $$ = pform_sva_prop_compose(@2, sva_property_t::PROP_IFF, $1, $3); }
  | K_if '(' expression_or_dist ')' property_expr %prec less_than_K_else
      { $$ = pform_sva_prop_if(@1, pform_sva_prop_condition(@1, $3), $5, nullptr); }
  | K_if '(' expression_or_dist ')' property_expr K_else property_expr
      { $$ = pform_sva_prop_if(@1, pform_sva_prop_condition(@1, $3), $5, $7); }
  | K_case '(' expression ')' property_case_items K_endcase
      { $$ = pform_sva_case(@1, $3, $5); }
  ;

/* Plain parenthesized expressions and sequences take their own grammar. */
sva_grouped_property_operator
  : '(' sva_property_operator ')'
      { $$ = $2; if ($$) $$->grouped_property_operator = true; }
  /* IEEE 1800-2023 16.13.2: a grouped implication may carry its own clock. */
  | '(' event_control sva_seq_expr K_PIPE_IMPL_OV property_expr ')'
      { $$ = pform_sva_clocked_paren_impl(@4, $2, 1, $3, $5); }
  | '(' event_control sva_seq_expr K_PIPE_IMPL_NOV property_expr ')'
      { $$ = pform_sva_clocked_paren_impl(@4, $2, 2, $3, $5); }
  ;

  /* IEEE 1800-2017 16.12.8: `case' property branches. A matched branch is
     `expr {, expr} : property_expr ;'; the default branch is
     `default [:] property_expr ;'. vals == null marks the default. */
property_case_item
  : expression_list_proper ':' property_expr ';'
      { sva_prop_case_item_t*it = new sva_prop_case_item_t;
	it->vals = $1; it->prop = $3; $$ = it; }
  | K_default ':' property_expr ';'
      { sva_prop_case_item_t*it = new sva_prop_case_item_t;
	it->vals = nullptr; it->prop = $3; $$ = it; }
  | K_default property_expr ';'
      { sva_prop_case_item_t*it = new sva_prop_case_item_t;
	it->vals = nullptr; it->prop = $2; $$ = it; }
  ;

property_case_items
  : property_case_item
      { std::vector<sva_prop_case_item_t>*v =
	      new std::vector<sva_prop_case_item_t>;
	v->push_back(*$1); delete $1; $$ = v; }
  | property_case_items property_case_item
      { $1->push_back(*$2); delete $2; $$ = $1; }
  ;

  /* M9: a sequence expression as a linear chain of cycle-delayed
     booleans: e0 ##d1 e1 ##[m:n] e2 ... Delay bounds must be literal
     constants (checked at lowering; -2 marks non-constant, -1 marks
     the unbounded $ bound). */
  /* A sequence atom: a boolean expression, a transparent
     first_match(...), or an atom with a consecutive-repetition
     suffix. Returns a step LIST (first_match/repetition yield
     sub-chains). */
  /* M9-NFA stage B.3: the sequence-combinator precedence layer. Each
     nonterminal REQUIRES at least one combinator operator (the
     "has-op" invariant), so a bare chain reduces only to
     `property_expr : sva_seq_expr' (op 0) and never through here â€” no
     reduce/reduce with the op-0 rule. `sva_comb_atom' is a chain leaf
     or a parenthesized sub-combinator; `sva_and_has_op' folds `and'/
     `intersect' (tighter, left-assoc); `sva_or_has_op' folds `or'
     (looser). Each yields an sva_property_t carrying a combinator tree
     (or a chain, from the legacy fixed-intersect path). */
/* Share the grouped leading clock between property_expr and the combinator
   grammar. A clock inside the sequence chain uses the separate tail rule. */
sva_grouped_clocked_leaf
  : '(' event_control sva_seq_expr ')'
      { sva_property_t*p = new sva_property_t;
	p->seq = $3;
	p->clk_evt = $2;
	p->grouped_clock = true;
	$$ = p; }
  ;

sva_comb_atom
  : sva_seq_expr %prec sva_seq_comb_done
      { $$ = pform_sva_leaf_prop($1); }
  | event_control sva_seq_expr %prec sva_seq_comb_done
      { $$ = pform_sva_clocked_leaf_prop(@1, $1, $2); }
  | sva_grouped_clocked_leaf
      { $$ = $1; }
  | sva_grouped_seq_comb
      { $$ = $1; }
  /* Use the same grouped property productions as assertions and actuals. */
  | '(' sva_property_sequence ')'
      { $$ = $2; }
  | sva_grouped_property_operator
      { $$ = $1; }
  ;

/* Share grouped combinators at assertion and actual boundaries, including
   nested grouping in an unguarded disjunction that can be an event. */
sva_grouped_seq_comb
  : '(' sva_seq_comb ')'
      { $$ = $2; }
  | '(' sva_grouped_seq_comb ')'
      { $$ = $2; }
  | '(' sva_seq_prefix_comb ')'
      { $$ = $2; }
  ;

sva_throughout_rhs
  : sva_comb_atom
      { $$ = $1; }
  | sva_throughout_has_op
      { $$ = $1; }
  ;

sva_throughout_has_op
  : sva_bool_atom K_throughout sva_throughout_rhs
      { $$ = pform_sva_seq_throughout(@2, $1, $3); }
  | sva_dist_expr K_throughout sva_throughout_rhs
      { $$ = pform_sva_seq_throughout(@2, $1, $3); }
  | '(' sva_throughout_has_op ')'
      { $$ = $2; }
  ;

sva_within_atom
  : sva_comb_atom
      { $$ = $1; }
  | sva_throughout_has_op
      { $$ = $1; }
  ;

sva_within_has_op
  : sva_within_atom K_within sva_within_atom
      { $$ = pform_sva_seq_within(@2, $1, $3); }
  | sva_within_has_op K_within sva_within_atom
      { $$ = pform_sva_seq_within(@2, $1, $3); }
  ;

sva_intersect_atom
  : sva_within_atom
      { $$ = $1; }
  | sva_within_has_op
      { $$ = $1; }
  ;

sva_intersect_has_op
  : sva_intersect_atom K_intersect sva_intersect_atom
      { $$ = pform_sva_tree_intersect(@2, $1, $3); }
  | sva_intersect_has_op K_intersect sva_intersect_atom
      { $$ = pform_sva_tree_intersect(@2, $1, $3); }
  ;

sva_and_operand
  : sva_intersect_atom
      { $$ = $1; }
  | sva_intersect_has_op
      { $$ = $1; }
  ;

sva_and_has_op
  : sva_and_operand K_and sva_and_operand
      { $$ = pform_sva_tree_comb(@2, 'a', $1, $3); }
  | sva_and_has_op K_and sva_and_operand
      { $$ = pform_sva_tree_comb(@2, 'a', $1, $3); }
  ;

sva_or_operand
  : sva_and_operand
      { $$ = $1; }
  | sva_and_has_op
      { $$ = $1; }
  ;

sva_or_has_op
  : sva_or_operand K_or sva_or_operand
      { $$ = pform_sva_tree_comb(@2, 'o', $1, $3); }
  | sva_or_has_op K_or sva_or_operand
      { $$ = pform_sva_tree_comb(@2, 'o', $1, $3); }
  ;

sva_seq_comb
  : sva_within_has_op
      { $$ = $1; }
  | sva_intersect_has_op
      { $$ = $1; }
  | sva_and_has_op
      { $$ = $1; }
  | sva_or_has_op
      { $$ = $1; }
  /* IEEE 1800-2017/2023 16.9.8: keep the sequence wrapper so it
     controls which endpoints reach a continuation or consequent. */
  | K_first_match '(' sva_seq_comb ')'
      { $$ = pform_sva_tree_first_match(@1, $3); }
  | K_first_match '(' sva_seq_comb ',' sva_match_item_list ')'
      { $$ = pform_sva_tree_first_match(@1, $3, $5); }
  | K_first_match '(' sva_grouped_seq_comb ')'
      { $$ = pform_sva_tree_first_match(@1, $3); }
  ;

/* IEEE 1800-2017 16.9.1: a parenthesized/composite sequence remains a
   sequence_expr and can be concatenated with a linear suffix.  The tree
   helper preserves ##0 endpoint fusion and fixed ##N separation exactly. */
sva_seq_comb_concat
  : sva_seq_comb K_CYCLE_DELAY sva_cycle_delay_value sva_seq_expr
      { $$ = pform_sva_tree_concat(@2, $1, $3, $4); }
  | sva_seq_comb K_CYCLE_DELAY sva_concat_range_value sva_seq_expr
      { $$ = pform_sva_tree_concat_delay(@2, $1, $3,
						pform_sva_leaf_prop($4)); }
  ;

sva_grouped_seq_concat
  : sva_grouped_seq_comb K_CYCLE_DELAY sva_cycle_delay_value sva_seq_expr
      { $$ = pform_sva_tree_concat(@2, $1, $3, $4); }
  | sva_grouped_seq_comb K_CYCLE_DELAY sva_concat_range_value sva_seq_expr
      { $$ = pform_sva_tree_concat_delay(@2, $1, $3,
						pform_sva_leaf_prop($4)); }
  ;

/* A linear sequence prefix followed by a grouped sequence combinator, and
   any delay-range continuations after it.  Kept separate from the linear
   chain grammar so ordinary `sva_seq_expr ## ...' productions stay free of
   combinator-tree ambiguities. */
sva_seq_prefix_comb
  : sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value sva_grouped_seq_comb
      { $$ = pform_sva_tree_concat_spec(@2, pform_sva_leaf_prop($1),
					$3, $4); }
  | sva_seq_prefix_comb K_CYCLE_DELAY sva_cycle_delay_value sva_grouped_seq_comb
      { $$ = pform_sva_tree_concat_spec(@2, $1, $3, $4); }
  | sva_seq_prefix_comb K_CYCLE_DELAY sva_cycle_delay_value sva_seq_postfix
      { $$ = pform_sva_tree_concat_spec(@2, $1, $3,
					pform_sva_leaf_prop($4)); }
  | sva_seq_expr K_CYCLE_DELAY sva_concat_range_value sva_grouped_seq_comb
      { $$ = pform_sva_tree_concat_delay(@2, pform_sva_leaf_prop($1),
					$3, $4); }
  | sva_seq_prefix_comb K_CYCLE_DELAY sva_concat_range_value sva_grouped_seq_comb
      { $$ = pform_sva_tree_concat_delay(@2, $1, $3, $4); }
  | sva_seq_prefix_comb K_CYCLE_DELAY sva_concat_range_value sva_seq_postfix
      { $$ = pform_sva_tree_concat_delay(@2, $1, $3,
					pform_sva_leaf_prop($4)); }
  ;

sva_concat_range_value
  : '[' expression ':' expression ']'
      { $$ = sva_make_concat_delay_($2, $4, false, false); }
  | '[' expression ':' '$' ']'
      { $$ = sva_make_concat_delay_($2, nullptr, false, true); }
  | K_LBSTAR ']'
      { $$ = sva_make_concat_delay_(new PENumber(new verinum(0)),
				    nullptr, false, true); }
  | K_LBPLUS '+' ']'
      { $$ = sva_make_concat_delay_(new PENumber(new verinum(1)),
				    nullptr, false, true); }
  ;

/* IEEE 1800-2017 16.11 sequence_match_item subroutine calls. This bounded
   carrier intentionally recognizes direct system-task and receiver-method
   forms used by the executable slice plus a parenthesized unqualified user
   task. Reusing the fully general statement-position `subroutine_call' here
   activates its receiver/package/hierarchy ambiguity in expression context
   and adds parser conflicts. Unsupported direct calls are still retained for
   one targeted semantic diagnostic; broader receiver/package shapes remain
   future work. */
sva_match_call
  : SYSTEM_IDENTIFIER argument_list_parens_opt
      { PCallTask*tmp = new PCallTask(lex_strings.make($1), *$2);
	FILE_NAME(tmp, @1);
	delete[] $1;
	delete $2;
	$$ = tmp; }
  | PRINTTIMESCALE argument_list_parens_opt
      { $$ = pform_make_printtimescale_call(@1, $2); }
  | PRINTTIMESCALE '(' PACKAGE_IDENTIFIER ')'
      { pform_name_t path;
	path.push_back(name_component_t($3->pscope_name()));
	PEIdent*scope_arg = new PEIdent($3, path, @3.lexical_pos);
	FILE_NAME(scope_arg, @3);
	std::list<named_pexpr_t>*args = new std::list<named_pexpr_t>;
	named_pexpr_t parm;
	FILE_NAME(&parm, @3);
	parm.name = perm_string();
	parm.parm = scope_arg;
	args->push_back(parm);
	$$ = pform_make_printtimescale_call(@1, args); }
  | IDENTIFIER argument_list_parens
      { pform_name_t name;
	name.push_back(name_component_t(lex_strings.make($1)));
	PCallTask*tmp = pform_make_call_task(@1, name, *$2);
	delete[] $1;
	delete $2;
	$$ = tmp; }
  | hierarchy_identifier '.' IDENTIFIER argument_list_parens
      { PEIdent*receiver = pform_new_ident(@1, *$1);
	$$ = pform_receiver_method_task(
	      @2, receiver, lex_strings.make($3), $4, 0);
	delete $1;
	delete[] $3;
      }
  ;

sva_match_item
  : sva_match_call
      { $$ = new sva_match_item_t;
	$$->kind = sva_match_item_t::SUBROUTINE_CALL;
	$$->call = $1; }
  | IDENTIFIER '=' expression
      { $$ = new sva_match_item_t;
	$$->kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	$$->lv_name = lex_strings.make($1);
	$$->lv_rhs = pform_sva_coerce_local_assignment(@1, $1, $3, true);
	delete[] $1; }
  | IDENTIFIER compressed_operator expression
      { $$ = new sva_match_item_t;
	$$->kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	$$->lv_name = lex_strings.make($1);
	PEIdent*lval = new PEIdent($$->lv_name, @1.lexical_pos);
	FILE_NAME(lval, @1);
	PEBinary*updated = new PEBinary($2, lval, $3);
	FILE_NAME(updated, @2);
	$$->lv_rhs = pform_sva_coerce_local_assignment(@1, $1, updated, true);
	delete[] $1; }
  | IDENTIFIER K_INCR
      { $$ = new sva_match_item_t;
	sva_set_match_item_incdec_(*$$, @1, $1, '+', true);
	delete[] $1; }
  | K_INCR IDENTIFIER
      { $$ = new sva_match_item_t;
	sva_set_match_item_incdec_(*$$, @2, $2, '+', true);
	delete[] $2; }
  | IDENTIFIER K_DECR
      { $$ = new sva_match_item_t;
	sva_set_match_item_incdec_(*$$, @1, $1, '-', true);
	delete[] $1; }
  | K_DECR IDENTIFIER
      { $$ = new sva_match_item_t;
	sva_set_match_item_incdec_(*$$, @2, $2, '-', true);
	delete[] $2; }
  ;

sva_match_item_list
  : sva_match_item
      { $$ = new std::vector<sva_match_item_t>;
	$$->push_back(*$1);
	$1->lv_rhs = nullptr;
	$1->call = nullptr;
	delete $1; }
  | sva_match_item_list ',' sva_match_item
      { $1->push_back(*$3);
	$3->lv_rhs = nullptr;
	$3->call = nullptr;
	delete $3;
	$$ = $1; }
  ;

sva_seq_atom
    /* See `sva_bool_atom' for why
       the indirection is required (reduce/reduce tie-break on ')'). */
  : sva_bool_atom
      { $$ = sva_boolean_sequence_($1); }
  | sva_seq_temporal_atom %prec sva_group_operand
  ;

sva_seq_temporal_atom
  : sva_dist_expr
      { $$ = sva_boolean_sequence_($1); }
  /* M9-NFA LV-1: sequence-match local-variable assignment
     `(bool, v = rhs)' (IEEE 1800-2017 16.10). The boolean gates the
     step; when it matches, v takes rhs. Reads of v later in the
     sequence are lowered against the assignment (pform). */
  | '(' expression ',' IDENTIFIER '=' expression ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($4);
	item.lv_rhs = pform_sva_coerce_local_assignment(@4, $4, $6);
	st.items.push_back(item);
	delete[] $4;
	steps->push_back(st);
	$$ = steps; }
  | '(' expression ',' IDENTIFIER compressed_operator expression ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($4);
	PEIdent*lval = new PEIdent(item.lv_name, @4.lexical_pos);
	FILE_NAME(lval, @4);
	PEBinary*updated = new PEBinary($5, lval, $6);
	FILE_NAME(updated, @5);
	item.lv_rhs = pform_sva_coerce_local_assignment(@4, $4, updated);
	st.items.push_back(item);
	delete[] $4;
	steps->push_back(st);
	$$ = steps; }
  /* IEEE 1800-2017/2023 16.10: a match item can be attached to a
     parenthesized syntactic subsequence, including a cycle-delayed chain.
     The assignment belongs to the endpoint, so retain the parsed chain and
     attach it to its final step. */
  | '(' sva_seq_expr ',' IDENTIFIER '=' expression ')'
      { sva_check_local_assignment_subsequence_(@2, *$2, true);
	if (!$2->empty()) {
	    sva_seq_step_t&st = $2->back();
	    sva_match_item_t item;
	    item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	    item.lv_name = lex_strings.make($4);
	    item.lv_rhs = pform_sva_coerce_local_assignment(@4, $4, $6);
	    st.items.push_back(item);
	  } else delete $6;
	delete[] $4;
	$$ = $2; }
  | '(' sva_seq_expr ',' sva_match_item_list ')'
      { sva_check_local_assignment_subsequence_(
	      @2, *$2, sva_items_assign_local_(*$4));
	if (!$2->empty()) {
	    sva_seq_step_t&st = $2->back();
	    st.items.insert(st.items.end(), $4->begin(), $4->end());
	    $4->clear();
	  } else {
	    for (size_t i = 0; i < $4->size(); i += 1) {
		  delete (*$4)[i].lv_rhs;
		  delete (*$4)[i].call;
	    }
	  }
	delete $4;
	$$ = $2; }
  /* For a bare boolean, keep an explicit expression path: reducing the
     expression to sva_seq_expr at this comma loses the match-item list in
     the existing SVA precedence conflicts. */
  | '(' expression ',' sva_match_item_list ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	st.items.insert(st.items.end(), $4->begin(), $4->end());
	$4->clear();
	delete $4;
	steps->push_back(st);
	$$ = steps; }
  | '(' sva_seq_expr ',' IDENTIFIER compressed_operator expression ')'
      { sva_check_local_assignment_subsequence_(@2, *$2, true);
	if (!$2->empty()) {
	    sva_seq_step_t&st = $2->back();
	    sva_match_item_t item;
	    item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	    item.lv_name = lex_strings.make($4);
	    PEIdent*lval = new PEIdent(item.lv_name, @4.lexical_pos);
	    FILE_NAME(lval, @4);
	    PEBinary*updated = new PEBinary($5, lval, $6);
	    FILE_NAME(updated, @5);
	    item.lv_rhs = pform_sva_coerce_local_assignment(@4, $4, updated);
	    st.items.push_back(item);
	  } else delete $6;
	delete[] $4;
	$$ = $2; }
  /* IEEE 1800-2017/2023 16.10: increment/decrement expressions are
     sequence match items. Lower them to the resulting local-variable value
     so the update uses the value carried by this assertion attempt. */
  | '(' expression ',' IDENTIFIER K_INCR ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	sva_set_match_item_incdec_(item, @4, $4, '+', false);
	st.items.push_back(item);
	delete[] $4;
	steps->push_back(st);
	$$ = steps; }
  | '(' expression ',' K_INCR IDENTIFIER ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	sva_set_match_item_incdec_(item, @5, $5, '+', false);
	st.items.push_back(item);
	delete[] $5;
	steps->push_back(st);
	$$ = steps; }
  | '(' expression ',' IDENTIFIER K_DECR ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	sva_set_match_item_incdec_(item, @4, $4, '-', false);
	st.items.push_back(item);
	delete[] $4;
	steps->push_back(st);
	$$ = steps; }
  | '(' expression ',' K_DECR IDENTIFIER ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	sva_set_match_item_incdec_(item, @5, $5, '-', false);
	st.items.push_back(item);
	delete[] $5;
	steps->push_back(st);
	$$ = steps; }
  /* IEEE 1800-2017/2023 Annex A.2.10 permits a variable_lvalue in an
     operator_assignment match item; Annex A Notes 46/51 require constant
     selects. Lower direct bit/part selects as full-value writes. */
  | '(' expression ',' IDENTIFIER '[' expression ':' expression ']' '=' expression ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($4);
	item.lv_rhs = pform_sva_selected_local_assignment(@4, $4, $6, $8, $11, false);
	item.lv_selected = item.lv_rhs != nullptr;
	if (!item.lv_rhs) item.lv_name = perm_string();
	st.items.push_back(item);
	delete[] $4;
	steps->push_back(st);
	$$ = steps; }

  | '(' expression ',' IDENTIFIER '[' expression ']' '=' expression ')'
      { std::vector<sva_seq_step_t>*steps = new std::vector<sva_seq_step_t>;
	sva_seq_step_t st;
	st.expr = $2;
	sva_match_item_t item;
	item.kind = sva_match_item_t::LOCAL_ASSIGNMENT;
	item.lv_name = lex_strings.make($4);
	item.lv_rhs = pform_sva_selected_local_assignment(@4, $4, $6, nullptr, $9, true);
	item.lv_selected = item.lv_rhs != nullptr;
	if (!item.lv_rhs) item.lv_name = perm_string();
	st.items.push_back(item);
	delete[] $4;
	steps->push_back(st);
	$$ = steps; }

  /* 16.9.8: in match-existence positions first_match(s) has a match
     iff s does â€” transparent for standalone/single-length forms. The
     wrapped steps are flagged so a COMPOSED multi-length first_match
     (where the cut would change which match continues) is caught and
     diagnosed at lowering rather than silently over-matching. */
  | K_first_match '(' sva_seq_expr ')'
	  { sva_check_first_match_lvalues_(@1, *$3);
	    /* 37.52/37.54 (#3904): preserve the first_match operator. */
	    std::string graph;
	    pform_sva_capture_first_match(*$3, graph);
	    std::string sgraph;
	    pform_sva_capture_source_first_match(*$3, sgraph);
	    sva_attach_graph_($3, graph);
	    sva_attach_source_graph_($3, sgraph);
	    sva_mark_first_match_(*$3);
	$$ = $3; }
  /* IEEE 1800-2017/2023 16.9.8: match items following the operand
     belong to its ending match, and are considered inside first_match.
     Keep them on the final step so the existing ordered match-item
     lowering executes them only when that endpoint is selected. */
  | K_first_match '(' sva_seq_expr ',' sva_match_item_list ')'
	  { sva_check_local_assignment_subsequence_(
		  @3, *$3, sva_items_assign_local_(*$5));
	    if (!$3->empty()) {
	    sva_seq_step_t&st = $3->back();
	    st.items.insert(st.items.end(), $5->begin(), $5->end());
	    $5->clear();
	    sva_check_first_match_lvalues_(@1, *$3);
	    /* 37.52/37.54 (#3904): preserve the first_match operator. */
	    std::string graph;
	    pform_sva_capture_first_match(*$3, graph);
	    std::string sgraph;
	    pform_sva_capture_source_first_match(*$3, sgraph);
	    sva_attach_graph_($3, graph);
	    sva_attach_source_graph_($3, sgraph);
	    sva_mark_first_match_(*$3);
	  } else {
	    for (size_t i = 0; i < $5->size(); i += 1) {
		  delete (*$5)[i].lv_rhs;
		  delete (*$5)[i].call;
	    }
	  }
	delete $5;
	$$ = $3; }
  | sva_seq_postfix K_LBSTAR expression ']'
      { /* 37.52/37.54 (#3904): capture before the expansion consumes. */
	std::string graph;
	pform_sva_capture_repeat(*$1, graph, 0, $3, 0, false);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 0, $3, 0, false);
	$$ = pform_sva_repeat(@2, $1, $3, 0);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBSTAR expression ':' expression ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 0, $3, $5, false);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 0, $3, $5, false);
	$$ = pform_sva_repeat(@2, $1, $3, $5);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  /* IEEE 1800-2017 16.9.2: unbounded consecutive repetition `e[*m:$]'.
     The goto and nonconsecutive forms already had their `:$' variants;
     the plain star form did not, so `a[*1:$]' was a syntax error. */
  | sva_seq_postfix K_LBSTAR expression ':' '$' ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 0, $3, 0, true);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 0, $3, 0, true);
	$$ = pform_sva_repeat(@2, $1, $3, 0, true);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  /* 16.9.2: [*] and [+] abbreviate [*0:$] and [*1:$]. */
  | sva_seq_postfix K_LBSTAR ']'
      { std::string graph;
	PExpr*bound = new PENumber(new verinum(0));
	pform_sva_capture_repeat(*$1, graph, 0, bound, 0, true);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 0, bound, 0, true);
	$$ = pform_sva_repeat(@2, $1, bound, 0, true);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBSPACESTAR '*' ']'
      { std::string graph;
	PExpr*bound = new PENumber(new verinum(0));
	pform_sva_capture_repeat(*$1, graph, 0, bound, 0, true);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 0, bound, 0, true);
	$$ = pform_sva_repeat(@2, $1, bound, 0, true);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBPLUS '+' ']'
      { std::string graph;
	PExpr*bound = new PENumber(new verinum(1));
	pform_sva_capture_repeat(*$1, graph, 0, bound, 0, true);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 0, bound, 0, true);
	$$ = pform_sva_repeat(@2, $1, bound, 0, true);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  /* M9-NFA stage C.1: goto `b[->n]'/`b[->m:n]' and nonconsecutive
     `b[=n]'/`b[=m:n]' repetition of a boolean (16.9.2). kind 1 = goto,
     2 = nonconsecutive; the trailing bool marks an unbounded `:$' upper.
     For the single-count form the low expression IS the high one. */
  | sva_seq_postfix K_LBGOTO expression ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 1, $3, 0, false);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 1, $3, 0, false);
	$$ = pform_sva_goto_repeat(@2, $1, 1, $3, 0, false);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBGOTO expression ':' expression ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 1, $3, $5, false);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 1, $3, $5, false);
	$$ = pform_sva_goto_repeat(@2, $1, 1, $3, $5, false);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBGOTO expression ':' '$' ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 1, $3, 0, true);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 1, $3, 0, true);
	$$ = pform_sva_goto_repeat(@2, $1, 1, $3, 0, true);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBEQ expression ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 2, $3, 0, false);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 2, $3, 0, false);
	$$ = pform_sva_goto_repeat(@2, $1, 2, $3, 0, false);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBEQ expression ':' expression ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 2, $3, $5, false);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 2, $3, $5, false);
	$$ = pform_sva_goto_repeat(@2, $1, 2, $3, $5, false);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  | sva_seq_postfix K_LBEQ expression ':' '$' ']'
      { std::string graph;
	pform_sva_capture_repeat(*$1, graph, 2, $3, 0, true);
	std::string sgraph;
	pform_sva_capture_source_repeat(*$1, sgraph, 2, $3, 0, true);
	$$ = pform_sva_goto_repeat(@2, $1, 2, $3, 0, true);
	sva_attach_graph_($$, graph);
	sva_attach_source_graph_($$, sgraph); }
  /* Parenthesized sub-sequence: `(a ##1 b) |-> c`. Plain
     parenthesized booleans keep the ordinary expression path (the
     reduce/reduce conflict resolves to the earlier expression
     rules); this production engages when the parens contain
     sequence structure. */
  | '(' sva_seq_temporal_atom ')' { $$ = $2; }
  ;

sva_seq_postfix
  : sva_seq_atom
  | sva_seq_grouped_delay
  ;

sva_seq_expr
  : sva_seq_atom %prec sva_group_operand
  | sva_seq_decl_expr %prec sva_group_operand
  | sva_seq_delayed %prec sva_group_operand
  ;

/* Unclocked declaration bodies historically reach this path. A local
   declaration followed by an explicit clock is handled by the exact
   property/sequence declaration productions above. */
sva_seq_decl_expr
  : data_type IDENTIFIER ';' sva_seq_expr %prec sva_seq_comb_done
      { delete $1;
        delete[] $2;
        $$ = $4;
      }
  ;

  /* Leading cycle delay: `|-> ##2 b`, `|-> ##[1:3] b`. DD-039: the
     trailing operand is `sva_seq_lead_delay', not `sva_seq_atom'
     directly, so a second unparenthesized leading delay chains here
     too (`##3 ##0 b'), matching IEEE 1800-2017/2023's right-recursive
     `sequence_expr ::= cycle_delay_range sequence_expr | ...'. Kept as
     its own nonterminal rather than broadening straight to
     `sva_seq_expr' so this recursion stays confined to further delay
     prefixes and doesn't pull `until'/`implies'/`iff'/`within'/the
     concat form into a leading delay's decision point. */
sva_seq_delayed
  : sva_seq_lead_delay
  | sva_seq_grouped_delay
  | sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value sva_seq_postfix
      { sva_apply_bin_delay_(@3, $1, $4, $3, 0, false);
        $$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY '[' expression ':' expression ']' sva_seq_postfix
	{ sva_apply_bin_delay_(@3, $1, $8, $4, $6, false);
	$$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY '[' expression ':' '$' ']' sva_seq_postfix
      { sva_apply_bin_delay_(@3, $1, $8, $4, 0, true);
	$$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY K_LBSTAR ']' sva_seq_postfix
      { sva_apply_bin_delay_(@3, $1, $5,
			     new PENumber(new verinum(0)), 0, true);
	$$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY K_LBPLUS '+' ']' sva_seq_postfix
      { sva_apply_bin_delay_(@3, $1, $6,
			     new PENumber(new verinum(1)), 0, true);
	$$ = $1; }
  /* DD-039 (infix half): the same chained-leading-delay gap as
     `sva_seq_lead_delay' above, but here the chain follows an
     existing atom in a left-recursive `expr ##N atom' build-up
     (`a ##0 b ##DLY_CONCAT ##0 (bool, v = rhs)' -- exactly the shape
     real, unmodified Caliptra source uses in
     fv_montmultiplier_glue.sv). Trailing operand is
     `sva_seq_lead_delay' instead of `sva_seq_atom' so a delay that is
     immediately followed by ANOTHER unparenthesized delay (no atom
     between them) still has somewhere to reduce. */
  | sva_seq_expr K_CYCLE_DELAY sva_cycle_delay_value sva_seq_lead_delay
      { sva_apply_bin_delay_(@3, $1, $4, $3, 0, false);
        $$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY '[' expression ':' expression ']' sva_seq_lead_delay
	  { sva_apply_bin_delay_(@3, $1, $8, $4, $6, false);
	$$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY '[' expression ':' '$' ']' sva_seq_lead_delay
      { sva_apply_bin_delay_(@3, $1, $8, $4, 0, true);
	$$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY K_LBSTAR ']' sva_seq_lead_delay
      { sva_apply_bin_delay_(@3, $1, $5,
			     new PENumber(new verinum(0)), 0, true);
	$$ = $1; }
  | sva_seq_expr K_CYCLE_DELAY K_LBPLUS '+' ']' sva_seq_lead_delay
      { sva_apply_bin_delay_(@3, $1, $6,
			     new PENumber(new verinum(1)), 0, true);
	$$ = $1; }
  ;

sva_seq_grouped_delay
  : '(' sva_seq_delayed ')' { $$ = $2; }
  ;

/* DD-039: a leading cycle delay whose trailing operand is either a
   plain atom (the base case, e.g. `##2 b') or another leading delay
   with no atom between them (`##3 ##0 b', `##[1:2] ##1 b', ...). Each
   alternative's action is identical to its `sva_seq_expr' counterpart
   above -- apply this delay to the first step of whatever the trailing
   operand already produced -- so a chain of N delays folds down to a
   single step exactly like the single-delay case, just applied N times
   from the outside in. `pform_sva_single_delay' and the inline window
   logic below both accumulate into the target step's existing
   delay_lo/delay_hi rather than overwrite them, so this composes
   correctly regardless of chain length. */
sva_seq_lead_delay
  : K_CYCLE_DELAY sva_cycle_delay_value sva_seq_postfix
      { sva_apply_unary_delay_(@2, $3, $2, 0, false);
        $$ = $3; }
  | K_CYCLE_DELAY sva_cycle_delay_value sva_seq_lead_delay
      { sva_apply_unary_delay_(@2, $3, $2, 0, false);
        $$ = $3; }
  | K_CYCLE_DELAY '[' expression ':' expression ']' sva_seq_postfix
	  { sva_apply_unary_delay_(@2, $7, $3, $5, false);
	$$ = $7; }
  | K_CYCLE_DELAY '[' expression ':' expression ']' sva_seq_lead_delay
	  { sva_apply_unary_delay_(@2, $7, $3, $5, false);
	$$ = $7; }
  | K_CYCLE_DELAY '[' expression ':' '$' ']' sva_seq_postfix
      { sva_apply_unary_delay_(@2, $7, $3, 0, true);
	$$ = $7; }
  | K_CYCLE_DELAY '[' expression ':' '$' ']' sva_seq_lead_delay
      { sva_apply_unary_delay_(@2, $7, $3, 0, true);
	$$ = $7; }
  | K_CYCLE_DELAY K_LBSTAR ']' sva_seq_postfix
      { sva_apply_unary_delay_(@2, $4,
			       new PENumber(new verinum(0)), 0, true);
	$$ = $4; }
  | K_CYCLE_DELAY K_LBSTAR ']' sva_seq_lead_delay
      { sva_apply_unary_delay_(@2, $4,
			       new PENumber(new verinum(0)), 0, true);
	$$ = $4; }
  | K_CYCLE_DELAY K_LBPLUS '+' ']' sva_seq_postfix
      { sva_apply_unary_delay_(@2, $5,
			       new PENumber(new verinum(1)), 0, true);
	$$ = $5; }
  | K_CYCLE_DELAY K_LBPLUS '+' ']' sva_seq_lead_delay
      { sva_apply_unary_delay_(@2, $5,
			       new PENumber(new verinum(1)), 0, true);
	$$ = $5; }
  ;

  /* The property_qualifier rule is as literally described in the LRM,
     but the use is usually as { property_qualifier }, which is
     implemented by the property_qualifier_opt rule below. */

property_qualifier /* IEEE1800-2005 A.1.8 */
  : class_item_qualifier
  | random_qualifier
  ;

property_qualifier_opt /* IEEE1800-2005 A.1.8: ... { property_qualifier } */
  : property_qualifier_list { $$ = $1; }
  | { $$ = property_qualifier_t::make_none(); }
  ;

property_qualifier_list /* IEEE1800-2005 A.1.8 */
  : property_qualifier_list property_qualifier
      { $$ = $1 | $2;
	if ($1.random_count() == 1 &&
	    ($2.test_rand() || $2.test_randc()))
	      yyerror(@2, "error: a class property declaration may contain only "
		      "one random qualifier (IEEE 1800-2017 8.3).");
      }
  | property_qualifier { $$ = $1; }
  ;

  /* The property_spec rule uses some helper rules to implement this
     rule from the LRM:
     [ clocking_event ] [ disable iff ( expression_or_dist ) ] property_expr
     This does it is a YACC friendly way. */

property_spec /* IEEE1800-2012 A.2.10 */
  : clocking_event_opt property_spec_disable_iff_opt property_expr
      { $$ = pform_sva_apply_property_context(@1, $3, $1, $2); }
  ;

property_spec_disable_iff_opt /* */
  : K_disable K_iff '(' expression ')' { $$ = $4; }
  | %prec sva_decl_expr_start { $$ = nullptr; }
  ;

/* IEEE 1800-2017/2023 16.12.6: both property-if forms take
   expression_or_dist. A distribution is represented by PEInside just as
   in the constraint grammar, preserving its weights for expression eval. */
expression_or_dist
  : expression { $$ = $1; }
  | expression K_dist '{' dist_list '}'
      { PEInside*tmp = new PEInside($1, $4, true);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  ;

random_qualifier /* IEEE1800-2005 A.1.8 */
  : K_rand { $$ = property_qualifier_t::make_rand(); }
  | K_randc { $$ = property_qualifier_t::make_randc(); }
  ;

random_qualifier_opt
  : random_qualifier { $$ = $1; }
  | { $$ = property_qualifier_t::make_none(); }
  ;

signing /* IEEE1800-2005: A.2.2.1 */
  : K_signed   { $$ = true; }
  | K_unsigned { $$ = false; }
  ;

simple_immediate_assertion_statement /* IEEE1800-2012 A.6.10 */
  : assert_or_assume '(' expression ')' statement_or_null %prec less_than_K_else
      {
	if (gn_supported_assertions_flag) {
	      std::list<named_pexpr_t> arg_list;
	      PCallTask*tmp1 = new PCallTask(lex_strings.make("$error"), arg_list);
	      FILE_NAME(tmp1, @1);
	      $$ = pform_make_immediate_assertion(@1, @$, $1, $3, $5, tmp1);
	} else {
	      delete $3;
	      delete $5;
	      $$ = 0;
	}
      }
  | assert_or_assume '(' expression ')' K_else statement_or_null
      {
	if (gn_supported_assertions_flag) {
	      $$ = pform_make_immediate_assertion(@1, @$, $1, $3, 0, $6);
	} else {
	      delete $3;
	      delete $6;
	      $$ = 0;
	}
      }
  /* IEEE 1800-2017/2023 16.3 Syntax 16-1 and Annex A.6.3: when an
     action_block carries an else, its optional pass statement must be a
     real statement, not a null `;'. A null pass followed by else is not
     in the grammar, and `if (c) assert (x); else ...' binds the else to
     the enclosing if. */
  | assert_or_assume '(' expression ')' statement K_else statement_or_null
      {
	if (gn_supported_assertions_flag) {
	      $$ = pform_make_immediate_assertion(@1, @$, $1, $3, $5, $7);
	} else {
	      delete $3;
	      delete $5;
	      delete $7;
	      $$ = 0;
	}
      }
  | K_cover '(' expression ')' statement_or_null
      {
	if (gn_supported_assertions_flag) {
	      $$ = pform_make_immediate_cover(@1, @$, $3, $5);
	} else {
	      delete $3;
	      delete $5;
	      PBlock*tmp = new PBlock(PBlock::BL_SEQ);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	}
      }
  | assert_or_assume '(' error ')' statement_or_null %prec less_than_K_else
      { yyerror(@1, "error: Malformed conditional expression.");
	$$ = $5;
      }
  | assert_or_assume '(' error ')' K_else statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	$$ = $6;
      }
  | assert_or_assume '(' error ')' statement_or_null K_else statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	$$ = $5;
      }
  | K_cover '(' error ')' statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	$$ = $5;
      }
  ;

/* IEEE 1800-2017 A.6.7.1: types that can directly prefix an assignment
   pattern expression. Keep this narrower than simple_type_or_string: using
   that shared nonterminal here duplicates its ps_type_identifier reduction
   in a heavily ambiguous expression state. */
assignment_pattern_expression_type
  : K_byte
      { atom_type_t*tmp = new atom_type_t(atom_type_t::BYTE, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_shortint
      { atom_type_t*tmp = new atom_type_t(atom_type_t::SHORTINT, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_int
      { atom_type_t*tmp = new atom_type_t(atom_type_t::INT, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_longint
      { atom_type_t*tmp = new atom_type_t(atom_type_t::LONGINT, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_integer
      { atom_type_t*tmp = new atom_type_t(atom_type_t::INTEGER, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_time
      { atom_type_t*tmp = new atom_type_t(atom_type_t::TIME, false);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_type '(' expression ')'
      { data_type_t*tmp;
	if (PETypename*tn = dynamic_cast<PETypename*>($3))
	      tmp = new type_reference_t(tn->get_type());
	else
	      tmp = new type_reference_t($3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | ps_type_identifier
  | class_scoped_type_identifier
  ;

simple_type_or_string /* IEEE1800-2005: A.2.2.1 */
  : integer_vector_type
      { vector_type_t*tmp = new vector_type_t($1, false, 0);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | non_integer_type
      { real_type_t*tmp = new real_type_t($1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | atom_type
      { atom_type_t*tmp = new atom_type_t($1, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_time
      { atom_type_t*tmp = new atom_type_t(atom_type_t::TIME, false);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_string
      { string_type_t*tmp = new string_type_t;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | ps_type_identifier
  ;

statement /* IEEE1800-2005: A.6.4 */
  : attribute_list_opt statement_item
      { pform_bind_attributes($2->attributes, $1);
	$$ = $2;
      }
  ;

  /* Many places where statements are allowed can actually take a
     statement or a null statement marked with a naked semi-colon. */

statement_or_null /* IEEE1800-2005: A.6.4 */
  : statement
      { $$ = $1; }
  | attribute_list_opt ';'
      { PNoop*tmp = new PNoop;
	FILE_NAME(tmp, @2);
	pform_bind_attributes(tmp->attributes, $1);
	$$ = tmp;
      }
  ;

stream_expression
  : expression { $$ = $1; }
  ;

alias_net_list
  : lpvalue '=' lpvalue
      { list<PExpr*>*tmp = new list<PExpr*>;
	tmp->push_back($1);
	tmp->push_back($3);
	$$ = tmp;
      }
  | alias_net_list '=' lpvalue
      { $1->push_back($3);
	$$ = $1;
      }
  ;

stream_expression_list
  : stream_expression_list ',' stream_expression
      { std::list<PExpr*>*lst = $1;
	if (!lst) lst = new std::list<PExpr*>();
	if ($3) lst->push_back($3);
	$$ = lst; }
  | stream_expression
      { std::list<PExpr*>*lst = new std::list<PExpr*>();
	if ($1) lst->push_back($1);
	$$ = lst; }
  ;

stream_operator
  : K_LS  { $$ = K_LS; }
  | K_RS  { $$ = K_RS; }
  ;

streaming_concatenation /* IEEE1800-2005: A.8.1 */
  : '{' stream_operator '{' stream_expression_list '}' '}'
      { /* Default slice (1 bit).  {<<{...}}: full bit-reverse of the
	   concatenated stream.  {>>{...}}: stream (concatenation)
	   order.  IEEE 1800-2017 11.4.14. */
	pform_requires_sv(@2, "Streaming concatenation");
	PEStreaming::direction_t dir =
	      ($2 == K_LS) ? PEStreaming::DIR_LSHIFT
			   : PEStreaming::DIR_RSHIFT;
	PExpr*inner = pform_stream_operand(@4, $4);
	if (!inner) {
	      PENull*np = new PENull; FILE_NAME(np, @1); $$ = np;
	} else {
	      PEStreaming*tmp = new PEStreaming(dir, 0, 0, inner, false);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	}
      }
  | '{' stream_operator simple_type_or_string '{' stream_expression_list '}' '}'
      { /* Typed-slice form: {<< byte {...}} â€” the slice is the packed
	   width of the type, resolved at elaboration. */
	pform_requires_sv(@2, "Streaming concatenation");
	PEStreaming::direction_t dir =
	      ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT;
	PExpr*inner = pform_stream_operand(@5, $5);
	if (!inner) {
	      delete $3;
	      PENull*np = new PENull; FILE_NAME(np, @1); $$ = np;
	} else {
	      PEStreaming*tmp = new PEStreaming(dir, 0, $3, inner, false);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	}
      }
  | '{' stream_operator expression '{' stream_expression_list '}' '}'
      { /* Numeric-slice form: {<< 8 {...}} â€” the slice expression is
	   evaluated at elaboration and must be a positive constant
	   (so parameters work). */
	pform_requires_sv(@2, "Streaming concatenation");
	PEStreaming::direction_t dir =
	      ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT;
	PExpr*inner = pform_stream_operand(@5, $5);
	if (!inner) {
	      delete $3;
	      PENull*np = new PENull; FILE_NAME(np, @1); $$ = np;
	} else {
	      PEStreaming*tmp = new PEStreaming(dir, $3, 0, inner, false);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	}
      }
  ;

  /* The task declaration rule matches the task declaration
     header, then pushes the function scope. This causes the
     definitions in the task_body to take on the scope of the task
     instead of the module. */

task_declaration /* IEEE1800-2005: A.2.7 */

  : task_declaration_header ';' tf_item_list_opt statement_or_null_list_opt K_endtask
      { current_task->set_ports($3);
	current_task_set_statement(@1, $4);
	pform_set_this_class(@1, current_task);
	pform_pop_scope();
	current_task = 0;
	if ($4 && $4->size() > 1) {
	      pform_requires_sv(@4, "Task body with multiple statements");
	}
	delete $4;
      }
    label_opt
      { check_end_label(@7, "task", $1, $7);
	delete[]$1;
      }

  | task_declaration_header '(' tf_port_list_opt ')' ';'
    block_item_decls_opt statement_or_null_list_opt K_endtask
      { current_task->set_ports($3);
	current_task_set_statement(@1, $7);
	pform_set_this_class(@1, current_task);
	pform_pop_scope();
	if (generation_flag < GN_VER2005 && $3 == 0) {
	      cerr << @1 << ": warning: task definition for \"" << $1
		   << "\" has an empty port declaration list!" << endl;
	}
	current_task = 0;
	if ($7) delete $7;
      }
    label_opt
      { check_end_label(@10, "task", $1, $10);
	delete[]$1;
      }

  | task_declaration_header error K_endtask
      { if (current_task) {
	      pform_pop_scope();
	      current_task = 0;
	}
      }
    label_opt
      { check_end_label(@5, "task", $1, $5);
	delete[]$1;
      }

  ;

task_declaration_header
  : K_task lifetime_opt IDENTIFIER
      { assert(current_task == 0);
	current_task = pform_push_task_scope(@1, $3, $2);
	$$ = $3;
	@$ = @3;
      }
  | K_task lifetime_opt IDENTIFIER '.' IDENTIFIER
      { assert(current_task == 0);
	std::string internal_name = "__ivl_ifport_";
	internal_name += $3;
	internal_name += '_';
	internal_name += $5;
	current_task = pform_push_task_scope(@1, internal_name.c_str(), $2);
	current_task->set_interface_port_method(lex_strings.make($3),
	                                       lex_strings.make($5));
	$$ = new char[strlen($5) + 1];
	strcpy($$, $5);
	@$ = @5;
	delete[] $3;
	delete[] $5;
      }
  | method_task_keyword lifetime_opt IDENTIFIER
      { assert(current_task == 0);
	current_task = pform_push_task_scope(@1, $3, $2);
	current_task->set_method_override_specifiers($1);
	$$ = $3;
	@$ = @3;
      }
  ;

tf_port_declaration /* IEEE1800-2005: A.2.7 */
  : tf_port_direction K_var_opt data_type_or_implicit list_of_port_identifiers ';'
      { $$ = pform_make_task_ports(@1, $1.direction, $3, $4, true,
				   $1.is_const, $1.is_ref_static);
      }
  | tf_port_direction K_event list_of_port_identifiers ';'
      { if ($1.direction != NetNet::PINPUT) {
	      yyerror(@2, "error: An event task/function formal must have input direction.");
	}
	$$ = pform_make_task_ports(@2, NetNet::PINPUT, nullptr, $3, true,
				   false, false, true);
      }
  ;


  /* These rules for tf_port_item are slightly expanded from the
     strict rules in the LRM to help with LALR parsing.

     NOTE: Some of these rules should be folded into the "data_type"
     variant which uses the data_type rule to match data type
     declarations. That some rules do not use the data_type production
     is a consequence of legacy. */

tf_port_item /* IEEE1800-2005: A.2.7 */

  : tf_port_direction_opt K_var_opt data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
      { std::vector<pform_tf_port_t>*tmp;
	NetNet::PortType use_port_type = $1.direction;
	bool use_const = $1.direction == NetNet::PIMPLICIT
	      ? port_declaration_context.is_const : $1.is_const;
	bool use_ref_static = $1.direction == NetNet::PIMPLICIT
	      ? port_declaration_context.is_ref_static : $1.is_ref_static;
        if ((use_port_type == NetNet::PIMPLICIT) && (gn_system_verilog() || ($3 == 0)))
              use_port_type = port_declaration_context.port_type;
	list<pform_port_t>* port_list = make_port_list($4, @4.lexical_pos, $5, 0);

	if (use_port_type == NetNet::PIMPLICIT) {
	      yyerror(@1, "error: Missing task/function port direction.");
	      use_port_type = NetNet::PINPUT; // for error recovery
	}
	if (($3 == 0) && ($1.direction==NetNet::PIMPLICIT)) {
		// Detect special case this is an undecorated
		// identifier and we need to get the declaration from
		// left context.
	      if ($5 != 0) {
		    yyerror(@5, "internal error: How can there be an unpacked range here?\n");
	      }
	      tmp = pform_make_task_ports(@4, use_port_type,
					  port_declaration_context.data_type,
					  port_list, false, use_const, use_ref_static,
					  port_declaration_context.event_type);

	} else {
		// Otherwise, the decorations for this identifier
		// indicate the type. Save the type for any right
		// context that may come later.
	      port_declaration_context.port_type = use_port_type;
	      port_declaration_context.is_const = use_const;
	      port_declaration_context.is_ref_static = use_ref_static;
	      port_declaration_context.event_type = false;
	      if ($3 == 0) {
		    $3 = new vector_type_t(IVL_VT_LOGIC, false, 0);
		    FILE_NAME($3, @4);
	      }
	      port_declaration_context.data_type = $3;
	      tmp = pform_make_task_ports(@3, use_port_type, $3, port_list,
					 false, use_const, use_ref_static);
	}

	$$ = tmp;
	if ($6) {
	      pform_requires_sv(@6, "Task/function default argument");
	      assert(tmp->size()==1);
	      tmp->front().defe = $6;
	}
      }

  | tf_port_direction_opt K_var_opt data_type_or_implicit_no_opt
      { $$ = make_unnamed_tf_port(@3, $1, $3); }

  | tf_port_direction
      { $$ = make_unnamed_tf_port(@1, $1); }

  | tf_port_direction_opt K_var
      { $$ = make_unnamed_tf_port(@2, $1); }

  | tf_port_direction_opt K_var_opt K_event
      { $$ = make_unnamed_tf_port(@3, $1, nullptr, true); }

  | tf_port_direction_opt K_var_opt K_event IDENTIFIER
      { NetNet::PortType use_port_type = $1.direction;
	if (use_port_type == NetNet::PIMPLICIT)
	      use_port_type = port_declaration_context.port_type;
	if (use_port_type == NetNet::PIMPLICIT)
	      use_port_type = NetNet::PINPUT;
	if (use_port_type != NetNet::PINPUT)
	      yyerror(@3, "error: An event task/function formal must have input direction.");
	port_declaration_context.port_type = NetNet::PINPUT;
	port_declaration_context.data_type = nullptr;
	port_declaration_context.is_const = false;
	port_declaration_context.is_ref_static = false;
	port_declaration_context.event_type = true;
	list<pform_port_t>*port_list = make_port_list($4, @4.lexical_pos, 0, 0);
	$$ = pform_make_task_ports(@3, NetNet::PINPUT, nullptr, port_list,
				   false, false, false, true);
      }

  /* Allow TYPE_IDENTIFIER as port name â€” type name shadows in local port scope */
  | tf_port_direction_opt K_var_opt data_type_or_implicit TYPE_IDENTIFIER dimensions_opt initializer_opt
      { std::vector<pform_tf_port_t>*tmp;
	NetNet::PortType use_port_type = $1.direction;
	bool use_const = $1.direction == NetNet::PIMPLICIT
	      ? port_declaration_context.is_const : $1.is_const;
	bool use_ref_static = $1.direction == NetNet::PIMPLICIT
	      ? port_declaration_context.is_ref_static : $1.is_ref_static;
        if ((use_port_type == NetNet::PIMPLICIT) && (gn_system_verilog() || ($3 == 0)))
              use_port_type = port_declaration_context.port_type;
	/* make_port_list takes ownership of $4.text and deletes it */
	list<pform_port_t>* port_list = make_port_list($4.text, @4.lexical_pos, $5, 0);

	if (use_port_type == NetNet::PIMPLICIT) {
	      yyerror(@1, "error: Missing task/function port direction.");
	      use_port_type = NetNet::PINPUT;
	}
	if (($3 == 0) && ($1.direction==NetNet::PIMPLICIT)) {
	      tmp = pform_make_task_ports(@4, use_port_type,
					  port_declaration_context.data_type,
					  port_list, false, use_const, use_ref_static,
					  port_declaration_context.event_type);
	} else {
	      port_declaration_context.port_type = use_port_type;
	      port_declaration_context.is_const = use_const;
	      port_declaration_context.is_ref_static = use_ref_static;
	      port_declaration_context.event_type = false;
	      if ($3 == 0) {
		    $3 = new vector_type_t(IVL_VT_LOGIC, false, 0);
		    FILE_NAME($3, @4);
	      }
	      port_declaration_context.data_type = $3;
	      tmp = pform_make_task_ports(@3, use_port_type, $3, port_list,
					 false, use_const, use_ref_static);
	}

	$$ = tmp;
	if ($6) {
	      pform_requires_sv(@6, "Task/function default argument");
	      assert(tmp->size()==1);
	      tmp->front().defe = $6;
	}
      }

  | K_default
      { $$ = pform_class_constructor_default_ports(@1, current_function);
	port_declaration_context.port_type = NetNet::PINPUT;
	port_declaration_context.port_net_type = NetNet::IMPLICIT;
	port_declaration_context.data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	FILE_NAME(port_declaration_context.data_type, @1);
	port_declaration_context.user_nettype = nullptr;
	port_declaration_context.interconnect = false;
	port_declaration_context.is_const = false;
	port_declaration_context.is_ref_static = false;
	port_declaration_context.event_type = false;
      }

  /* Rules to match error cases... */

  | tf_port_direction_opt K_var_opt data_type_or_implicit IDENTIFIER error
      { yyerror(@3, "error: Error in task/function port item after port name %s.", $4);
	yyerrok;
	$$ = 0;
      }
  ;

tf_port_list /* IEEE1800-2005: A.2.7 */
  : { start_tf_port_list(); }
    tf_port_item_list
      { $$ = $2; }
  ;

  /* A comma can delimit an entirely implicit prototype formal. Keep
     tf_port_item itself nonempty so () still means zero formals. */
tf_port_initial_comma
  : ',' { $$ = make_unnamed_tf_port(@1); }
  ;

tf_port_item_list
  : tf_port_item_list ',' tf_port_item
      { $$ = append_tf_ports($1, $3); }

  | tf_port_initial_comma tf_port_item
      { $$ = append_tf_ports($1, $2); }

  | tf_port_initial_comma
      { $$ = in_tf_prototype()
	    ? append_tf_ports($1, make_unnamed_tf_port(@1)) : $1; }

  | tf_port_item
      { $$ = $1; }

  /* Rules to handle some errors in tf_port_list items. */

  | error ',' tf_port_item
      { yyerror(@2, "error: Syntax error in task/function port declaration.");
	$$ = $3;
      }
  | tf_port_item_list ','
      { if (in_tf_prototype()) {
	      $$ = append_tf_ports($1, make_unnamed_tf_port(@2));
	} else {
	      yyerror(@2, "error: Superfluous comma in port declaration list.");
	      $$ = $1;
	}
      }
  | tf_port_item_list ';'
      { yyerror(@2, "error: ';' is an invalid port declaration separator.");
	$$ = $1;
      }
  ;

timeunits_declaration /* IEEE1800-2005: A.1.2 */
  : K_timeunit TIME_LITERAL ';'
      { pform_set_timeunit($2, allow_timeunit_decl); }
  | K_timeunit TIME_LITERAL '/' TIME_LITERAL ';'
      { bool initial_decl = allow_timeunit_decl && allow_timeprec_decl;
        pform_set_timeunit($2, initial_decl);
        pform_set_timeprec($4, initial_decl);
      }
  | K_timeprecision TIME_LITERAL ';'
      { pform_set_timeprec($2, allow_timeprec_decl); }
  ;

  /* Allow zero, one, or two declarations. The second declaration might
     be a repeat declaration, but the pform functions take care of that. */
timeunits_declaration_opt
  : /* empty */           %prec no_timeunits_declaration
  | timeunits_declaration %prec one_timeunits_declaration
  | timeunits_declaration timeunits_declaration
  ;

value_range /* IEEE1800-2005: A.8.3 */
  : expression
      { }
  | '[' expression ':' expression ']'
      { }
  ;

variable_dimension /* IEEE1800-2005: A.2.5 */
  : '[' expression ':' expression ']'
      { std::list<pform_range_t> *tmp = new std::list<pform_range_t>;
	pform_range_t index ($2,$4);
	tmp->push_back(index);
	$$ = tmp;
      }
  | '[' expression ']'
      { // An associative index type written `C::T` (IEEE 1800-2017 7.8)
	// parses as the TYPE::member expression, which the grammar prefers
	// in the reduce/reduce conflict with data_type. When the member
	// names a typedef of class C, this is the '[' data_type ']' form.
	data_type_t*index_type = class_scoped_type_of_ident(@2, $2);
	if (index_type) {
	      delete $2;
	      list<pform_range_t> *tmp = new std::list<pform_range_t>;
	      tmp->push_back(pform_range_t(new PEAssocType(index_type), 0));
	      pform_requires_sv(@$, "Associative array declaration");
	      $$ = tmp;
	} else {
	// SystemVerilog canonical range
	if (!gn_system_verilog()) {
	      warn_count += 1;
	      cerr << @2 << ": warning: Use of SystemVerilog [size] dimension. "
		   << "Use at least -g2005-sv to remove this warning." << endl;
	}
	list<pform_range_t> *tmp = new std::list<pform_range_t>;
	pform_range_t index ($2,0);
	tmp->push_back(index);
	$$ = tmp;
	}
      }
  | '[' ']'
      { std::list<pform_range_t> *tmp = new std::list<pform_range_t>;
	pform_range_t index (0,0);
	pform_requires_sv(@$, "Dynamic array declaration");
	tmp->push_back(index);
	$$ = tmp;
      }
  | '[' '$' ']'
      { // SystemVerilog queue
	list<pform_range_t> *tmp = new std::list<pform_range_t>;
	pform_range_t index (new PENull,0);
	pform_requires_sv(@$, "Queue declaration");
	tmp->push_back(index);
	$$ = tmp;
      }
  | '[' '$' ':' expression ']'
      { // SystemVerilog queue with a max size
	list<pform_range_t> *tmp = new std::list<pform_range_t>;
	pform_range_t index (new PENull,$4);
	pform_requires_sv(@$, "Queue declaration");
	tmp->push_back(index);
	$$ = tmp;
      }
  | '[' data_type ']'
      { // SystemVerilog associative array index type.
	list<pform_range_t> *tmp = new std::list<pform_range_t>;
	pform_range_t index (new PEAssocType($2),0);
	pform_requires_sv(@$, "Associative array declaration");
	tmp->push_back(index);
	$$ = tmp;
      }
  | K_LBSTAR ']'
      { // SystemVerilog wildcard-index associative array (IEEE 1800-2017
	// 7.8.1): `type name[*];`. The lexer folds `[*` into one token
	// (K_LBSTAR, shared with the SVA consecutive-repetition opener), so
	// the wildcard dimension is `K_LBSTAR ']'`. The index type is
	// unspecified â€” any integral value may be a key. Associative arrays
	// share one queue-compat runtime representation regardless of
	// declared index type (the actual key type comes from each index
	// expression), so the wildcard uses a placeholder integral index.
	list<pform_range_t> *tmp = new std::list<pform_range_t>;
	data_type_t*wild_index = new atom_type_t(atom_type_t::INT, true);
	pform_range_t index (new PEAssocType(wild_index, true),0);
	pform_requires_sv(@$, "Associative array declaration");
	tmp->push_back(index);
	$$ = tmp;
      }
  | K_LBSPACESTAR '*' ']'
      { // Whitespace prevents the lexer from folding `[*' into K_LBSTAR.
	// Preserve the identical IEEE 1800-2017 7.8.1 wildcard-index type
	// for all four legal whitespace spellings: [*], [* ], [ *], [ * ].
	list<pform_range_t> *tmp = new std::list<pform_range_t>;
	data_type_t*wild_index = new atom_type_t(atom_type_t::INT, true);
	pform_range_t index (new PEAssocType(wild_index, true),0);
	pform_requires_sv(@$, "Associative array declaration");
	tmp->push_back(index);
	$$ = tmp;
      }
  ;

variable_lifetime_opt
  : lifetime
      { if (pform_requires_sv(@1, "Overriding default variable lifetime") &&
	    $1 != pform_peek_scope()->default_lifetime) {
	      /* Compile-progress: parse accepts lifetime overrides, but
	         elaboration currently inherits scope lifetime. Keep silent. */
	}
	var_lifetime = $1;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }
  | { var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }
  ;

  /* Verilog-2001 supports attribute lists, which can be attached to a
     variety of different objects. The syntax inside the (* *) is a
     comma separated list of names or names with assigned values. */
attribute_list_opt
  : attribute_instance_list %prec attr_list_before_call_parens
      { $$ = $1; }
  |
      { $$ = 0; }
  ;

attribute_instance_list
  : K_PSTAR K_STARP { pform_check_attribute_instance(@1); $$ = 0; }
  | K_PSTAR attribute_list K_STARP { pform_check_attribute_instance(@1); $$ = $2; }
  | attribute_instance_list K_PSTAR K_STARP { pform_check_attribute_instance(@2); $$ = $1; }
  | attribute_instance_list K_PSTAR attribute_list K_STARP
      { pform_check_attribute_instance(@2);
        std::list<named_pexpr_t>*tmp = $1;
	if (tmp) {
	    tmp->splice(tmp->end(), *$3);
	    delete $3;
	    $$ = tmp;
	} else $$ = $3;
      }
  ;

attribute_list
  : attribute_list ',' attribute
      { std::list<named_pexpr_t>*tmp = $1;
        tmp->push_back(*$3);
	delete $3;
	$$ = tmp;
      }
  | attribute
      { std::list<named_pexpr_t>*tmp = new std::list<named_pexpr_t>;
        tmp->push_back(*$1);
	delete $1;
	$$ = tmp;
      }
  ;


attribute
  : IDENTIFIER attribute_value_opt
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($1);
	tmp->parm = $2;
	delete[]$1;
	$$ = tmp;
      }
  ;

attribute_value_opt
  : '=' { attribute_value_depth += 1; } expression
      { attribute_value_depth -= 1; $$ = $3; }
  |
      { $$ = nullptr; }
  ;


  /* The block_item_decl is used in function definitions, task
     definitions, module definitions and named blocks. Wherever a new
     scope is entered, the source may declare new registers and
     integers. This rule matches those declarations. The containing
     rule has presumably set up the scope. */

block_item_decl

  /* variable declarations. Note that data_type can be 0 if we are
     recovering from an error. */

  : K_const_opt K_var variable_lifetime_opt data_type_or_implicit list_of_variable_decl_assignments ';'
      { data_type_t *data_type = $4;
	if (!data_type) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
	}
	pform_make_var(@2, $5, data_type, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }

    /* IEEE 1800-2017 6.23: `var type(...) name;` inside a module,
       block (begin/end) or task/function body -- this is the real
       module/block-scope variable-declaration entry point
       (block_item_decl, shared with task/named-begin-end bodies via
       the comment above); the data_declaration nonterminal used
       elsewhere in this file is package-scope only. Zero conflict
       cost measured the same way as the expr_primary/type_declaration
       additions above. */
  | K_const_opt K_var variable_lifetime_opt K_type '(' expression ')' list_of_variable_decl_assignments ';'
      { data_type_t*dt;
	if (PETypename*tn = dynamic_cast<PETypename*>($6))
	      dt = new type_reference_t(tn->get_type());
	else
	      dt = new type_reference_t($6);
	FILE_NAME(dt, @4);
	pform_make_var(@4, $8, dt, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }

  | K_const_opt variable_lifetime_opt data_type list_of_variable_decl_assignments ';'
      { if ($3) pform_make_var(@3, $4, $3, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }

  /* The extra `reg` is not valid (System)Verilog, this is a iverilog extension. */
  | K_const_opt variable_lifetime_opt K_reg data_type list_of_variable_decl_assignments ';'
      { if ($4) pform_make_var(@4, $5, $4, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }

  | K_event event_variable_list ';'
      { if ($2) pform_make_events(@1, $2);
      }

  /* M4C-10: `static event`/`automatic event' in a block. The bare rule
     above already covers the (default-lifetime) plain `event e;'. This
     alternative shares the `K_const_opt' prefix already used by the
     variable-declaration alternatives above it, so it reuses the
     existing K_const_opt/lifetime states instead of introducing a
     competing epsilon-reduction path for `variable_lifetime_opt' --
     that competing-epsilon shape is what previously blew up the grammar
     (+43 shift/reduce conflicts); this shape adds none (measured with
     bison -v: 495/1161 before and after).

     `static' is an explicit spelling of the default lifetime, and
     `automatic' asks for a fresh synchronization identity on every
     activation (IEEE 1800-2017 6.17, 6.21). Automatic scopes carry that
     through to per-activation event storage. */
  | K_const_opt lifetime K_event event_variable_list ';'
      { pform_requires_sv(@2, "Overriding default event lifetime");
	pform_check_event_lifetime(@2, $2);
	if ($4) pform_make_events(@3, $4,
		$2 == LexicalScope::STATIC ? IVL_VLT_STATIC
		                           : IVL_VLT_AUTOMATIC);
      }

  | parameter_declaration

  /* IEEE 1800-2017 11.12: lets are declarations in sequential and
     parallel blocks and in subroutines, which share this grammar rule. */
  | let_declaration

  /* Blocks can have type declarations. */

  | type_declaration

  /* Blocks can have imports. */

  | package_import_declaration

  /* Block-scoped declarations that start from typedef/class type names. */
  | K_const_opt variable_lifetime_opt TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*tmp = pform_make_type_reference(@3, $3.type);
	pform_make_var(@3, $4, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
      }
  | K_const_opt variable_lifetime_opt TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typeref_t*tmp = pform_make_type_reference(@3, $3.type, nullptr, $4);
	pform_make_var(@3, $5, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
      }
  | K_const_opt variable_lifetime_opt IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@3, $3);
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@3, type);
	      pform_make_var(@3, $4, tmp, attributes_in_context, $1);
	} else {
	      yyerror(@3, "error: %s doesn't name a type.", $3);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3;
      }
  | K_const_opt variable_lifetime_opt package_scope IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($3, $4);
	lex_in_package_scope(0);
	if (!type) {
	      // Package-scoped class handles can be referenced before class bodies.
	      pform_forward_typedef(@4, lex_strings.make($4), typedef_t::CLASS);
	      type = pform_test_type_identifier(@4, $4);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@4, type, $3);
	      pform_make_var(@4, $5, tmp, attributes_in_context, $1);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$4;
      }
  | K_const_opt variable_lifetime_opt package_scope IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($3, $4);
	lex_in_package_scope(0);
	if (!type) {
	      // Package-scoped class handles can be referenced before class bodies.
	      pform_forward_typedef(@4, lex_strings.make($4), typedef_t::CLASS);
	      type = pform_test_type_identifier(@4, $4);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@4, type, $3, $5);
	      pform_make_var(@4, $6, tmp, attributes_in_context, $1);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$4;
      }
  | K_const_opt variable_lifetime_opt package_scope TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*tmp = pform_make_type_reference(@4, $4.type, $3);
	pform_make_var(@4, $5, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$4.text;
      }
  | K_const_opt variable_lifetime_opt package_scope TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*tmp = pform_make_type_reference(@4, $4.type, $3, $5);
	pform_make_var(@4, $6, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$4.text;
      }
  | K_const_opt variable_lifetime_opt IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@5, $5);
	if (!type) {
	      pform_forward_typedef(@5, lex_strings.make($5), typedef_t::CLASS);
	      type = pform_test_type_identifier(@5, $5);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@5, type);
	      pform_make_var(@5, $6, tmp, attributes_in_context, $1);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3;
	delete[]$5;
      }
  | K_const_opt variable_lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { data_type_t*tmp = make_class_scoped_typeref(@3, @5, $3.type, $5);
	if (tmp) pform_make_var(@3, $6, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
	delete[]$5;
      }
  | K_const_opt variable_lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { data_type_t*tmp = make_class_scoped_typeref(@3, @5, $3.type, $5.text);
	if (tmp) pform_make_var(@3, $6, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
	delete[]$5.text;
      }
  | K_const_opt variable_lifetime_opt IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*tmp = pform_make_type_reference(@5, $5.type);
	pform_make_var(@5, $6, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3;
	delete[]$5.text;
      }
  | K_const_opt variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($3, $5);
	if (!type) {
	      pform_forward_typedef(@5, lex_strings.make($5), typedef_t::CLASS);
	      type = pform_test_type_identifier(@5, $5);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@5, type, $3);
	      pform_make_var(@5, $6, tmp, attributes_in_context, $1);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$5;
      }
  | K_const_opt variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($3, $5);
	if (!type) {
	      pform_forward_typedef(@5, lex_strings.make($5), typedef_t::CLASS);
	      type = pform_test_type_identifier(@5, $5);
	}
	if (type) {
	      typeref_t*tmp = pform_make_type_reference(@5, type, $3, $6);
	      pform_make_var(@5, $7, tmp, attributes_in_context, $1);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$5;
      }
  | K_const_opt variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*tmp = pform_make_type_reference(@5, $5.type, $3);
	pform_make_var(@5, $6, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$5.text;
      }
  | K_const_opt variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typeref_t*tmp = pform_make_type_reference(@5, $5.type, $3, $6);
	pform_make_var(@5, $7, tmp, attributes_in_context, $1);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$5.text;
      }

  /* Recover from errors that happen within variable lists. Use the
     trailing semi-colon to resync the parser. */

  | K_const_opt K_var variable_lifetime_opt data_type_or_implicit error ';'
      { yyerror(@1, "error: Syntax error in variable list.");
	yyerrok;
      }
  | K_const_opt variable_lifetime_opt data_type error ';'
      { yyerror(@1, "error: Syntax error in variable list.");
	yyerrok;
      }
  | K_event error ';'
      { yyerror(@1, "error: Syntax error in event variable list.");
	yyerrok;
      }

  | parameter error ';'
      { yyerror(@1, "error: Syntax error in parameter list.");
	yyerrok;
      }
  | localparam error ';'
      { yyerror(@1, "error: Syntax error localparam list.");
	yyerrok;
      }

  ;

block_item_decls
  : block_item_decl
  | block_item_decls block_item_decl
  ;

block_item_decls_opt
  : block_item_decls %prec block_item_decls_done { $$ = true; }
  | %prec block_item_decls_done { $$ = false; }
  ;

  /* We need to handle K_enum separately because
   * `typedef enum <TYPE_IDENTIFIER>` can either be the start of a enum forward
   * declaration or a enum type declaration with a type identifier as its base
   * type. And this abmiguity can not be resolved if we reduce the K_enum to
   * typedef_basic_type. */
typedef_basic_type
  : K_struct { $$ = typedef_t::STRUCT; }
  | K_union { $$ = typedef_t::UNION; }
  | K_class { $$ = typedef_t::CLASS; }
  ;

  /* Type declarations are parsed here. The rule actions call pform
     functions that add the declaration to the current lexical scope. */
nettype_declaration
  : K_nettype data_type nettype_declaration_name nettype_resolution_opt ';'
      { pform_requires_sv(@1, "User-defined nettype declaration");
	perm_string name = lex_strings.make($3);
	pform_declare_nettype(@3, name, $2, $4);
	delete $4;
	delete[]$3;
      }
  | K_nettype NETTYPE_IDENTIFIER nettype_declaration_name ';'
      { pform_requires_sv(@1, "User-defined nettype alias");
	pform_set_nettype_referenced(@2, $2.type);
	perm_string name = lex_strings.make($3);
	pform_declare_nettype_alias(@3, name, $2.type);
	delete[]$2.text;
	delete[]$3;
      }
  | K_nettype package_scope NETTYPE_IDENTIFIER nettype_declaration_name ';'
      { pform_requires_sv(@1, "User-defined nettype alias");
	lex_in_package_scope(0);
	pform_set_nettype_referenced(@3, $3.type, $2);
	perm_string name = lex_strings.make($4);
	pform_declare_nettype_alias(@4, name, $3.type);
	delete[]$3.text;
	delete[]$4;
      }
  | K_nettype IDENTIFIER nettype_declaration_name ';'
      { yyerror(@2, "error: Unable to bind nettype or data type `%s'.", $2);
	delete[]$2;
	delete[]$3;
      }
  ;

type_declaration
  : K_typedef TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER typedef_identifier_name dimensions_opt ';'
      { data_type_t*type = make_forward_class_scoped_typeref(
            @2, @4, $2.type, $4);
        if (!type)
              type = make_class_scoped_typeref(@2, @4, $2.type, $4);
        if (type)
              pform_set_typedef(@5, lex_strings.make($5), type, $6, true);
        delete[]$2.text;
        delete[]$4;
        delete[]$5;
      }
  | K_typedef TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER typedef_identifier_name dimensions_opt ';'
      { data_type_t*type = make_forward_class_scoped_typeref(
            @2, @4, $2.type, $4.text);
        if (!type)
              type = make_class_scoped_typeref(@2, @4, $2.type, $4.text);
        if (type)
              pform_set_typedef(@5, lex_strings.make($5), type, $6, true);
        delete[]$2.text;
        delete[]$4.text;
        delete[]$5;
      }
  | K_typedef data_type typedef_identifier_name dimensions_opt ';'
      { perm_string name = lex_strings.make($3);
	if ($1) {
	      pform_requires_sv(@1, "User-defined nettype declaration");
	      if ($4) {
		    yyerror(@4, "error: A nettype name cannot have dimensions.");
		    delete $4;
	      }
	      pform_declare_nettype(@3, name, $2, nullptr);
	} else {
	      pform_set_typedef(@3, name, $2, $4, true);
	}
	delete[]$3;
      }
  /* IEEE 1800-2017/2023 6.18: an interface type selected through an
     interface port is not a hierarchical type reference. Resolve the
     member in the declared interface scope and install a local alias. */
  | K_typedef IDENTIFIER '.' IDENTIFIER typedef_identifier_name dimensions_opt ';'
      { perm_string port_name = lex_strings.make($2);
	perm_string member_name = lex_strings.make($4);
	PWire*port = pform_get_wire_in_scope(port_name);
	const data_type_t*port_type = port ? port->data_type() : nullptr;
	const interface_type_t*interface_type =
	      dynamic_cast<const interface_type_t*>(port_type);
	if (const typeref_t*type_ref = dynamic_cast<const typeref_t*>(port_type)) {
	      typedef_t*type = type_ref->typedef_ref();
	      if (type) interface_type = dynamic_cast<const interface_type_t*>(
	            type->get_data_type());
	}
	if (!interface_type) {
	      yyerror(@2, "error: `%s` is not an interface port.", $2);
	      delete $6;
	} else {
	      bool ok = true;
	      if (!interface_type->name.nil()) {
		    auto interface = pform_modules.find(interface_type->name);
		    if (interface == pform_modules.end()
			|| !interface->second->is_interface) {
			  yyerror(@2, "error: `%s` is not an interface port.", $2);
			  ok = false;
		    } else if (interface->second->typedefs.find(member_name)
			       == interface->second->typedefs.end()) {
			  yyerror(@4, "error: `%s` is not a type in interface `%s`.",
			          $4, interface_type->name.str());
			  ok = false;
		    }
	      }
	      if (ok) {
		    interface_typedef_t*alias = new interface_typedef_t(
			  port_name, member_name, interface_type->name,
			  interface_type->modport);
		    FILE_NAME(alias, @4);
		    perm_string name = lex_strings.make($5);
		    pform_set_typedef(@5, name, alias, $6, true);
	      } else {
		    delete $6;
	      }
	}
	delete[] $2;
	delete[] $4;
	delete[] $5;
      }
  | K_typedef data_type identifier_name K_with nettype_resolution_name ';'
      { perm_string name = lex_strings.make($3);
	if ($1) {
	      pform_requires_sv(@1, "User-defined nettype declaration");
	      pform_declare_nettype(@3, name, $2, $5);
	} else {
	      yyerror(@4, "error: A typedef cannot have a resolution function.");
	      delete $2;
	}
	delete $5;
	delete[]$3;
      }
  | K_typedef NETTYPE_IDENTIFIER nettype_declaration_name ';'
      { if ($1) {
	      pform_requires_sv(@1, "User-defined nettype alias");
	      pform_set_nettype_referenced(@2, $2.type);
	      perm_string name = lex_strings.make($3);
	      pform_declare_nettype_alias(@3, name, $2.type);
	} else {
	      yyerror(@2, "error: %s doesn't name a data type.", $2.text);
	}
	delete[]$2.text;
	delete[]$3;
      }
  | K_typedef package_scope NETTYPE_IDENTIFIER nettype_declaration_name ';'
      { lex_in_package_scope(0);
	if ($1) {
	      pform_requires_sv(@1, "User-defined nettype alias");
	      pform_set_nettype_referenced(@3, $3.type, $2);
	      perm_string name = lex_strings.make($4);
	      pform_declare_nettype_alias(@4, name, $3.type);
	} else {
	      yyerror(@3, "error: %s doesn't name a data type.", $3.text);
	}
	delete[]$3.text;
	delete[]$4;
      }
    /* IEEE 1800-2017 6.23: `typedef type(...) name;`. Written as its
       own alternative here (rather than by adding `type()` to the
       general `data_type` nonterminal above) because -- measured with
       `bison -d -v --report=state` -- growing `data_type` itself costs
       +15 shift/reduce and +30 reduce/reduce conflicts (data_type is
       reused far too widely), while this narrow, K_typedef-prefixed
       form costs exactly zero. See the matching comment on the
       expr_primary alternative above. */
  | K_typedef K_type '(' expression ')' typedef_identifier_name dimensions_opt ';'
      { data_type_t*dt;
	if (PETypename*tn = dynamic_cast<PETypename*>($4))
	      dt = new type_reference_t(tn->get_type());
	else
	      dt = new type_reference_t($4);
	FILE_NAME(dt, @2);
	perm_string name = lex_strings.make($6);
	if ($1) {
	      yyerror(@1, "error: Invalid data type in nettype declaration.");
	      delete dt;
	      delete $7;
	} else {
	      pform_set_typedef(@6, name, dt, $7, true);
	}
	delete[]$6;
      }
  | K_typedef IDENTIFIER typedef_identifier_name dimensions_opt ';'
      { if ($1) {
	      yyerror(@2, "error: Unable to bind nettype or data type `%s`.", $2);
	      delete $4;
	} else if (typedef_t*base = pform_test_type_identifier(@2, $2)) {
	      typeref_t*tmp = pform_make_type_reference(@2, base);
	      perm_string name = lex_strings.make($3);
	      pform_set_typedef(@3, name, tmp, $4, true);
	} else {
	      yyerror(@2, "error: %s doesn't name a type.", $2);
	      delete $4;
	}
	delete[]$2;
	delete[]$3;
      }

  /* These are forward declarations... */

  | K_typedef typedef_identifier_name ';'
      { if ($1) {
	      yyerror(@1, "error: Incomplete nettype declaration.");
	} else {
	      perm_string name = lex_strings.make($2);
	      pform_forward_typedef(@2, name, typedef_t::ANY, true);
	}
	delete[]$2;
      }
  | K_typedef typedef_basic_type typedef_identifier_name ';'
      { if ($1) {
	      yyerror(@1, "error: Invalid data type in nettype declaration.");
	} else {
	      perm_string name = lex_strings.make($3);
	      pform_forward_typedef(@3, name, $2, true);
	}
	delete[]$3;
      }
  | K_typedef K_interface_class K_class typedef_identifier_name ';'
      { if ($1) {
	      yyerror(@1, "error: Invalid data type in nettype declaration.");
	} else {
	      perm_string name = lex_strings.make($4);
	      pform_forward_typedef(@4, name, typedef_t::CLASS, true);
	}
	delete[]$4;
      }
  | K_typedef K_enum typedef_identifier_name ';'
      { if ($1) {
	      yyerror(@1, "error: Invalid data type in nettype declaration.");
	} else {
	      perm_string name = lex_strings.make($3);
	      pform_forward_typedef(@3, name, typedef_t::ENUM, true);
	}
	delete[]$3;
      }
  | K_typedef error ';'
      { if ($1)
	      yyerror(@2, "error: Syntax error in nettype clause.");
	else
	      yyerror(@2, "error: Syntax error in typedef clause.");
	yyerrok;
      }

  ;

/* `bool' is an Icarus extension keyword, not an IEEE keyword. Let an IEEE
   typedef declaration introduce that spelling; once installed, the lexer
   returns TYPE_IDENTIFIER for subsequent visible references instead of the
   extension token. Keep this exception scoped to typedef declarators so the
   built-in extension continues to work when no user type shadows it. */
typedef_identifier_name
  : identifier_name { $$ = $1; }
  | K_bool { $$ = strdupnew("bool"); }
  ;

  /* The structure for an enumeration data type is the keyword "enum",
     followed by the enumeration values in curly braces. Also allow
     for an optional base type. The default base type is "int", but it
     can be any of the integral or vector types. */

enum_base_type /* IEEE 1800-2012 A.2.2.1 */
  : simple_packed_type
      { $$ = $1;
      }
  | ps_type_identifier dimensions_opt
      { if ($2) {
	      $$ = new parray_type_t($1, $2);
	      FILE_NAME($$, @1);
        } else {
	      $$ = $1;
        }
      }
  |
      { $$ = new atom_type_t(atom_type_t::INT, true);
        FILE_NAME($$, @0);
      }
  ;

enum_data_type /* IEEE 1800-2012 A.2.2.1 */
  : K_enum enum_base_type '{' enum_name_list '}'
      { enum_type_t*enum_type = new enum_type_t($2);
	FILE_NAME(enum_type, @1);
	enum_type->names.reset($4);
	pform_put_enum_type_in_scope(enum_type);
	$$ = enum_type;
      }
  ;

enum_name_list
  : enum_name
      { $$ = $1;
      }
  | enum_name_list ',' enum_name
      { std::list<named_pexpr_t>*lst = $1;
	lst->splice(lst->end(), *$3);
	delete $3;
	$$ = lst;
      }
  ;

pos_neg_number
  : number
      { $$ = $1;
      }
  | '-' number
      { verinum tmp = -(*($2));
	*($2) = tmp;
	$$ = $2;
      }
  ;

enum_name
  : IDENTIFIER initializer_opt
      { perm_string name = lex_strings.make($1);
	delete[]$1;
	$$ = make_named_number(@$, name, $2);
      }
  | IDENTIFIER '[' pos_neg_number ']' initializer_opt
      { perm_string name = lex_strings.make($1);
	long count = check_enum_seq_value(@1, $3, false);
	$$ = make_named_numbers(@$, name, 0, count-1, $5);
	delete[]$1;
	delete $3;
      }
  | IDENTIFIER '[' pos_neg_number ':' pos_neg_number ']' initializer_opt
      { perm_string name = lex_strings.make($1);
	$$ = make_named_numbers(@$, name, check_enum_seq_value(@1, $3, true),
	                                  check_enum_seq_value(@1, $5, true), $7);
	delete[]$1;
	delete $3;
	delete $5;
      }
  ;

/* `signed` and `unsigned` are only valid if preceded by `packed` */
packed_signing /* IEEE 1800-2012 A.2.2.1 */
  : K_packed unsigned_signed_opt
      { $$.packed_flag = true;
        $$.signed_flag = $2;
      }
  |
      { $$.packed_flag = false;
        $$.signed_flag = false;
      }
  ;

struct_data_type /* IEEE 1800-2012 A.2.2.1 */
  : K_struct packed_signing '{' struct_union_member_list '}'
      { struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = $2.packed_flag;
	tmp->signed_flag = $2.signed_flag;
	tmp->union_flag = false;
	tmp->members .reset($4);
	$$ = tmp;
      }
  | K_union packed_signing '{' struct_union_member_list '}'
      { struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = $2.packed_flag;
	tmp->signed_flag = $2.signed_flag;
	tmp->union_flag = true;
	tmp->members .reset($4);
	$$ = tmp;
      }
  /* IEEE 1800-2023 7.3.1: soft packed unions allow different member
     widths, and `packed` is optional when `soft` is present. */
  | K_union K_soft packed_signing '{' struct_union_member_list '}'
      { struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = true;
	tmp->signed_flag = $3.signed_flag;
	tmp->union_flag = true;
	tmp->soft_flag = true;
	tmp->members .reset($5);
	$$ = tmp;
      }
  /* Tagged union â€” IEEE 1800-2017 Â§7.3.2.  Currently parses and lowers to
     a regular union; tag values and pattern-matching are not enforced.
     Without this rule, real testbenches that use `union tagged { ... }`
     fail with a syntax error. */
  | K_union K_tagged packed_signing '{' struct_union_member_list '}'
      { struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = $3.packed_flag;
	tmp->signed_flag = $3.signed_flag;
	tmp->union_flag = true;
	tmp->tagged_flag = true;
	tmp->members .reset($5);
	$$ = tmp;
      }
  | K_union K_tagged packed_signing '{' error '}'
      { yyerror(@4, "warning: tagged-union member list parse failure; treating as empty.");
	yyerrok;
	struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = $3.packed_flag;
	tmp->signed_flag = $3.signed_flag;
	tmp->union_flag = true;
	tmp->tagged_flag = true;
	$$ = tmp;
      }
  | K_struct packed_signing '{' error '}'
      { yyerror(@3, "error: Errors in struct member list.");
	yyerrok;
	struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = $2.packed_flag;
	tmp->signed_flag = $2.signed_flag;
	tmp->union_flag = false;
	$$ = tmp;
      }
  | K_union packed_signing '{' error '}'
      { yyerror(@3, "error: Errors in union member list.");
	yyerrok;
	struct_type_t*tmp = new struct_type_t;
	FILE_NAME(tmp, @1);
	tmp->packed_flag = $2.packed_flag;
	tmp->signed_flag = $2.signed_flag;
	tmp->union_flag = true;
	$$ = tmp;
      }
  ;

  /* This is an implementation of the rule snippet:
       struct_union_member { struct_union_member }
     that is used in the rule matching struct and union types
     in IEEE 1800-2012 A.2.2.1. */
struct_union_member_list
  : struct_union_member_list struct_union_member
      { std::list<struct_member_t*>*tmp = $1;
	if ($2) tmp->push_back($2);
	$$ = tmp;
      }
  | struct_union_member
      { std::list<struct_member_t*>*tmp = new std::list<struct_member_t*>;
	if ($1) tmp->push_back($1);
	$$ = tmp;
      }
  ;

struct_union_member /* IEEE 1800-2012 A.2.2.1 */
  : attribute_list_opt random_qualifier_opt data_type list_of_variable_decl_assignments ';'
      { struct_member_t*tmp = new struct_member_t;
	FILE_NAME(tmp, @3);
	tmp->qualifier = $2;
	tmp->type  .reset($3);
	tmp->names .reset($4);
	$$ = tmp;
      }
  /* R20 (roadmap): a `union tagged` member may be declared with type
     `void`, IEEE 1800-2017 7.3.2 -- a tag that carries no payload
     value, e.g. `union tagged { void Inv; int Valid; }`. The `void`
     keyword is not a data_type (it is only otherwise legal as a
     function return type), so it needs its own struct_union_member
     alternative. Legality of `void` outside a tagged union is
     checked at elaboration (struct_type_t::elaborate_type_raw),
     where the union/tagged context is known. */
  | attribute_list_opt random_qualifier_opt K_void list_of_variable_decl_assignments ';'
      { struct_member_t*tmp = new struct_member_t;
	FILE_NAME(tmp, @3);
	tmp->qualifier = $2;
	void_type_t*vtype = new void_type_t;
	FILE_NAME(vtype, @3);
	tmp->type  .reset(vtype);
	tmp->names .reset($4);
	$$ = tmp;
      }
  | attribute_list_opt random_qualifier_opt IDENTIFIER list_of_variable_decl_assignments ';'
      { struct_member_t*tmp = nullptr;
	typedef_t*type = pform_test_type_identifier(@3, $3);
	if (type) {
	      tmp = new struct_member_t;
	      FILE_NAME(tmp, @3);
	      tmp->qualifier = $2;
	      tmp->type.reset(pform_make_type_reference(@3, type));
	      tmp->names.reset($4);
	} else {
	      yyerror(@3, "error: %s doesn't name a type.", $3);
	      delete $4;
	}
	delete[]$3;
	$$ = tmp;
      }
  | error ';'
      { yyerror(@2, "error: Error in struct/union member.");
	yyerrok;
	$$ = 0;
      }
  ;

case_item
  : expression_list_proper ':' statement_or_null
      { PCase::Item*tmp = new PCase::Item;
	tmp->expr = *$1;
	tmp->stat = $3;
	delete $1;
	$$ = tmp;
      }
  | K_default ':' statement_or_null
      { PCase::Item*tmp = new PCase::Item;
	tmp->stat = $3;
	$$ = tmp;
      }
  | K_default  statement_or_null
      { PCase::Item*tmp = new PCase::Item;
	tmp->stat = $2;
	$$ = tmp;
      }
  | error ':' statement_or_null
      { yyerror(@2, "error: Incomprehensible case expression.");
	yyerrok;
	$$ = 0;
      }
  ;

case_items
  : case_items case_item

      { if ($2) $1->push_back($2);
	$$ = $1;
      }
  | case_item
      { $$ = new std::vector<PCase::Item*>;
	if ($1) $$->push_back($1);
      }
  ;

/* IEEE 1800-2017 12.5.4 uses the same open-value-range list as the
   `inside` operator for each `case ... inside` item. Keep this grammar
   separate from ordinary case_item: expression_list_proper and
   inside_range_list otherwise describe the same value-only prefix and add
   avoidable parser conflicts. */
case_inside_item
  : inside_range_list ':' statement_or_null
      { PCase::Item*tmp = new PCase::Item;
	tmp->inside_ranges.splice(tmp->inside_ranges.end(), *$1);
	delete $1;
	tmp->stat = $3;
	$$ = tmp;
      }
  | K_default ':' statement_or_null
      { PCase::Item*tmp = new PCase::Item;
	tmp->stat = $3;
	$$ = tmp;
      }
  | K_default statement_or_null
      { PCase::Item*tmp = new PCase::Item;
	tmp->stat = $2;
	$$ = tmp;
      }
  | error ':' statement_or_null
      { yyerror(@2, "error: Incomprehensible case-inside expression.");
	yyerrok;
	$$ = 0;
      }
  ;

case_inside_items
  : case_inside_items case_inside_item
      { if ($2) $1->push_back($2);
	$$ = $1;
      }
  | case_inside_item
      { $$ = new std::vector<PCase::Item*>;
	if ($1) $$->push_back($1);
      }
  ;

  /* IEEE 1800-2017 12.6 patterns. A leading dot declares a pattern
     variable, `.*` is the wildcard pattern, tagged patterns select a union
     member, and an assignment-pattern-shaped list recursively matches a
     structure. Constant patterns retain the ordinary expression node so type
     coercion and constant-expression checking happen in the matched leaf's
     context. */
match_pattern
  : '(' match_pattern ')'
      { $$ = $2; }
  | '.' IDENTIFIER
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::VARIABLE);
	tmp->name(lex_strings.make($2));
	FILE_NAME(tmp, @1);
	delete[] $2;
	$$ = tmp;
      }
  | K_DOTSTAR
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::WILDCARD);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_tagged IDENTIFIER
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::TAGGED);
	tmp->name(lex_strings.make($2));
	FILE_NAME(tmp, @1);
	delete[] $2;
	$$ = tmp;
      }
  | K_tagged IDENTIFIER match_pattern
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::TAGGED);
	tmp->name(lex_strings.make($2));
	std::vector<PMatchPattern*>*children =
	      new std::vector<PMatchPattern*>(1, $3);
	tmp->children(children);
	FILE_NAME(tmp, @1);
	delete[] $2;
	$$ = tmp;
      }
  | K_LP match_pattern_list '}'
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::STRUCTURE);
	tmp->children($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | number
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::CONSTANT);
	PENumber*value = new PENumber($1);
	FILE_NAME(value, @1);
	tmp->expression(value);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | STRING
      { PMatchPattern*tmp = new PMatchPattern(PMatchPattern::CONSTANT);
	PEString*value = new PEString($1);
	FILE_NAME(value, @1);
	tmp->expression(value);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

/* Structure patterns use the same positional or named member forms as
   assignment patterns, but their members are recursively matched. */
match_pattern_item
  : match_pattern
      { $$ = $1; }
  | IDENTIFIER ':' match_pattern
      { $3->member_name(lex_strings.make($1));
        delete[] $1;
        $$ = $3;
      }
  ;

match_pattern_list
  : match_pattern_item
      { $$ = new std::vector<PMatchPattern*>(1, $1); }
  | match_pattern_list ',' match_pattern_item
      { $1->push_back($3); $$ = $1; }
  ;

case_matches_item
  : match_pattern
      <case_match_item_scope>{ $$ = pform_start_case_match_item(@1, $1); }
	case_matches_filter_opt ':' statement_or_null
      { PCaseMatches::Item*it = new PCaseMatches::Item;
	assert($2->active);
	PBlock*block = $2->block;
	$2->block = nullptr;
	$2->active = false;
	pform_destroy_case_match_item($2);
	assert(pform_peek_scope() == block);
	it->pattern = $1;
	it->has_filter = $3 != nullptr;
	Statement*body = $5;
	if ($3) {
	      PCondit*guard = new PCondit($3, body, nullptr);
	      FILE_NAME(guard, @3);
	      body = guard;
	}
	it->stat = pform_pattern_finish_scope(
	      @1, block, body, current_case_match_subjects.top(), $1, true);
	$$ = it;
      }
  | K_default ':' statement_or_null
      { PCaseMatches::Item*it = new PCaseMatches::Item;
	it->is_default = true;
	it->stat = $3;
	$$ = it;
      }
  | K_default statement_or_null
      { PCaseMatches::Item*it = new PCaseMatches::Item;
	it->is_default = true;
	it->stat = $2;
	$$ = it;
      }
  ;

case_matches_filter_opt
  : %empty
      { $$ = nullptr; }
  | K_TAND expression
      { $$ = $2; }
  ;

case_matches_items
  : case_matches_items case_matches_item
      { $1->push_back($2);
	$$ = $1;
      }
  | case_matches_item
      { $$ = new std::vector<PCaseMatches::Item*>(1, $1);
      }
  ;

/* Shift the delimiter in the shared rule. Reducing a bare expression to
   pattern_subject on K_matches would compete with completing a binary
   expression on that same lookahead. */
pattern_subject
  : expression K_matches
      { @$ = @2; $$ = $1; }
  ;

/* A conditional statement's true arm owns the pattern variables. Push its
   implicit block as soon as the predicate is complete, before parsing the
   statement, and pop it before an optional else arm is parsed. */
pattern_condition
  : pattern_subject match_pattern
      { $$ = pform_statement_match(@1, $1, $2); }
  ;

/* IEEE 1800-2017/2023 12.4 cond_predicate: clauses joined by &&&. A pattern
   clause's scope stays open for the later clauses and the true arm. */
tand_clause
  : expression %prec COND_TAND_PREC
      { $$ = pform_boolean_clause($1); }
  | pattern_condition %prec COND_TAND_PREC
      { $$ = $1; }
  ;

tand_chain
  : expression K_TAND tand_clause
      { pform_requires_sv(@2, "&&& in a conditional predicate");
	$$ = new std::vector<cond_clause_t*>;
	$$->push_back(pform_boolean_clause($1)); $$->push_back($3); }
  | pattern_condition K_TAND tand_clause
      { $$ = new std::vector<cond_clause_t*>;
	$$->push_back($1); $$->push_back($3); }
  | tand_chain K_TAND tand_clause
      { $1->push_back($3); $$ = $1; }
  ;

scoped_conditional_head
  : tand_chain '?'
      { $$ = $1; @$ = @2; }
  | pattern_condition '?'
      { $$ = new std::vector<cond_clause_t*>(1, $1); @$ = @2; }
  ;

tand_if_prefix
  : K_if '(' tand_chain ')' statement_or_null
      { $$ = pform_make_tand_if(@1, $3, $5); }
  ;

pattern_if_prefix
  : K_if '(' pattern_condition ')' statement_or_null
      { cond_clause_t*clause = $3;
	assert(clause && clause->scope && clause->block);
	PEMatches*condition = dynamic_cast<PEMatches*>(clause->cond);
	assert(condition);
	PBlock*block = clause->block;
	Statement*if_true = pform_pattern_finish_scope(
	      @1, block, $5, condition->subject(), condition->pattern(), true);
	pform_release_pattern_scope(clause->scope);
	clause->scope = nullptr;
	clause->block = nullptr;
	clause->cond = nullptr;
	delete clause;
	PCondit*tmp = new PCondit(condition, if_true, nullptr);
	tmp->parsed_if_statement();
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

charge_strength
  : '(' K_small ')'  { pform_set_charge_strength(IVL_DR_SMALL); }
  | '(' K_medium ')' { pform_set_charge_strength(IVL_DR_MEDIUM); }
  | '(' K_large ')'  { pform_set_charge_strength(IVL_DR_LARGE); }
  ;

defparam_assign
  : hierarchy_identifier '=' expression
      { pform_set_defparam(*$1, $3);
	delete $1;
      }
  ;

defparam_assign_list
  : defparam_assign
  | dimensions defparam_assign
      { yyerror(@1, "error: defparam may not include a range.");
	delete $1;
      }
  | defparam_assign_list ',' defparam_assign
  ;

/* Legacy UVM uses #setting.offset without the IEEE-required parentheses.
   Keep this dotted-name extension separate from general delay expressions. */
delay_member_identifier
  : IDENTIFIER '.' IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	$$->push_back(name_component_t(lex_strings.make($3)));
	delete[]$1;
	delete[]$3;
      }
  | delay_member_identifier '.' IDENTIFIER
      { $$ = $1;
	$$->push_back(name_component_t(lex_strings.make($3)));
	delete[]$3;
      }
  ;

delay1
  : '#' delay_value_simple
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($2);
	$$ = tmp;
      }
  | '#' delay_member_identifier
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	PEIdent*expr = new PEIdent(*$2, @2.lexical_pos);
	FILE_NAME(expr, @2);
	if (!gn_icarus_misc_flag)
	      yyerror(@2, "error: Unparenthesized member delay is an Icarus "
		      "Verilog extension. Use parentheses or -gicarus-misc.");
	tmp->push_back(expr);
	delete $2;
	$$ = tmp;
      }
  | '#' K_1step
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back(pform_one_step_delay_(@2));
	$$ = tmp;
      }
  | '#' '(' delay_value ')'
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($3);
	$$ = tmp;
      }
  ;

delay1_opt
  : delay1 { $$ = $1; }
  |        { $$ = nullptr; }
  ;

delay3
  : '#' delay_value_simple
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($2);
	$$ = tmp;
      }
  | '#' K_1step
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back(pform_one_step_delay_(@2));
	$$ = tmp;
      }
  | '#' '(' delay_value ')'
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($3);
	$$ = tmp;
      }
  | '#' '(' delay_value ',' delay_value ')'
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($3);
	tmp->push_back($5);
	$$ = tmp;
      }
  | '#' '(' delay_value ',' delay_value ',' delay_value ')'
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($3);
	tmp->push_back($5);
	tmp->push_back($7);
	$$ = tmp;
      }
  ;

delay3_opt
  : delay3 { $$ = $1; }
  |        { $$ = 0; }
  ;

delay_value_list
  : delay_value
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | delay_value_list ',' delay_value
      { std::list<PExpr*>*tmp = $1;
	tmp->push_back($3);
	$$ = tmp;
      }
  ;

delay_value
  : expression
      { PExpr*tmp = $1;
	$$ = tmp;
      }
  | expression ':' expression ':' expression
      { $$ = pform_select_mtm_expr($1, $3, $5); }
  ;

path_delay_expr
  : expression
      { $$ = $1; }
  | expression ':' expression ':' expression
      { $$ = pform_select_mtm_expr($1, $3, $5); }
  ;


delay_value_simple
  : DEC_NUMBER
      { verinum*tmp = $1;
	if (tmp == 0) {
	      yyerror(@1, "internal error: decimal delay.");
	      $$ = 0;
	} else {
	      $$ = new PENumber(tmp);
	      FILE_NAME($$, @1);
	}
	based_size = 0;
      }
  | REALTIME
      { verireal*tmp = $1;
	if (tmp == 0) {
	      yyerror(@1, "internal error: real time delay.");
	      $$ = 0;
	} else {
	      $$ = new PEFNumber(tmp);
	      FILE_NAME($$, @1);
	}
      }
  | IDENTIFIER
      { PEIdent*tmp = new PEIdent(lex_strings.make($1), @1.lexical_pos);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete[]$1;
      }
  | TIME_LITERAL
      { int unit;

	based_size = 0;
	$$         = 0;
	if ($1 == 0 || !get_time_unit($1, unit))
	      yyerror(@1, "internal error: time literal delay.");
	else {
#ifdef __FreeBSD__
		// Using raw pow() in FreeBSD gives a value that is off by one and this causes
		// rounding issues later, so for now use powl() to get the correct result.
	      long double ldp = powl(10.0, (long double)(unit - pform_get_timeunit()));
	      double p = (double) ldp;
#else
	      double p = pow(10.0, (double)(unit - pform_get_timeunit()));
#endif
	      double time = atof($1) * p;

	      verireal *v = new verireal(time);
	      $$ = new PEFNumber(v);
	      FILE_NAME($$, @1);
	}
      }
  ;

  /* The discipline and nature declarations used to take no ';' after
     the identifier. The 2.3 LRM adds the ';', but since there are
     programs written to the 2.1 and 2.2 standard that don't, we
     choose to make the ';' optional in this context. */
optional_semicolon : ';' | ;

discipline_declaration
  : K_discipline IDENTIFIER optional_semicolon
      { pform_start_discipline($2); }
    discipline_items K_enddiscipline
      { pform_end_discipline(@1); delete[] $2; }
  ;

discipline_items
  : discipline_items discipline_item
  | discipline_item
  ;

discipline_item
  : K_domain K_discrete ';'
      { pform_discipline_domain(@1, IVL_DIS_DISCRETE); }
  | K_domain K_continuous ';'
      { pform_discipline_domain(@1, IVL_DIS_CONTINUOUS); }
  | K_potential IDENTIFIER ';'
      { pform_discipline_potential(@1, $2); delete[] $2; }
  | K_flow IDENTIFIER ';'
      { pform_discipline_flow(@1, $2); delete[] $2; }
  ;

nature_declaration
  : K_nature IDENTIFIER optional_semicolon
      { pform_start_nature($2); }
    nature_items
    K_endnature
      { pform_end_nature(@1); delete[] $2; }
  ;

nature_items
  : nature_items nature_item
  | nature_item
  ;

nature_item
  : K_units '=' STRING ';'
      { delete[] $3; }
  | K_abstol '=' expression ';'
  | K_access '=' IDENTIFIER ';'
      { pform_nature_access(@1, $3); delete[] $3; }
  | K_idt_nature '=' IDENTIFIER ';'
      { delete[] $3; }
  | K_ddt_nature '=' IDENTIFIER ';'
      { delete[] $3; }
  ;

  /* SystemVerilog checker declarations use the module-like scope and
     instantiation machinery, with their own grammar production so they can
     appear in all scopes permitted by IEEE 1800-2017/2023 17.2. */

config_declaration
  : K_config IDENTIFIER ';'
      { pform_config_start(@1, $2); }
    config_localparams
    K_design lib_cell_identifiers ';'
    list_of_config_rule_statements
    K_endconfig label_opt
      { pform_config_end(@1, $2);
	check_end_label(@11, "config", $2, $11);
	delete[] $2;
      }
  | K_config error K_endconfig
      { yyerror(@1, "error: Invalid config declaration.");
	pform_config_end(@1, 0);
	yyerrok;
      }
  ;

  /* IEEE 1800 33.4.3: a config may declare localparams ahead of its design
     statement. pform_set_parameter() hands them to the config. */
config_localparams
  : /* empty */
  | config_localparams localparam param_type parameter_assign_list ';'
  ;

lib_cell_identifiers
  : /* The design statement is checked when the config is complete. */
  | lib_cell_identifiers lib_cell_id
      { pform_config_design(@2, $2); }
  ;

list_of_config_rule_statements
  : /* config rules are optional. */
  | list_of_config_rule_statements config_rule_statement
  ;

config_rule_statement
  : K_default K_liblist list_of_libraries ';'
      { pform_config_rule(@1, PConfig::rule_t::DEFAULT, 0, 0, $3); }
  | K_default K_use config_use ';'
      { yyerror(@1, "error: The default clause of a config cannot have a "
		    "use clause (IEEE 1800 33.4.1.2).");
      }
  | K_instance hierarchy_identifier K_liblist list_of_libraries ';'
      { pform_config_rule(@1, PConfig::rule_t::INSTANCE, $2, 0, $4); }
  | K_instance hierarchy_identifier K_use config_use ';'
      { pform_config_rule(@1, PConfig::rule_t::INSTANCE, $2, 0, 0); }
  | K_cell lib_cell_id K_liblist list_of_libraries ';'
      { pform_config_rule(@1, PConfig::rule_t::CELL, 0, $2, $4); }
  | K_cell lib_cell_id K_use config_use ';'
      { pform_config_rule(@1, PConfig::rule_t::CELL, 0, $2, 0); }
  ;

  /* The use clause is kept for the pform_config_rule() call that follows. */
config_use
  : lib_cell_id opt_config
      { pform_config_use($1, false, 0, $2); }
  | config_params opt_config
      { pform_config_use(0, true, $1, $2); }
  | lib_cell_id config_params opt_config
      { pform_config_use($1, true, $2, $3); }
  ;

  /* #() sets every parameter back to its default (33.4.3). */
config_params
  : '#' '(' ')'
      { $$ = new std::list<named_pexpr_t>; }
  | '#' '(' parameter_value_byname_list ')'
      { $$ = $3; }
  | '#' '(' expression_list_proper ')'
      { yyerror(@1, "error: A config cannot use positional parameter "
		    "notation (IEEE 1800 33.4.3).");
	delete $3;
	$$ = new std::list<named_pexpr_t>;
      }
  ;

opt_config
  : /* The use clause takes an optional :config. */
      { $$ = false; }
  | ':' K_config
      { $$ = true; }
  ;

lib_cell_id
  : IDENTIFIER
      { $$ = new std::list<perm_string>;
	$$->push_back(lex_strings.make($1));
	delete[] $1;
      }
  | IDENTIFIER '.' IDENTIFIER
      { $$ = new std::list<perm_string>;
	$$->push_back(lex_strings.make($1));
	$$->push_back(lex_strings.make($3));
	delete[] $1;
	delete[] $3;
      }
  /* IEEE 1800-2017/2023 33.4.1: a config cell name may spell a cell
     whose name a previously declared interface also uses; the lexer
     then reports TYPE_IDENTIFIER. */
  | TYPE_IDENTIFIER
      { $$ = new std::list<perm_string>;
	$$->push_back(lex_strings.make($1.text));
	delete[] $1.text;
      }
  | IDENTIFIER '.' TYPE_IDENTIFIER
      { $$ = new std::list<perm_string>;
	$$->push_back(lex_strings.make($1));
	$$->push_back(lex_strings.make($3.text));
	delete[] $1;
	delete[] $3.text;
      }
  ;

list_of_libraries
  : /* An empty list stands for the library of the parent cell. */
      { $$ = new std::list<perm_string>; }
  | list_of_libraries IDENTIFIER
      { $$ = $1;
	$$->push_back(lex_strings.make($2));
	delete[] $2;
      }
  ;

drive_strength
  : '(' dr_strength0 ',' dr_strength1 ')'
      { $$.str0 = $2.str0;
	$$.str1 = $4.str1;
	$$.specified = true;
      }
  | '(' dr_strength1 ',' dr_strength0 ')'
      { $$.str0 = $4.str0;
	$$.str1 = $2.str1;
	$$.specified = true;
      }
  | '(' dr_strength0 ',' K_highz1 ')'
      { $$.str0 = $2.str0;
	$$.str1 = IVL_DR_HiZ;
	$$.specified = true;
      }
  | '(' dr_strength1 ',' K_highz0 ')'
      { $$.str0 = IVL_DR_HiZ;
	$$.str1 = $2.str1;
	$$.specified = true;
      }
  | '(' K_highz1 ',' dr_strength0 ')'
      { $$.str0 = $4.str0;
	$$.str1 = IVL_DR_HiZ;
	$$.specified = true;
      }
  | '(' K_highz0 ',' dr_strength1 ')'
      { $$.str0 = IVL_DR_HiZ;
	$$.str1 = $4.str1;
	$$.specified = true;
      }
  ;

drive_strength_opt
  : drive_strength
      { $$ = $1; }
  |
      { $$.str0 = IVL_DR_STRONG; $$.str1 = IVL_DR_STRONG;
	$$.specified = false; }
  ;

dr_strength0
  : K_supply0 { $$.str0 = IVL_DR_SUPPLY; }
  | K_strong0 { $$.str0 = IVL_DR_STRONG; }
  | K_pull0   { $$.str0 = IVL_DR_PULL; }
  | K_weak0   { $$.str0 = IVL_DR_WEAK; }
  ;

dr_strength1
  : K_supply1 { $$.str1 = IVL_DR_SUPPLY; }
  | K_strong1 { $$.str1 = IVL_DR_STRONG; }
  | K_pull1   { $$.str1 = IVL_DR_PULL; }
  | K_weak1   { $$.str1 = IVL_DR_WEAK; }
  ;

clocking_event_opt /* */
  : event_control { $$ = $1; }
  | %prec sva_decl_expr_start { $$ = nullptr; }
  ;

event_control /* A.K.A. clocking_event */
  : '@' hierarchy_identifier
      { PEIdent*tmpi = pform_new_ident(@2, *$2);
	FILE_NAME(tmpi, @2);
	PEEvent*tmpe = new PEEvent(PEEvent::ANYEDGE, tmpi);
	PEventStatement*tmps = new PEventStatement(tmpe);
	FILE_NAME(tmps, @1);
	$$ = tmps;
	delete $2;
      }
  | '@' SYSTEM_IDENTIFIER
      { /* IEEE 1800-2017 16.5.2 uses `@$global_clock` as a clocking
	   event in a concurrent assertion. Keep the bare system-identifier
	   form specific to that event; ordinary system functions still need
	   to be part of a parenthesized event expression. */
	if (strcmp($2, "$global_clock") != 0) {
	  yyerror(@2, "error: only $global_clock may be used as an unparenthesized system clocking event.");
	}
	PECallFunction*tmpi = new PECallFunction(lex_strings.make($2));
	FILE_NAME(tmpi, @2);
	PEEvent*tmpe = new PEEvent(PEEvent::ANYEDGE, tmpi);
	PEventStatement*tmps = new PEventStatement(tmpe);
	FILE_NAME(tmps, @1);
	$$ = tmps;
	delete[] $2;
      }
  | '@' '(' event_expression_list ')'
      { PEventStatement*tmp = new PEventStatement(*$3);
	FILE_NAME(tmp, @1);
	delete $3;
	$$ = tmp;
      }
  | '@' '(' error ')'
      { yyerror(@1, "error: Malformed event control expression.");
	$$ = 0;
      }
  ;

event_expression_list
  : event_expression
      { $$ = new std::vector<PEEvent*>(1, $1);
      }
  | event_expression_list K_or event_expression
      { $1->push_back($3);
	$$ = $1;
      }
  | event_expression_list ',' event_expression
      { $1->push_back($3);
	$$ = $1;
      }
  ;

wait_order_event_list
  : hierarchy_identifier
      { PEIdent*id = new PEIdent(*$1, @1.lexical_pos);
	FILE_NAME(id, @1);
	PEEvent*event = new PEEvent(PEEvent::ANYEDGE, id);
	FILE_NAME(event, @1);
	$$ = new std::vector<PEEvent*>(1, event);
	delete $1;
      }
  | wait_order_event_list ',' hierarchy_identifier
      { PEIdent*id = new PEIdent(*$3, @3.lexical_pos);
	FILE_NAME(id, @3);
	PEEvent*event = new PEEvent(PEEvent::ANYEDGE, id);
	FILE_NAME(event, @3);
	$1->push_back(event);
	$$ = $1;
	delete $3;
      }
  ;

event_expression
  : explicit_event_expression
  | expression
      { PEEvent*tmp = new PEEvent(PEEvent::ANYEDGE, $1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

explicit_event_expression
  : K_posedge expression K_iff expression
      { PEEvent*tmp = new PEEvent(PEEvent::POSEDGE, $2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	pform_requires_sv(@3, "Conditional event expression");
      }
  | K_negedge expression K_iff expression
      { PEEvent*tmp = new PEEvent(PEEvent::NEGEDGE, $2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	pform_requires_sv(@3, "Conditional event expression");
      }
  | K_edge expression K_iff expression
      { PEEvent*tmp = new PEEvent(PEEvent::EDGE, $2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	pform_requires_sv(@1, "Edge event");
	pform_requires_sv(@3, "Conditional event expression");
      }
  | expression K_iff expression
      { PEEvent*tmp = new PEEvent(PEEvent::ANYEDGE, $1, $3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	pform_requires_sv(@2, "Conditional event expression");
      }
  | K_posedge expression
      { PEEvent*tmp = new PEEvent(PEEvent::POSEDGE, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_negedge expression
      { PEEvent*tmp = new PEEvent(PEEvent::NEGEDGE, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_edge expression
      { PEEvent*tmp = new PEEvent(PEEvent::EDGE, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	pform_requires_sv(@1, "Edge event");
      }
  ;

/* IEEE 1800-2017/2023 19.3: a block event expression names the beginning
   or end of a block, task, function, or class method. Keep these distinct
   from ordinary signal events; the covergroup elaborator binds the named
   subroutine completion to its sampling action. */
block_event_expression_list
  : block_event_expression
      { $$ = new std::vector<PEEvent*>(1, $1); }
  | block_event_expression_list K_or block_event_expression
      { $1->push_back($3); $$ = $1; }
  ;

block_event_expression
  : K_begin hierarchy_identifier
      { PEIdent*id = new PEIdent(*$2, @2.lexical_pos);
	FILE_NAME(id, @2);
	PEEvent*tmp = new PEEvent(PEEvent::BLOCK_BEGIN, id);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  | K_end hierarchy_identifier
      { PEIdent*id = new PEIdent(*$2, @2.lexical_pos);
	FILE_NAME(id, @2);
	PEEvent*tmp = new PEEvent(PEEvent::BLOCK_END, id);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  /* IEEE 1800-2017/2023 19.3: a block event may name the beginning or
     end of a class method (`@@(begin C::m)', `@@(end C::m)'). Keep the
     class qualifier as a leading path component; the covergroup
     elaborator resolves the method and checks access and staticness. */
  | K_begin class_scope IDENTIFIER
      { PEIdent*id = pform_make_block_event_method_ident(@1, $2, $3);
	PEEvent*tmp = new PEEvent(PEEvent::BLOCK_BEGIN, id);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_end class_scope IDENTIFIER
      { PEIdent*id = pform_make_block_event_method_ident(@1, $2, $3);
	PEEvent*tmp = new PEEvent(PEEvent::BLOCK_END, id);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

  /* A branch probe expression applies a probe function (potential or
     flow) to a branch. The branch may be implicit as a pair of nets
     or explicit as a named branch. Elaboration will check that the
     function name really is a nature attribute identifier. */
branch_probe_expression
  : IDENTIFIER '(' IDENTIFIER ',' IDENTIFIER ')'
      { $$ = pform_make_branch_probe_expression(@1, $1, $3, $5); }
  | IDENTIFIER '(' IDENTIFIER ')'
      { $$ = pform_make_branch_probe_expression(@1, $1, $3); }
  ;

expression
  : expr_primary_or_typename
      { $$ = $1; }
  | inc_or_dec_expression
      { $$ = $1; }
  | inside_expression
      { $$ = $1; }
  | '+' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('+', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '-' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('-', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '~' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('~', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '&' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('&', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '!' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('!', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '|' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('|', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '^' attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('^', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '~' '&' attribute_list_opt expr_primary %prec UNARY_PREC
      { yyerror(@1, "error: '~' '&'  is not a valid expression. "
		"Please use operator '~&' instead.");
	$$ = 0;
      }
  | '~' '|' attribute_list_opt expr_primary %prec UNARY_PREC
      { yyerror(@1, "error: '~' '|'  is not a valid expression. "
		"Please use operator '~|' instead.");
	$$ = 0;
      }
  | '~' '^' attribute_list_opt expr_primary %prec UNARY_PREC
      { yyerror(@1, "error: '~' '^'  is not a valid expression. "
		"Please use operator '~^' instead.");
	$$ = 0;
      }
  | K_NAND attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('A', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | K_NOR attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('N', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | K_NXOR attribute_list_opt expr_primary %prec UNARY_PREC
      { PEUnary*tmp = new PEUnary('X', $3);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  /* `!&{a, b}': IEEE 1800-2017 A.8.3 applies a unary operator only to a
     primary, so a reduction operand needs parentheses. Commercial tools
     accept the chain (OpenTitan keymgr scoreboard); accept it only under
     -gcommercial-unsafe. */
  | '!' attribute_list_opt '&' attribute_list_opt expr_primary %prec UNARY_PREC
      { $$ = pform_unsafe_unary_chain(@1, '!', '&', $5); }
  | '!' attribute_list_opt '|' attribute_list_opt expr_primary %prec UNARY_PREC
      { $$ = pform_unsafe_unary_chain(@1, '!', '|', $5); }
  | '!' attribute_list_opt '^' attribute_list_opt expr_primary %prec UNARY_PREC
      { $$ = pform_unsafe_unary_chain(@1, '!', '^', $5); }
  | '!' error %prec UNARY_PREC
      { yyerror(@1, "error: Operand of unary ! "
		"is not a primary expression.");
	$$ = 0;
      }
  | '^' error %prec UNARY_PREC
      { yyerror(@1, "error: Operand of reduction ^ "
		"is not a primary expression.");
	$$ = 0;
      }
  | expression '^' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('^', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_POW attribute_list_opt expression
      { PEBinary*tmp = new PEBPower('p', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '*' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('*', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '/' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('/', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '%' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('%', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '+' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('+', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '-' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('-', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '&' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('&', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '|' attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('|', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_NAND attribute_list_opt expression
      { if (generation_flag >= GN_VER2017 && !gn_commercial_unsafe_flag) {
	      /* Annex A.8.6 lists ~& in unary_operator only, never in
		 binary_operator (IEEE 1800-2017/2023 11.4.8). */
	      yyerror(@2, "error: The binary NAND operator is not a "
			  "SystemVerilog operator (IEEE 1800-2017/2023 "
			  "A.8.6, 11.4.8). Use the unary reduction ~&, or "
			  "-gcommercial-unsafe for the Icarus Verilog extension.");
	      $$ = 0;
	} else if (gn_icarus_misc_flag) {
	      if (gn_commercial_unsafe_flag)
		yywarn(@2, "warning: The binary NAND operator is an "
		       "Icarus Verilog extension; accepted only under "
		       "-gcommercial-unsafe.");
	      PEBinary*tmp = new PEBinary('A', $1, $4);
	      FILE_NAME(tmp, @2);
	      $$ = tmp;
	} else {
	      yyerror(@2, "error: The binary NAND operator "
			  "is an Icarus Verilog extension. "
			  "Use -gicarus-misc to enable it.");
	      $$ = 0;
	}
      }
  | expression K_NOR attribute_list_opt expression
      { if (generation_flag >= GN_VER2017 && !gn_commercial_unsafe_flag) {
	      yyerror(@2, "error: The binary NOR operator is not a "
			  "SystemVerilog operator (IEEE 1800-2017/2023 "
			  "A.8.6, 11.4.8). Use the unary reduction ~|, or "
			  "-gcommercial-unsafe for the Icarus Verilog extension.");
	      $$ = 0;
	} else if (gn_icarus_misc_flag) {
	      if (gn_commercial_unsafe_flag)
		yywarn(@2, "warning: The binary NOR operator is an "
		       "Icarus Verilog extension; accepted only under "
		       "-gcommercial-unsafe.");
	      PEBinary*tmp = new PEBinary('O', $1, $4);
	      FILE_NAME(tmp, @2);
	      $$ = tmp;
	} else {
	      yyerror(@2, "error: The binary NOR operator "
			  "is an Icarus Verilog extension. "
			  "Use -gicarus-misc to enable it.");
	      $$ = 0;
	}
      }
  | expression K_NXOR attribute_list_opt expression
      { PEBinary*tmp = new PEBinary('X', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '<' attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('<', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '>' attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('>', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_LS attribute_list_opt expression
      { PEBinary*tmp = new PEBShift('l', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_RS attribute_list_opt expression
      { PEBinary*tmp = new PEBShift('r', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_RSS attribute_list_opt expression
      { PEBinary*tmp = new PEBShift('R', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_EQ attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('e', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_CEQ attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('E', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_WEQ attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('w', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_LE attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('L', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_GE attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('G', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_NE attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('n', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_CNE attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('N', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_WNE attribute_list_opt expression
      { PEBinary*tmp = new PEBComp('W', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_LOR attribute_list_opt expression
      { PEBinary*tmp = new PEBLogic('o', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_LAND attribute_list_opt expression
      { PEBinary*tmp = new PEBLogic('a', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression K_TRIGGER attribute_list_opt expression
      { PEBinary*tmp = new PEBLogic('q', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }

  | expression K_LEQUIV attribute_list_opt expression
      { PEBinary*tmp = new PEBLogic('Q', $1, $4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expression '?' attribute_list_opt expression ':' expression
      { PETernary*tmp = new PETernary($1, $4, $6);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | scoped_conditional_head attribute_list_opt expression
      <closed_cond_predicate>{
	$$ = pform_finish_cond_predicate(@1, $1);
	$1 = nullptr;
      }
    ':' expression
      { PETernary*tmp = new PETernary($4, $3, $6, true);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | scoped_conditional_head attribute_list_opt error
      { pform_destroy_pattern_clauses($1);
	YYERROR;
      }
  | pattern_condition error
      { cond_clause_t*clause = $1;
	PExpr*result = clause->cond;
	clause->cond = nullptr;
	pform_destroy_pattern_clause(clause);
	$$ = result;
      }
  ;

/* Keep the pattern declarations active only while parsing the consequent;
   its elaborator owns the block through expression lowering. */
expression_opt
  : expression { $$ = $1; }
  | { $$ = nullptr; }
  ;

expr_mintypmax
  : expression
      { $$ = $1; }
  | expression ':' expression ':' expression
      { switch (min_typ_max_flag) {
	    case MIN:
	      $$ = $1;
	      delete $3;
	      delete $5;
	      break;
	    case TYP:
	      delete $1;
	      $$ = $3;
	      delete $5;
	      break;
	    case MAX:
	      delete $1;
	      delete $3;
	      $$ = $5;
	      break;
	}
	if (min_typ_max_warn > 0) {
	      cerr << $$->get_fileline() << ": warning: Choosing ";
	      switch (min_typ_max_flag) {
	          case MIN:
		    cerr << "min";
		    break;
		  case TYP:
		    cerr << "typ";
		    break;
		  case MAX:
		    cerr << "max";
		    break;
	      }
	      cerr << " expression." << endl;
	      min_typ_max_warn -= 1;
	}
      }
  ;

  /* The boolean leaf of a sequence (IEEE 1800-2017 16.7). The bare
     expression path exists as its own
     nonterminal ONLY so that it is DECLARED AFTER `expr_mintypmax'.
     Rule order is what bison uses to break a reduce/reduce tie, and
     inside a property or sequence a parenthesized boolean reaches
     exactly such a tie on the closing ')':

         sva_seq_atom : expression .        (parenthesized SUB-SEQUENCE)
         expr_mintypmax : expression .      (parenthesized EXPRESSION)

     While the sequence reduction was declared first it always won, so
     `(a)' became a sub-sequence and no expression operator could
     follow it -- `(a) && b', `(x == 1) || (y == 2)' and `(a) ? b : c'
     were all syntax errors inside `assert property', even though they
     contain no sequence operators at all. Routing the leaf through
     this later-declared nonterminal hands the tie to expr_mintypmax,
     which is the reading the standard requires for a parenthesized
     boolean.

     Parens that really do hold sequence structure are untouched:
     `(a ##1 b)' and `(a[*3])' cannot reduce to an `expression', so no
     tie arises and the sub-sequence rule is the only one available. */
sva_bool_atom
  : expression %prec sva_group_operand
      { $$ = $1; }
  ;

sva_dist_expr
  : expression K_dist '{' dist_list '}'
      { bool seen_default = false;
        for (auto& item : *$4) {
            if (item.is_default) {
                if (generation_flag < GN_VER2023)
                    yyerror(@2, "error: Default distribution items require IEEE 1800-2023.");
                if (seen_default)
                    yyerror(@2, "error: Multiple default items in a distribution.");
                seen_default = true;
                /* The default range and the explicit ranges cover the
                   entire domain; weights are ignored in assertions. */
                item.is_range = true;
            }
        }
        PEInside*tmp = new PEInside($1, $4, true);
        FILE_NAME(tmp, @2);
        $$ = tmp;
      }
  ;

for_variable_identifier
  : IDENTIFIER
      { $$ = $1; }
  | TYPE_IDENTIFIER
      { $$ = $1.text; }
  ;

/* Keyword-led data types are separated from named types so a comma followed
   by TYPE_IDENTIFIER can be left-factored using the next token (`=' means a
   same-type declarator; another identifier/dimension/scope means a new typed
   declaration). This avoids an epsilon K_var_opt decision in the ambiguous
   LALR state. */
for_keyword_data_type
  : simple_packed_type
      { $$ = $1; }
  | non_integer_type
      { real_type_t*tmp = new real_type_t($1);
	FILE_NAME(tmp, @1);
	$$ = tmp; }
  | enum_data_type dimensions_opt
      { if ($2) {
	      parray_type_t*tmp = new parray_type_t($1, $2);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	} else {
	      $$ = $1;
	} }
  | struct_data_type dimensions_opt
      { if ($2) {
	      parray_type_t*tmp = new parray_type_t($1, $2);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	} else {
	      $$ = $1;
	} }
  | K_string
      { string_type_t*tmp = new string_type_t;
	FILE_NAME(tmp, @1);
	$$ = tmp; }
  | K_virtual virtual_interface_type
      { $$ = $2; }
  ;

/* Keep declaring-for's unknown/forward class spelling local to this
   context. Explicit `var' may prefix the complete ordinary data_type grammar
   without an epsilon production. IEEE 1800-2017/2023 Syntax 12-5 footnote
   14 requires `var' before a type_reference in a variable declaration. */
for_data_type
  : for_keyword_data_type
	{ $$ = $1; }
  | K_var data_type
	{ $$ = $2; }
  | IDENTIFIER
      { $$ = pform_make_for_identifier_type(@1, $1); }
  | K_var IDENTIFIER
      { $$ = pform_make_for_identifier_type(@2, $2); }
  | K_var K_type '(' expression ')'
      { data_type_t*tmp;
	if (PETypename*tn = dynamic_cast<PETypename*>($4))
	      tmp = new type_reference_t(tn->get_type());
	else
	      tmp = new type_reference_t($4);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  ;

/* A typed initializer is kept as a direct terminal-prefix rule. That is
   intentional: in the shared statement state TYPE_IDENTIFIER can also begin
   an lvalue. Hiding it behind an empty K_var_opt makes the LALR parser choose
   the lvalue before it sees the following declarator. */
for_typed_variable_initializer
  : TYPE_IDENTIFIER for_variable_identifier '=' expression
      { typeref_t*type = pform_make_type_reference(@1, $1.type);
	$$ = pform_make_for_variable_declaration(type, $2, $4, @2);
	delete[] $1.text; }
  | TYPE_IDENTIFIER dimensions for_variable_identifier '=' expression
      { typeref_t*base = pform_make_type_reference(@1, $1.type);
	parray_type_t*type = new parray_type_t(base, $2);
	FILE_NAME(type, @1);
	$$ = pform_make_for_variable_declaration(type, $3, $5, @3);
	delete[] $1.text; }
  | TYPE_IDENTIFIER type_parameter_value for_variable_identifier '=' expression
      { typeref_t*type = pform_make_type_reference(@1, $1.type, nullptr, $2);
	$$ = pform_make_for_variable_declaration(type, $3, $5, @3);
	delete[] $1.text; }
  | TYPE_IDENTIFIER type_parameter_value dimensions
    for_variable_identifier '=' expression
      { typeref_t*base = pform_make_type_reference(@1, $1.type, nullptr, $2);
	parray_type_t*type = new parray_type_t(base, $3);
	FILE_NAME(type, @1);
	$$ = pform_make_for_variable_declaration(type, $4, $6, @4);
	delete[] $1.text; }
  | package_type_identifier for_variable_identifier '=' expression
      { typeref_t*type = pform_make_type_reference(@1, $1.type, $1.package, $1.type_args);
	$$ = pform_make_for_variable_declaration(type, $2, $4, @2);
	delete[] $1.text; }
  | package_type_identifier dimensions for_variable_identifier '=' expression
      { typeref_t*base = pform_make_type_reference(@1, $1.type, $1.package, $1.type_args);
	parray_type_t*type = new parray_type_t(base, $2);
	FILE_NAME(type, @1);
	$$ = pform_make_for_variable_declaration(type, $3, $5, @3);
	delete[] $1.text; }
  | TYPE_IDENTIFIER K_SCOPE_RES identifier_name
    for_variable_identifier '=' expression
      { data_type_t*type = make_class_scoped_typeref(@1, @3, $1.type, $3);
	$$ = pform_make_for_variable_declaration(type, $4, $6, @4);
	delete[] $1.text;
	delete[] $3; }
  | TYPE_IDENTIFIER K_SCOPE_RES identifier_name dimensions
    for_variable_identifier '=' expression
      { data_type_t*base = make_class_scoped_typeref(@1, @3, $1.type, $3);
	if (!base) {
	      base = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	      FILE_NAME(base, @1);
	}
	data_type_t*type = new parray_type_t(base, $4);
	FILE_NAME(type, @1);
	$$ = pform_make_for_variable_declaration(type, $5, $7, @5);
	delete[] $1.text;
	delete[] $3; }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES identifier_name
    for_variable_identifier '=' expression
      { data_type_t*type = make_class_scoped_typeref(
	      @1, @4, $1.type, $4, nullptr, $2);
	$$ = pform_make_for_variable_declaration(type, $5, $7, @5);
	delete[] $1.text;
	delete[] $4; }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES identifier_name dimensions
    for_variable_identifier '=' expression
      { data_type_t*base = make_class_scoped_typeref(
	      @1, @4, $1.type, $4, nullptr, $2);
	if (!base) {
	      base = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	      FILE_NAME(base, @1);
	}
	data_type_t*type = new parray_type_t(base, $5);
	FILE_NAME(type, @1);
	$$ = pform_make_for_variable_declaration(type, $6, $8, @6);
	delete[] $1.text;
	delete[] $4; }
  | package_type_identifier K_SCOPE_RES identifier_name
    for_variable_identifier '=' expression
      { data_type_t*type = make_class_scoped_typeref(
	      @1, @3, $1.type, $3, $1.package, $1.type_args);
	$$ = pform_make_for_variable_declaration(type, $4, $6, @4);
	delete[] $1.text;
	delete[] $3; }
  | package_type_identifier K_SCOPE_RES identifier_name dimensions
    for_variable_identifier '=' expression
      { data_type_t*base = make_class_scoped_typeref(
	      @1, @3, $1.type, $3, $1.package, $1.type_args);
	if (!base) {
	      base = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	      FILE_NAME(base, @1);
	}
	data_type_t*type = new parray_type_t(base, $4);
	FILE_NAME(type, @1);
	$$ = pform_make_for_variable_declaration(type, $5, $7, @5);
	delete[] $1.text;
	delete[] $3; }
  | for_data_type for_variable_identifier '=' expression
      { $$ = pform_make_for_variable_declaration($1, $2, $4, @2); }
  ;

/* IEEE 1800-2017/2023 Syntax 12-5. The list always starts with a typed
   declaration. A later comma can either continue that declaration (no type)
   or start another for_variable_declaration with a new type. */
for_var_decl_list
  : for_typed_variable_initializer
      { std::vector<for_var_decl_t>*lst = new std::vector<for_var_decl_t>;
	lst->push_back(*$1);
	delete $1;
	$$ = lst; }
  | for_var_decl_list ',' for_typed_variable_initializer
      { $1->push_back(*$3);
	delete $3;
	$$ = $1; }
  | for_var_decl_list ',' for_variable_identifier '=' expression
      { for_var_decl_t decl;
	decl.type = nullptr;
	decl.name = $3;
	decl.init = $5;
	decl.loc  = @3;
	$1->push_back(decl);
	$$ = $1; }
  ;


  /* Many contexts take a comma separated list of expressions. Null
     expressions can happen anywhere in the list, so there are two
     extra rules in expression_list_with_nuls for parsing and
     installing those nulls.

     The expression_list_proper rules do not allow null items in the
     expression list, so can be used where nul expressions are not allowed. */

expression_list_with_nuls
  : expression_list_with_nuls ',' expression
      { std::list<PExpr*>*tmp = $1;
	if (tmp->empty()) tmp->push_back(0);
	tmp->push_back($3);
	$$ = tmp;
      }
  | expression
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | expression_list_with_nuls ',' '$'
      { pform_requires_sv(@3, "unbounded parameter value");
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @3);
	std::list<PExpr*>*tmp = $1;
	if (tmp->empty()) tmp->push_back(0);
	tmp->push_back(value);
	$$ = tmp;
      }
  | '$'
      { pform_requires_sv(@1, "unbounded parameter value");
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @1);
	std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back(value);
	$$ = tmp;
      }
  |
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	$$ = tmp;
      }
  | expression_list_with_nuls ','
      { std::list<PExpr*>*tmp = $1;
	if (tmp->empty()) tmp->push_back(0);
	tmp->push_back(0);
	$$ = tmp;
      }
  ;

  /* An unguarded disjunction is parsed by the shared sequence grammar.
     Reuse its operands here, committing to an event list only when a
     term has an explicit edge or iff. At this boundary a comma separates
     actual arguments, so only 'or' can extend the list. */
event_actual
  : event_actual_atom
      { $$ = $1 ? new PEEventList(std::move(*$1)) : new PEEventList;
        FILE_NAME($$, @1);
        delete $1; }
  | event_actual_list
      { $$ = $1 ? new PEEventList(std::move(*$1)) : new PEEventList;
        FILE_NAME($$, @1);
        delete $1; }
  ;

event_actual_list
  : event_actual_atom K_or event_actual_operand
      { $$ = pform_sva_join_actual_events($1, $3); }
  | event_actual_list K_or event_actual_operand
      { $$ = pform_sva_join_actual_events($1, $3); }
  | sva_or_operand K_or event_actual_atom
      { $$ = pform_sva_join_actual_events(pform_sva_take_actual_events(@1, $1), $3); }
  | sva_or_has_op K_or event_actual_atom
      { $$ = pform_sva_join_actual_events(pform_sva_take_actual_events(@1, $1), $3); }
  ;

event_actual_operand
  : event_actual_atom
  | sva_or_operand
      { $$ = pform_sva_take_actual_events(@1, $1); }
  ;

event_actual_atom
  : explicit_event_expression
      { $$ = new std::vector<PEEvent*>(1, $1); }
  | '(' event_actual_list ')'
      { $$ = $2; }
  | '(' event_actual_atom ')'
      { $$ = $2; }
  ;

sva_sequence_actual
  : sva_seq_delayed
      { $$ = pform_sva_sequence_actual(@1, $1); }
  | sva_seq_temporal_atom
      { $$ = pform_sva_sequence_actual(@1, $1); }
  ;

sva_property_actual
  : sva_property_operator
      { pform_requires_sv(@1, "Property actual");
        $$ = $1 ? new PESvaActual(PESvaActual::PROPERTY, $1, pform_peek_scope())
                : nullptr;
        if ($$) FILE_NAME($$, @1);
      }
  | sva_iff_actual
      { pform_requires_sv(@1, "Property actual");
        $$ = $1 ? new PESvaActual(PESvaActual::PROPERTY, $1, pform_peek_scope())
                : nullptr;
        if ($$) FILE_NAME($$, @1);
      }
  | sva_comb_actual
      { pform_requires_sv(@1, "Assertion actual");
        $$ = $1 ? new PESvaActual($1->pa ? PESvaActual::PROPERTY : PESvaActual::SEQUENCE,
                                  $1, pform_peek_scope()) : nullptr;
        if ($$) FILE_NAME($$, @1);
      }
  ;

/* A plain left expression followed by iff also starts a conditional
   event actual. Share the prefix so a property can continue from it.
   The lower-precedence implies can then take that property as its left
   operand. */
sva_iff_actual
  : expression K_iff sva_property_term
      { auto*lhs = new sva_property_t;
        lhs->seq = sva_boolean_sequence_($1);
        $$ = pform_sva_prop_compose(@2, sva_property_t::PROP_IFF, lhs, $3);
      }
  | sva_iff_actual K_implies sva_property_term
      { $$ = pform_sva_prop_compose(@2, sva_property_t::PROP_IMPLIES, $1, $3); }
  ;

sva_comb_actual
  : sva_seq_comb
  | sva_grouped_seq_comb
  | sva_grouped_seq_concat
  ;

sva_property_initializer_opt
  : initializer_opt
  | '=' assertion_actual { $$ = $2; }
  ;

assertion_actual
  : event_actual
  | sva_sequence_actual
  | sva_property_actual
  | event_control property_expr
      { sva_property_t*p = pform_sva_apply_property_context(@1, $2, $1, nullptr);
        $$ = pform_sva_property_actual_arg(@$, p); }
  | sva_multiclock_seq
      { $$ = pform_sva_property_actual_arg(@$, $1); }
  | '(' event_control sva_seq_expr ')'
      { sva_property_t*p = new sva_property_t;
        p->seq = $3;
        p->clk_evt = $2;
        p->grouped_clock = true;
        $$ = pform_sva_property_actual_arg(@$, p); }
  ;

argument
  : expression
      { named_pexpr_t *tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = perm_string();
	tmp->parm = $1;
	$$ = tmp;
      }
  | '$'
      { pform_requires_sv(@1, "unbounded parameter value");
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @1);
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @1);
	tmp->name = perm_string();
	tmp->parm = value;
	$$ = tmp;
      }
  | named_expression_opt
      { $$ = $1;
      }
  | '.' IDENTIFIER '(' assertion_actual ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2);
	tmp->parm = $4;
	delete[] $2;
	$$ = tmp;
      }
  | '.' TYPE_IDENTIFIER '(' assertion_actual ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2.text);
	tmp->parm = $4;
	delete[] $2.text;
	$$ = tmp;
      }
  | assertion_actual
      { named_pexpr_t *tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = perm_string();
	tmp->parm = $1;
	$$ = tmp;
      }
  |
      { named_pexpr_t *tmp = new named_pexpr_t;
	tmp->name = perm_string();
	tmp->parm = nullptr;
	$$ = tmp;
      }
  ;

argument_list
 : argument
      { std::list<named_pexpr_t> *expr = new std::list<named_pexpr_t>;
	expr->push_back(*$1);
	delete $1;
	$$ = expr;
      }
 | argument_list ',' argument
      { $1->push_back(*$3);
	delete $3;
	$$ = $1;
      }
 ;

  /* An argument list enclosed in parenthesis. The parser will parse '()' as a
   * argument list with an single empty item. We fix this up once the list
   * parsing is done by replacing it with the empty list.
   */
argument_list_parens
  : '(' argument_list ')'
      { argument_list_fixup($2);
	$$ = $2; }
  ;

  /* A task or function can be invoked with the task/function name followed by
   * an argument list in parenthesis or with just the task/function name by
   * itself. When an argument list is used it might be empty. */
argument_list_parens_opt
  : argument_list_parens
      { $$ = $1; }
  |
      { $$ = new std::list<named_pexpr_t>; }
  ;

/* IEEE 1800-2017 Syntax 7-5 puts attribute instances between an array
   method name and its optional iterator argument.  Keep this call in a
   parse-only carrier until its surrounding context selects expression or
   discarded-result statement semantics. */
attributed_array_method_with_opt
  :
      { $$ = 0; }
  | K_with '(' expression ')'
      { pform_requires_sv(@1, "Method with-clause");
	$$ = $3;
      }
  ;

attributed_array_method_head
  : expr_primary '.' IDENTIFIER attribute_instance_list
      { pform_attr_method_call_t*tmp = new pform_attr_method_call_t;
	tmp->receiver = $1;
	tmp->path = 0;
	tmp->method = lex_strings.make($3);
	tmp->args = 0;
	tmp->with_expr = 0;
	delete[]$3;
	pform_discard_call_attributes($4);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '.' IDENTIFIER attribute_instance_list
      { pform_attr_method_call_t*tmp = new pform_attr_method_call_t;
	tmp->receiver = pform_scoped_method_receiver(
	      @1, dynamic_cast<PEIdent*>($1));
	tmp->path = 0;
	tmp->method = lex_strings.make($3);
	tmp->args = 0;
	tmp->with_expr = 0;
	delete[]$3;
	pform_discard_call_attributes($4);
	$$ = tmp;
      }
  | expr_primary '.' K_unique attribute_instance_list
      { pform_attr_method_call_t*tmp = new pform_attr_method_call_t;
	tmp->receiver = $1;
	tmp->path = 0;
	tmp->method = lex_strings.make("unique");
	tmp->args = 0;
	tmp->with_expr = 0;
	pform_discard_call_attributes($4);
	$$ = tmp;
      }
  | hierarchy_identifier '.' K_unique attribute_instance_list
      { pform_attr_method_call_t*tmp = new pform_attr_method_call_t;
	$1->push_back(name_component_t(lex_strings.make("unique")));
	tmp->receiver = 0;
	tmp->path = $1;
	tmp->method = lex_strings.make("unique");
	tmp->args = 0;
	tmp->with_expr = 0;
	pform_discard_call_attributes($4);
	$$ = tmp;
      }
  ;

attributed_array_method_core
  : attributed_array_method_head argument_list_parens_opt
      { $$ = $1;
	$$->args = $2;
      }
  | hierarchy_identifier attribute_instance_list
      { /* Explicit-parentheses hierarchy calls stay on the pre-existing
	   generic call rule. This non-optional attribute suffix owns only the
	   otherwise-missing parenless Syntax 7-5 form, avoiding a reduction
	   conflict on the opening iterator parenthesis. */
	pform_attr_method_call_t*tmp = new pform_attr_method_call_t;
	tmp->receiver = 0;
	tmp->path = $1;
	tmp->method = peek_tail_name(*$1);
	tmp->args = new std::list<named_pexpr_t>;
	tmp->with_expr = 0;
	pform_discard_call_attributes($2);
	$$ = tmp;
      }
  ;

attributed_array_method_call
  : attributed_array_method_core attributed_array_method_with_opt
      { $$ = $1;
	$$->with_expr = $2;
      }
  ;

expression_list_proper
  : expression_list_proper ',' expression
      { std::list<PExpr*>*tmp = $1;
        tmp->push_back($3);
        $$ = tmp;
      }
  | expression
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  ;

expr_primary_or_typename
  : expr_primary

  /* There are a few special cases (notably $bits argument) where the
     expression may be a type name. Let the elaborator sort this out. */
  | data_type
      { PETypename*tmp = new PETypename($1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  ;

/* Raw carrier for package-qualified class-scope members. Keep the identifier
   itself out of expr_primary so it cannot steal a package-qualified type
   actual; call productions consume it only when followed by arguments. */
package_scoped_lvalue
  : PACKAGE_IDENTIFIER K_SCOPE_RES identifier_name K_SCOPE_RES identifier_name
      { pform_name_t path;
	path.push_back(name_component_t(lex_strings.make($3)));
	path.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = new PEIdent($1, path, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	tmp->set_scoped_type_prefix();
	delete[]$3;
	delete[]$5;
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER type_parameter_value
    K_SCOPE_RES identifier_name
      { pform_name_t path;
	path.push_back(name_component_t(lex_strings.make($3)));
	path.push_back(name_component_t(lex_strings.make($6)));
	PEIdent*tmp = new PEIdent($1, path, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($4);
	tmp->set_scoped_type_prefix();
	delete[]$3;
	delete[]$6;
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER type_parameter_value
    K_SCOPE_RES identifier_name
      { pform_name_t path;
	path.push_back(name_component_t(lex_strings.make($3.text)));
	path.push_back(name_component_t(lex_strings.make($6)));
	PEIdent*tmp = new PEIdent($1, path, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($4);
	tmp->set_scoped_type_prefix();
	delete[]$3.text;
	delete[]$6;
	$$ = tmp;
      }
  ;

/* Shared carrier for a parameterized or package-qualified class-scope
   identifier. Expression and statement contexts consume the same PEIdent,
   retaining specialization provenance and the property/member selections. */
parameterized_scoped_identifier
  : TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$4;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$4.text;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$4;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$4.text;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3;
	$$ = tmp;
      }
	/* IEEE 1800 18.7.1: local:: may qualify a class scope in an inline
	   constraint (x == local::Config::value). The class scope keeps the
	   local:: binding on its first component, as local::name does. */
  | K_local K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { check_local_scope_qualifier(@1);
	pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.back().local_scope = true;
	hident.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = pform_new_ident(@3, hident);
	FILE_NAME(tmp, @3);
	tmp->set_scoped_type_prefix();
	delete[]$3.text;
	delete[]$5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3.text;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3.text;
	$$ = tmp;
      }
  | package_type_identifier K_SCOPE_RES identifier_name
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PEIdent*tmp = new PEIdent($1.package, hident, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($1.type_args);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3;
	$$ = tmp;
      }
  | package_type_identifier K_SCOPE_RES identifier_name K_SCOPE_RES identifier_name
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = new PEIdent($1.package, hident, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($1.type_args);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3;
	delete[]$5;
	$$ = tmp;
      }
  | parameterized_scoped_identifier '.' identifier_name
      { PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	assert(tmp);
	tmp->append_name(lex_strings.make($3));
	delete[]$3;
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' expression ']'
      { PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	bind_queue_last_placeholders_(nullptr, tmp, @2, @4, $3);
	assert(tmp);
	index_component_t idx;
	idx.sel = index_component_t::SEL_BIT;
	idx.msb = $3;
	tmp->append_index(idx);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' '$' ']'
      { PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	bind_queue_last_placeholders_(nullptr, dynamic_cast<PEIdent*>($1), @2, @4);
	assert(tmp);
	PEIdent*receiver = tmp->clone_for_reference();
	FILE_NAME(receiver, @3);
	std::list<named_pexpr_t> no_args;
	PECallFunction*size_call = new PECallFunction(
	      receiver, lex_strings.make("size"), no_args);
	FILE_NAME(size_call, @3);
	PENumber*one = new PENumber(
	      new verinum((uint64_t)1, integer_width));
	FILE_NAME(one, @3);
	PEBinary*last_idx = new PEBinary('-', size_call, one);
	FILE_NAME(last_idx, @3);
	size_call->set_queue_last_selector(last_idx);
	index_component_t idx;
	idx.sel = index_component_t::SEL_BIT;
	idx.msb = last_idx;
	tmp->append_index(idx);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' expression ':' expression ']'
      { PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	PExpr*last_offset = take_last_minus_offset_($5);
	bind_queue_last_placeholders_(nullptr, dynamic_cast<PEIdent*>($1), @2, @6);
	assert(tmp);
	index_component_t idx;
	idx.sel = last_offset ? index_component_t::SEL_PART_LAST
			      : index_component_t::SEL_PART;
	idx.msb = $3;
	idx.lsb = last_offset ? last_offset : $5;
	tmp->append_index(idx);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' '$' ':' expression ']'
      { pform_requires_sv(@3, "Queue slice [$:hi]");
	bind_queue_last_placeholders_(nullptr, dynamic_cast<PEIdent*>($1), @2, @6);
	PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	assert(tmp);
	index_component_t idx;
	idx.sel = index_component_t::SEL_PART_LEFT_LAST;
	idx.msb = 0;
	idx.lsb = $5;
	tmp->append_index(idx);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' expression ':' '$' ']'
      { pform_requires_sv(@5, "Queue slice [lo:$]");
	bind_queue_last_placeholders_(nullptr, dynamic_cast<PEIdent*>($1), @2, @6);
	PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	assert(tmp);
	index_component_t idx;
	idx.sel = index_component_t::SEL_PART_LAST;
	idx.msb = $3;
	idx.lsb = 0;
	tmp->append_index(idx);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' expression K_PO_POS expression ']'
      { PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	bind_queue_last_placeholders_(nullptr, dynamic_cast<PEIdent*>($1), @2, @6);
	assert(tmp);
	index_component_t idx;
	idx.sel = index_component_t::SEL_IDX_UP;
	idx.msb = $3;
	idx.lsb = $5;
	tmp->append_index(idx);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '[' expression K_PO_NEG expression ']'
      { PEIdent*tmp = dynamic_cast<PEIdent*>($1);
	bind_queue_last_placeholders_(nullptr, dynamic_cast<PEIdent*>($1), @2, @6);
	assert(tmp);
	index_component_t idx;
	idx.sel = index_component_t::SEL_IDX_DO;
	idx.msb = $3;
	idx.lsb = $5;
	tmp->append_index(idx);
	$$ = tmp;
      }
  ;

expr_primary
  : '$'
      { pform_requires_sv(@1, "Last element expression ($)");
	$$ = make_queue_last_placeholder_(@1);
      }
  | number
      { assert($1);
	PENumber*tmp = new PENumber($1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | REALTIME
      { PEFNumber*tmp = new PEFNumber($1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | STRING
      { PEString*tmp = new PEString($1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | TIME_LITERAL
      { int unit;

        based_size = 0;
        $$         = 0;
        if ($1 == 0 || !get_time_unit($1, unit))
              yyerror(@1, "internal error: time literal.");
        else {
#ifdef __FreeBSD__
                // Using raw pow() in FreeBSD gives a value that is off by one and this causes
                // rounding issues below, so for now use powl() to get the correct result.
              long double ldp = powl(10.0, (double)(unit - pform_get_timeunit()));
              double p = (double) ldp;
#else
              double p = pow(10.0, (double)(unit - pform_get_timeunit()));
#endif
              double time = atof($1) * p;
              // The time value needs to be rounded at the correct digit
              // since this is a normal real value and not a delay that
              // will be rounded later. This style of rounding is not safe
              // for all real values!
              int rdigit = pform_get_timeunit() - pform_get_timeprec();
              assert(rdigit >= 0);
              double scale = pow(10.0, (double)rdigit);
              time = std::round(time*scale)/scale;

              verireal *v = new verireal(time);
              $$ = new PEFNumber(v);
              FILE_NAME($$, @1);
        }
      }
  | SYSTEM_IDENTIFIER
      { perm_string tn = lex_strings.make($1);
	if (tn == "$future_gclk")
	      yyerror(@1, "error: $future_gclk takes exactly one expression "
		      "argument (IEEE 1800-2017/2023 16.9.4).");
	PECallFunction*tmp = new PECallFunction(tn);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete[]$1;
      }

  /* IEEE 1800-2017 23.8: $root names the root of the instantiation
     hierarchy. Resolve the remainder as a hierarchical path; the
     search starts in the referencing scope and walks up to the root
     scopes, which matches $root's intent for a root-level testbench
     instance. */
  | SYSTEM_IDENTIFIER '.' hierarchy_identifier
      { if (strcmp($1, "$root") != 0) {
	      yyerror(@1, "error: Only $root may prefix a hierarchical path.");
	}
	PEIdent*tmp = pform_new_ident(@3, *$3);
	tmp->set_sva_clocking_scope(nullptr);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete[]$1;
	delete $3;
      }

  /* The hierarchy_identifier rule matches simple identifiers as well as
     indexed arrays and part selects */

  | hierarchy_identifier
      { if (PExpr*literal = pform_config_localparam_value(*$1)) {
		/* A localparam of the config being parsed (33.4.3). */
	      $$ = literal;
	} else {
	      PEIdent*tmp = pform_new_ident(@1, *$1);
	      FILE_NAME(tmp, @1);
	      $$ = pform_sva_sequence_triggered(@1, tmp);
	}
	delete $1;
      }
  /* Temporary parse support for using type identifiers as actuals in
     parameter lists (e.g. uvm_object_registry #(uvm_pool #(KEY,T))). */
  | TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	delete[] $1.text;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value
      { typeref_t*dtype = pform_make_type_reference(@1, $1.type, nullptr, $2);
	PETypename*tmp = new PETypename(dtype);
	FILE_NAME(tmp, @1);
	delete[] $1.text;
	$$ = tmp;
      }
  | K_string
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make("string")));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
    /* IEEE 1800-2017 6.23: the `type()` operator, as a comparison
       operand (also reachable from generate-if conditions, which are
       plain `expression`s). The argument uses the general `expression`
       nonterminal rather than expr_primary_or_typename -- a bare named
       type like `int` in `type(int)` already parses as an `expression`
       via the pre-existing expr_primary_or_typename bridge baked into
       expression's own first alternative, so nothing is lost, and
       measured empirically (`bison -d -v --report=state`) this keeps
       the shift/reduce and reduce/reduce conflict counts EXACTLY at
       baseline (495/1161), where reusing expr_primary_or_typename
       directly here (or adding this to `data_type`) does not: both
       cost extra conflicts because expr_primary_or_typename is itself
       an already-heavily-shared alternation point in this grammar's
       LALR automaton. See the type_reference_t comment in
       pform_types.h for the elaboration-side design; see
       type_declaration, data_declaration and block_item_decl elsewhere
       in this file for the matching narrow additions that cover
       `typedef type(...) t;` and `var type(...) c;`. Plain (non-var)
       `type(a) c;` variable
       declarations are NOT supported by the grammar -- every attempted
       placement of that one shape perturbed an existing 51-way
       reduce/reduce conflict state (module/block-item declaration-start
       ambiguity) by +1, so it is deliberately left as a plain syntax
       error rather than accepted at that cost; use `var type(a) c;`. */
  | K_type '(' expression ')'
      { data_type_t*dt;
	if (PETypename*tn = dynamic_cast<PETypename*>($3))
	      dt = new type_reference_t(tn->get_type());
	else
	      dt = new type_reference_t($3);
	FILE_NAME(dt, @1);
	PETypename*tmp = new PETypename(dt);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  /* These are array methods that cannot be matched with the above rule */
  | parameterized_scoped_identifier '.' K_and argument_list_parens
      { $$ = pform_receiver_method_call(
	      @1, pform_scoped_method_receiver(
	            @1, dynamic_cast<PEIdent*>($1)),
	      lex_strings.make("and"), $4, 0);
      }
  | hierarchy_identifier '.' K_and
      { pform_name_t * nm = $1;
	nm->push_back(name_component_t(lex_strings.make("and")));
	PEIdent*tmp = pform_new_ident(@1, *nm);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete nm;
      }
  /* IEEE 1800-2017 7.12.3: the and()/or()/xor() reduction methods are
     keywords, so the generic function-call and with-clause rules
     cannot match them.  Each keyword gets a call form, a call+with
     form and a paren-less with form. */
  | hierarchy_identifier '.' K_and argument_list_parens
      { $$ = pform_keyword_method_call(@1, $1, "and", $4, 0); }
  | hierarchy_identifier '.' K_and argument_list_parens K_with '(' expression ')'
      { pform_requires_sv(@5, "Method with-clause");
	$$ = pform_keyword_method_call(@1, $1, "and", $4, $7);
      }
  | hierarchy_identifier '.' K_and K_with '(' expression ')'
      { pform_requires_sv(@4, "Method with-clause (no args)");
	$$ = pform_keyword_method_call(@1, $1, "and", 0, $6);
      }
  | hierarchy_identifier '.' K_or
      { pform_name_t * nm = $1;
	nm->push_back(name_component_t(lex_strings.make("or")));
	PEIdent*tmp = pform_new_ident(@1, *nm);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete nm;
      }
  | hierarchy_identifier '.' K_or argument_list_parens
      { $$ = pform_keyword_method_call(@1, $1, "or", $4, 0); }
  | hierarchy_identifier '.' K_or argument_list_parens K_with '(' expression ')'
      { pform_requires_sv(@5, "Method with-clause");
	$$ = pform_keyword_method_call(@1, $1, "or", $4, $7);
      }
  | hierarchy_identifier '.' K_or K_with '(' expression ')'
      { pform_requires_sv(@4, "Method with-clause (no args)");
	$$ = pform_keyword_method_call(@1, $1, "or", 0, $6);
      }
  | hierarchy_identifier '.' K_unique argument_list_parens
      { pform_name_t *nm = $1;
	nm->push_back(name_component_t(lex_strings.make("unique")));
	PECallFunction*tmp = pform_make_call_function(@1, *nm, *$4);
	delete nm;
	delete $4;
	$$ = tmp;
      }
  | parameterized_scoped_identifier '.' K_unique argument_list_parens
      { $$ = pform_receiver_method_call(
	      @1, pform_scoped_method_receiver(
	            @1, dynamic_cast<PEIdent*>($1)),
	      lex_strings.make("unique"), $4, 0);
      }
	| hierarchy_identifier '.' K_unique argument_list_parens K_with '(' expression ')'
	      { /* Preserve the with expression so unsupported locator shapes
		   diagnose loudly instead of silently dropping the predicate. */
		pform_requires_sv(@5, "Method with-clause");
		pform_name_t *nm = $1;
		nm->push_back(name_component_t(lex_strings.make("unique")));
	PECallFunction*tmp = pform_make_call_function(@1, *nm, *$4);
	if ($7) {
	      std::vector<PExpr*> wc;
	      wc.push_back($7);
	      tmp->set_with_constraints(std::move(wc));
	}
	delete nm;
	delete $4;
	$$ = tmp;
      }
  | hierarchy_identifier '.' K_unique
      { pform_name_t * nm = $1;
	nm->push_back(name_component_t(lex_strings.make("unique")));
	PEIdent*tmp = pform_new_ident(@1, *nm);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete nm;
      }
  | hierarchy_identifier '.' K_xor
      { pform_name_t * nm = $1;
	nm->push_back(name_component_t(lex_strings.make("xor")));
	PEIdent*tmp = pform_new_ident(@1, *nm);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete nm;
      }
  | hierarchy_identifier '.' K_xor argument_list_parens
      { $$ = pform_keyword_method_call(@1, $1, "xor", $4, 0); }
  | hierarchy_identifier '.' K_xor argument_list_parens K_with '(' expression ')'
      { pform_requires_sv(@5, "Method with-clause");
	$$ = pform_keyword_method_call(@1, $1, "xor", $4, $7);
      }
  | hierarchy_identifier '.' K_xor K_with '(' expression ')'
      { pform_requires_sv(@4, "Method with-clause (no args)");
	$$ = pform_keyword_method_call(@1, $1, "xor", 0, $6);
      }

  | package_scope hierarchy_identifier
      { lex_in_package_scope(0);
	qualify_queue_last_placeholders_($1, $2, @2);
	$$ = pform_package_ident(@2, $1, $2);
	delete $2;
      }

  /* An identifier followed by an expression list in parentheses is a
     function call. If a system identifier, then a system function
     call. It can also be a call to a class method (function). */

  | hierarchy_identifier attribute_list_opt argument_list_parens
      { PECallFunction*tmp = pform_make_call_function(@1, *$1, *$3);
	delete $1;
	pform_discard_call_attributes($2);
	delete $3;
	$$ = tmp;
      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with
	  '[' expression ']'
	      { PECallFunction*base = pform_make_call_function(@1, *$1, *$3);
		delete $1;
		pform_discard_call_attributes($2);
		delete $3;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_INDEX, $6, 0);
		FILE_NAME(tmp, @4);
		$$ = tmp;
	      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with
	  '[' expression ':' expression ']'
	      { PECallFunction*base = pform_make_call_function(@1, *$1, *$3);
		delete $1;
		pform_discard_call_attributes($2);
		delete $3;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_RANGE, $6, $8);
		FILE_NAME(tmp, @4);
		$$ = tmp;
	      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with
	  '[' expression K_PO_POS expression ']'
	      { PECallFunction*base = pform_make_call_function(@1, *$1, *$3);
		delete $1;
		pform_discard_call_attributes($2);
		delete $3;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_UP, $6, $8);
		FILE_NAME(tmp, @4);
		$$ = tmp;
	      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with
	  '[' expression K_PO_NEG expression ']'
	      { PECallFunction*base = pform_make_call_function(@1, *$1, *$3);
		delete $1;
		pform_discard_call_attributes($2);
		delete $3;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_DOWN, $6, $8);
		FILE_NAME(tmp, @4);
		$$ = tmp;
	      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with
	  '(' expression randomize_with_identifier_tail ')'
	  randomize_constraint_block_opt
	      { /* Phase 63b/B1 (real impl): capture the with-clause
		   predicate for array locator/reduction methods
		   (q.find_index(x) with (...)) in PECallFunction's
		   with_constraints_.  Elaboration time uses it to
		   synthesize a per-element predicate evaluation loop. */
		pform_requires_sv(@4, "Method with-clause");
		PECallFunction*tmp = pform_make_call_function(@1, *$1, *$3);
		if ($9) {
		      if (peek_tail_name(*$1) != "randomize") {
			    yyerror(@4, "error: Identifier-scoped constraint block can only be applied to randomize method.");
		      }
		      std::vector<perm_string> names($7->begin(), $7->end());
		      const PEIdent*first = dynamic_cast<const PEIdent*>($6);
		      if (!first || first->path().package
			  || first->has_scoped_type_prefix()
			  || first->path().size() != 1
			  || first->path().name.front().local_scope
			  || !first->path().name.front().index.empty()) {
			    yyerror(@6, "error: randomize with-clause identifier list requires simple identifiers.");
		      } else {
			    names.insert(names.begin(),
				 first->path().name.front().name);
			    tmp->set_randomize_with_identifiers(std::move(names));
		      }
		      std::vector<PExpr*> wc($9->begin(), $9->end());
		      tmp->set_with_constraints(std::move(wc));
		      delete $9;
		      delete $6;
		} else if (peek_tail_name(*$1) == "randomize") {
		      yyerror(@4, "error: randomize with-clause identifier list requires a constraint block.");
		      delete $6;
		} else if (!$7->empty()) {
		      yyerror(@7, "error: Multiple identifiers after `with' require a randomize constraint block.");
		      delete $6;
		} else if ($6) {
		      std::vector<PExpr*> wc;
		      wc.push_back($6);
		      tmp->set_with_constraints(std::move(wc));
		}
	delete $1;
	pform_discard_call_attributes($2);
	delete $3;
	delete $7;
	$$ = tmp;
      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with
	  '(' ')' inline_constraint_block
	      { if (peek_tail_name(*$1) != "randomize") {
		      yyerror(@4, "error: Empty identifier list can only be applied to randomize method.");
		}
		pform_requires_sv(@4, "Randomize with empty identifier list");
		PECallFunction*tmp = pform_make_call_function(@1, *$1, *$3);
		tmp->set_randomize_with_identifiers(
		      std::vector<perm_string>());
		if ($7) {
		      std::vector<PExpr*> wc($7->begin(), $7->end());
		      tmp->set_with_constraints(std::move(wc));
		      delete $7;
		}
		delete $1;
		pform_discard_call_attributes($2);
		delete $3;
		$$ = tmp;
	      }
  /* Phase 63b/B1: no-parens form `q.find with (pred)` â€” argument
     list is empty.  Captures the with-clause same as the parens
     form above. */
	| hierarchy_identifier K_with '[' expression ']'
	      {
		PEIdent*base = pform_new_ident(@1, *$1);
		delete $1;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_INDEX, $4, 0);
		FILE_NAME(tmp, @2);
		$$ = tmp;
	      }
	| hierarchy_identifier K_with '[' expression ':' expression ']'
	      {
		PEIdent*base = pform_new_ident(@1, *$1);
		delete $1;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_RANGE, $4, $6);
		FILE_NAME(tmp, @2);
		$$ = tmp;
	      }
	| hierarchy_identifier K_with '[' expression K_PO_POS expression ']'
	      {
		PEIdent*base = pform_new_ident(@1, *$1);
		delete $1;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_UP, $4, $6);
		FILE_NAME(tmp, @2);
		$$ = tmp;
	      }
	| hierarchy_identifier K_with '[' expression K_PO_NEG expression ']'
	      {
		PEIdent*base = pform_new_ident(@1, *$1);
		delete $1;
		PEStreamWith*tmp = new PEStreamWith(base,
		      IVL_STREAM_RANGE_DOWN, $4, $6);
		FILE_NAME(tmp, @2);
		$$ = tmp;
	      }
	| hierarchy_identifier K_with '(' expression ')'
	      { pform_requires_sv(@2, "Method with-clause (no args)");
		std::list<named_pexpr_t> pt;
		PECallFunction*tmp = pform_make_call_function(@1, *$1, pt);
		if ($4) {
		      std::vector<PExpr*> wc;
		      wc.push_back($4);
		      tmp->set_with_constraints(std::move(wc));
		}
		delete $1;
		$$ = tmp;
	      }
	| hierarchy_identifier attribute_list_opt argument_list_parens K_with inline_constraint_block
	      { if (peek_tail_name(*$1) == "randomize") {
		      pform_requires_sv(@4, "Randomize with constraint");
		} else {
		      yyerror(@4, "error: Constraint block can only be applied to randomize method.");
		}
		PECallFunction*tmp = pform_make_call_function(@1, *$1, *$3);
		if ($5) {
		      std::vector<PExpr*> wc($5->begin(), $5->end());
		      tmp->set_with_constraints(std::move(wc));
		      delete $5;
		}
		delete $1;
		pform_discard_call_attributes($2);
		delete $3;
		$$ = tmp;
      }
  | class_hierarchy_identifier argument_list_parens
      { PECallFunction*tmp = pform_make_call_function(@1, *$1, *$2);
	delete $1;
	delete $2;
	$$ = tmp;
      }
  /* this.randomize(vars) with { constraints } â€” class handle form */
  | class_hierarchy_identifier argument_list_parens K_with inline_constraint_block
      { if (peek_tail_name(*$1) == "randomize") {
	      pform_requires_sv(@3, "Randomize with constraint");
	} else {
	      yyerror(@3, "error: Constraint block can only be applied to randomize method.");
	}
	PECallFunction*tmp = pform_make_call_function(@1, *$1, *$2);
	if ($4) {
	      std::vector<PExpr*> wc($4->begin(), $4->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $4;
	}
	delete $1;
	delete $2;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$5, $2);
	delete[]$1.text;
	delete[]$4;
	delete $5;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$5, $2);
	delete[]$1;
	delete[]$4;
	delete $5;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$5, $2);
	delete[]$1;
	delete[]$4.text;
	delete $5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$5, $2);
	delete[]$1.text;
	delete[]$4.text;
	delete $5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$7, $2);
	delete[]$1.text;
	delete[]$4;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$7, $2);
	delete[]$1.text;
	delete[]$4.text;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$7, $2);
	delete[]$1.text;
	delete[]$4.text;
	delete[]$6.text;
	delete $7;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$7, $2);
	delete[]$1;
	delete[]$4;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$7, $2);
	delete[]$1;
	delete[]$4.text;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3.text;
	delete $4;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3.text;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3.text;
	delete[]$5.text;
	delete $6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3.text;
	delete $4;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3.text;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5.text)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3.text;
	delete[]$5.text;
	delete $6;
	$$ = tmp;
      }
  | package_type_identifier K_SCOPE_RES identifier_name K_SCOPE_RES identifier_name
    argument_list_parens
      { /* A package-qualified class may expose a nested typedef whose static
	   method is then called, for example
	   pkg::item::type_id::get().  The two-component package call rules
	   cannot carry the nested class scope, although the equivalent
	   item::type_id::get() form already can (IEEE 1800-2017 8.23, 26.3). */
	pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PECallFunction*tmp = new PECallFunction($1.package, hident, *$6);
	tmp->set_leading_type_args($1.type_args);
	tmp->set_scoped_type_prefix();
	FILE_NAME(tmp, @1);
	delete[]$1.text;
	delete[]$3;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | package_type_identifier K_SCOPE_RES identifier_name argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*tmp = new PECallFunction($1.package, hident, *$4);
	tmp->set_leading_type_args($1.type_args);
	tmp->set_scoped_type_prefix();
	FILE_NAME(tmp, @1);
	delete[]$1.text;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  /* A scoped (typed) constructor call `C::new(...)`. The generic
     class_new path (class_scope K_new) is unreachable from expression
     position: these direct TYPE_IDENTIFIER K_SCOPE_RES rules win the
     LALR shift, so ps_type_identifier never reduces and the class_scope
     item dies before K_new is seen (ivtest sv_class_new_typed*). Provide
     the K_new continuation on the direct prefix instead; misuse outside
     an assignment r-value is rejected at elaboration. */
  | TYPE_IDENTIFIER K_SCOPE_RES K_new argument_list_parens_opt
      { typeref_t*type = pform_make_type_reference(@1, $1.type);
	PENewClass*tmp = new PENewClass(*$4, type);
	FILE_NAME(tmp, @1);
	delete[]$1.text;
	delete $4;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES K_new
    argument_list_parens_opt
      { typeref_t*type = pform_make_type_reference(@1, $1.type, nullptr, $2);
	PENewClass*tmp = new PENewClass(*$5, type);
	FILE_NAME(tmp, @1);
	delete[]$1.text;
	delete $5;
	$$ = tmp;
      }
  | package_type_identifier K_SCOPE_RES K_new argument_list_parens_opt
      { typeref_t*type = pform_make_type_reference(@1, $1.type, $1.package, $1.type_args);
	PENewClass*tmp = new PENewClass(*$4, type);
	FILE_NAME(tmp, @1);
	delete[]$1.text;
	delete $4;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  /* pkg::randomize(vars) with { constraints } â€” e.g. std::randomize(x) with { x > 0; } */
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with inline_constraint_block
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	if ($6) {
	      std::vector<PExpr*> wc($6->begin(), $6->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $6;
	}
	delete[]$1;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with
    '(' expression randomize_with_identifier_tail ')'
    inline_constraint_block
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	std::vector<perm_string> names($8->begin(), $8->end());
	const PEIdent*first = dynamic_cast<const PEIdent*>($7);
	if (!first || first->path().package
	    || first->has_scoped_type_prefix()
	    || first->path().size() != 1
	    || first->path().name.front().local_scope
	    || !first->path().name.front().index.empty()) {
	      yyerror(@7, "error: randomize with-clause identifier list requires simple identifiers.");
	      tmp->set_randomize_with_identifiers(
		    std::vector<perm_string>());
	} else {
	      names.insert(names.begin(), first->path().name.front().name);
	      tmp->set_randomize_with_identifiers(std::move(names));
	}
	if ($10) {
	      std::vector<PExpr*> wc($10->begin(), $10->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $10;
	}
	delete[]$1;
	delete[]$3;
	delete $4;
	delete $7;
	delete $8;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with
    '(' ')' inline_constraint_block
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	tmp->set_randomize_with_identifiers(std::vector<perm_string>());
	if ($8) {
	      std::vector<PExpr*> wc($8->begin(), $8->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $8;
	}
	delete[]$1;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*tmp = pform_make_call_function(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  /* M9-SV/R14: a sampled value function may take an explicit clocking
     event as its last argument -- `$past(e, n, gate, @(posedge clk))'
     (IEEE 1800-2017 16.9.3). An event control is not an expression, so
     it cannot ride inside argument_list; this rule takes it separately
     and hands it to the binder, which builds the history sampler on
     that clock instead of an inferred one. Costs no grammar conflicts:
     the token after the comma decides, and `@' can never start an
     argument. */
  | SYSTEM_IDENTIFIER '(' argument_list ',' event_control ')'
      { perm_string tn = lex_strings.make($1);
	argument_list_fixup($3);
	PECallFunction *tmp = new PECallFunction(tn, *$3);
	FILE_NAME(tmp, @1);
	if (pform_is_sampled_value_function($1)) {
	      pform_bind_sampled_call_to_event(@1, tmp, $5);
	} else {
	      yyerror(@5, "error: a clocking-event argument is only allowed "
		      "on a sampled value function ($past, $rose, $fell, "
		      "$stable, $changed).");
	}
	delete $5;
	delete[]$1;
	delete $3;
	$$ = tmp;
      }
  | SYSTEM_IDENTIFIER '(' PACKAGE_IDENTIFIER ')'
      { /* IEEE 1800-2023 20.4.1 permits a package scope here as a
	   hierarchical_identifier, not as a value expression. Preserve its
	   PPackage identity for elaboration-time scope resolution. */
	if (strcmp($1, "$timeunit") != 0
	    && strcmp($1, "$timeprecision") != 0)
	      yyerror(@1, "error: A package scope argument is only valid for "
		      "$timeunit or $timeprecision.");
	pform_name_t path;
	path.push_back(name_component_t($3->pscope_name()));
	PEIdent*scope_arg = new PEIdent($3, path, @3.lexical_pos);
	FILE_NAME(scope_arg, @3);
	std::vector<named_pexpr_t> parms;
	named_pexpr_t parm;
	FILE_NAME(&parm, @3);
	parm.name = perm_string();
	parm.parm = scope_arg;
	parms.push_back(parm);
	PECallFunction*tmp = new PECallFunction(lex_strings.make($1), parms);
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }
  | SYSTEM_IDENTIFIER argument_list_parens
      { perm_string tn = lex_strings.make($1);
	  /* IEEE 1800-2017/2023 16.9.4: "$rose_gclk(v) is $rose(v,
	     @$global_clock)", and likewise $past/$fell/$stable/$changed. */
	const char*gclk_base = pform_global_clock_past_function($1);
	if (gclk_base)
	      tn = lex_strings.make(gclk_base);
	PECallFunction *tmp = new PECallFunction(tn, *$2);
	if ($2->empty())
	      pform_requires_sv(@1, "Empty function argument list");
	FILE_NAME(tmp, @1);
	if (gclk_base) {
	      if ($2->size() != 1)
		    yyerror(@1, "error: %s takes exactly one argument "
			    "(IEEE 1800-2017/2023 16.9.4).", $1);
	      PECallFunction*gclk = new PECallFunction(
		    lex_strings.make("$global_clock"));
	      FILE_NAME(gclk, @1);
	      PEventStatement*ev = new PEventStatement(
		    new PEEvent(PEEvent::ANYEDGE, gclk));
	      FILE_NAME(ev, @1);
	      pform_bind_sampled_call_to_event(@1, tmp, ev);
	      delete ev;
	} else if (tn == "$future_gclk" || tn == "$steady_gclk"
		   || tn == "$changing_gclk" || tn == "$rising_gclk"
		   || tn == "$falling_gclk") {
	      if (pform_sva_action_block_active)
		    tmp->mark_sva_future_action_block();
	      if ($2->size() != 1 || !$2->front().parm || !$2->front().name.nil())
		    yyerror(@1, "error: %s takes exactly one expression "
			    "argument (IEEE 1800-2017/2023 16.9.4).", $1);
	} else if (pform_global_clock_future_function($1)) {
	      yyerror(@1, "sorry: the global clocking future sampled value "
		      "function %s is not supported yet (IEEE 1800-2017/2023 "
		      "16.9.4).", $1);
	}
	  /* M9-SV: a sampled value function needs a clocking event to
	     mean anything (16.9.3). Record it so the enclosing
	     behavior can bind it to one. */
	else if (pform_is_sampled_value_function($1))
	      pform_note_sampled_call(@1, tmp);
	delete[]$1;
	delete $2;
	$$ = tmp;
      }
  | package_scope hierarchy_identifier { lex_in_package_scope(0); } argument_list_parens
      { PECallFunction*tmp = new PECallFunction($1, *$2, *$4);
	FILE_NAME(tmp, @2);
	delete $2;
	delete $4;
	$$ = tmp;
      }
  | attributed_array_method_call
      { pform_attr_method_call_t*call = $1;
	if (call->path) {
	      PECallFunction*tmp = pform_make_call_function(
		    @1, *call->path, *call->args);
	      if (call->with_expr) {
		    std::vector<PExpr*> wc;
		    wc.push_back(call->with_expr);
		    tmp->set_with_constraints(std::move(wc));
	      }
	      $$ = tmp;
	      delete call->path;
	      delete call->args;
	} else {
	      $$ = pform_receiver_method_call(
		    @1, call->receiver, call->method,
		    call->args, call->with_expr);
	}
	call->receiver = 0;
	call->path = 0;
	call->args = 0;
	call->with_expr = 0;
	delete call;
      }
  | expr_primary '.' IDENTIFIER argument_list_parens
      { /* Method call on a primary expression (e.g. fn().method()).
	   PEIdent receivers keep the hierarchical-path form so existing
	   name-based lookup is unchanged; any other receiver expression
	   is preserved and the method is dispatched against the exact
	   type of the receiver result (IEEE 1800-2017 8.10). */
	PECallFunction*tmp;
	if (PEIdent*id = dynamic_cast<PEIdent*>($1)) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make($3)));
	      tmp = path.package
		  ? new PECallFunction(path.package, path.name, *$4)
		  : new PECallFunction(path.name, *$4);
	      delete $1;
	} else {
	      tmp = new PECallFunction($1, lex_strings.make($3), *$4);
	}
	FILE_NAME(tmp, @2);
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | expr_primary '.' IDENTIFIER argument_list_parens K_with
    '(' expression randomize_with_identifier_tail ')'
    randomize_constraint_block_opt
      { PECallFunction*tmp = pform_receiver_method_call(
	      @1, $1, lex_strings.make($3), $4, 0);
	if ($10) {
	      if (strcmp($3, "randomize") != 0)
		    yyerror(@5, "error: Identifier-scoped constraint block can only be applied to randomize method.");
	      std::vector<perm_string> names($8->begin(), $8->end());
	      const PEIdent*first = dynamic_cast<const PEIdent*>($7);
	      if (!first || first->path().package
		  || first->has_scoped_type_prefix()
		  || first->path().size() != 1
		  || first->path().name.front().local_scope
		  || !first->path().name.front().index.empty()) {
		    yyerror(@7, "error: randomize with-clause identifier list requires simple identifiers.");
		    tmp->set_randomize_with_identifiers(
			  std::vector<perm_string>());
	      } else {
		    names.insert(names.begin(), first->path().name.front().name);
		    tmp->set_randomize_with_identifiers(std::move(names));
	      }
	      std::vector<PExpr*> wc($10->begin(), $10->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $10;
	      delete $7;
	} else if (strcmp($3, "randomize") == 0) {
	      yyerror(@5, "error: randomize with-clause identifier list requires a constraint block.");
	      delete $7;
	} else if (!$8->empty()) {
	      yyerror(@8, "error: Multiple identifiers after `with' require a randomize constraint block.");
	      delete $7;
	} else {
	      std::vector<PExpr*> wc;
	      wc.push_back($7);
	      tmp->set_with_constraints(std::move(wc));
	}
	delete[]$3;
	delete $8;
	$$ = tmp;
      }
  | expr_primary '.' IDENTIFIER argument_list_parens K_with
    '(' ')' inline_constraint_block
      { PECallFunction*tmp = pform_receiver_method_call(
	      @1, $1, lex_strings.make($3), $4, 0);
	if (strcmp($3, "randomize") != 0)
	      yyerror(@5, "error: Empty identifier list can only be applied to randomize method.");
	tmp->set_randomize_with_identifiers(std::vector<perm_string>());
	if ($8) {
	      std::vector<PExpr*> wc($8->begin(), $8->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $8;
	}
	delete[]$3;
	$$ = tmp;
      }
  | expr_primary '.' TYPE_IDENTIFIER argument_list_parens
      { PECallFunction*tmp;
	if (PEIdent*id = dynamic_cast<PEIdent*>($1)) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make($3.text)));
	      tmp = path.package
		  ? new PECallFunction(path.package, path.name, *$4)
		  : new PECallFunction(path.name, *$4);
	      delete $1;
	} else {
	      tmp = new PECallFunction($1, lex_strings.make($3.text), *$4);
	}
	FILE_NAME(tmp, @2);
	delete[]$3.text;
	delete $4;
	$$ = tmp;
      }
  | expr_primary '.' IDENTIFIER
      { /* Parse field/property access on temporary expressions, preserving
	   PEIdent paths when possible. */
	PEIdent*id = dynamic_cast<PEIdent*>($1);
	if (id) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make($3)));
	      PEIdent*tmp = path.package
		  ? new PEIdent(path.package, path.name, @2.lexical_pos)
		  : new PEIdent(path.name, @2.lexical_pos);
	      FILE_NAME(tmp, @2);
	      delete id;
	      delete[]$3;
	      $$ = pform_sva_sequence_triggered(@2, tmp);
	} else {
	      PEMemberAccess*tmp = new PEMemberAccess($1, lex_strings.make($3));
	      FILE_NAME(tmp, @2);
	      delete[]$3;
	      $$ = tmp;
	}
      }
  | expr_primary '.' TYPE_IDENTIFIER
      { PEIdent*id = dynamic_cast<PEIdent*>($1);
	if (id) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make($3.text)));
	      PEIdent*tmp = path.package
		  ? new PEIdent(path.package, path.name, @2.lexical_pos)
		  : new PEIdent(path.name, @2.lexical_pos);
	      FILE_NAME(tmp, @2);
	      delete id;
	      delete[]$3.text;
	      $$ = pform_sva_sequence_triggered(@2, tmp);
	} else {
	      PEMemberAccess*tmp = new PEMemberAccess($1, lex_strings.make($3.text));
	      FILE_NAME(tmp, @2);
	      delete[]$3.text;
	      $$ = tmp;
	}
      }
  | expr_primary '.' K_unique argument_list_parens
      { /* `unique' is a keyword, so mirror the generic method-call rule
	   explicitly.  In particular, keep a non-identifier receiver such as
	   make_queue().unique(); deleting it here turned the call into an
	   unrelated receiverless function call. */
	PECallFunction*tmp;
	if (PEIdent*id = dynamic_cast<PEIdent*>($1)) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make("unique")));
	      tmp = path.package
		  ? new PECallFunction(path.package, path.name, *$4)
		  : new PECallFunction(path.name, *$4);
	      delete $1;
	} else {
	      tmp = new PECallFunction($1, lex_strings.make("unique"), *$4);
	}
	FILE_NAME(tmp, @2);
	delete $4;
	$$ = tmp;
      }
  | expr_primary '.' K_unique
      { /* Paren-less locator call on a temporary expression.  Identifier
	   receivers retain the hierarchical representation so ordinary
	   property/method disambiguation remains type-directed. */
	if (PEIdent*id = dynamic_cast<PEIdent*>($1)) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make("unique")));
	      PEIdent*tmp = path.package
		  ? new PEIdent(path.package, path.name, @2.lexical_pos)
		  : new PEIdent(path.name, @2.lexical_pos);
	      FILE_NAME(tmp, @2);
	      delete id;
	      $$ = tmp;
	} else {
	      std::list<named_pexpr_t> no_args;
	      PECallFunction*tmp = new PECallFunction(
		    $1, lex_strings.make("unique"), no_args);
	      FILE_NAME(tmp, @2);
	      $$ = tmp;
	}
      }
  | expr_primary '.' K_unique argument_list_parens K_with '(' expression ')'
	      { PECallFunction*tmp;
	if (PEIdent*id = dynamic_cast<PEIdent*>($1)) {
	      pform_scoped_name_t path = id->path();
	      path.name.push_back(name_component_t(lex_strings.make("unique")));
	      tmp = path.package
		  ? new PECallFunction(path.package, path.name, *$4)
		  : new PECallFunction(path.name, *$4);
	      delete $1;
	} else {
	      tmp = new PECallFunction($1, lex_strings.make("unique"), *$4);
	}
	FILE_NAME(tmp, @2);
	if ($7) {
	      std::vector<PExpr*> wc;
	      wc.push_back($7);
	      tmp->set_with_constraints(std::move(wc));
	}
	delete $4;
	$$ = tmp;
      }
  /* IEEE 1800-2023 13.4.1: a select may follow a member of a function
     result used as an implicit variable. */
  | expr_primary '.' IDENTIFIER '[' expression ']'
      { index_component_t idx;
	idx.sel = index_component_t::SEL_BIT;
	idx.msb = $5;
	PEMemberAccess*member = new PEMemberAccess($1, lex_strings.make($3));
	PEPostSelect*tmp = new PEPostSelect(member, idx);
	FILE_NAME(tmp, @2);
	delete[]$3;
	$$ = tmp;
      }
  | expr_primary '.' IDENTIFIER '[' expression ':' expression ']'
      { index_component_t idx;
	idx.sel = index_component_t::SEL_PART;
	idx.msb = $5;
	idx.lsb = $7;
	PEMemberAccess*member = new PEMemberAccess($1, lex_strings.make($3));
	PEPostSelect*tmp = new PEPostSelect(member, idx);
	FILE_NAME(tmp, @2);
	delete[]$3;
	$$ = tmp;
      }
  | expr_primary '.' IDENTIFIER '[' expression K_PO_POS expression ']'
      { index_component_t idx;
	idx.sel = index_component_t::SEL_IDX_UP;
	idx.msb = $5;
	idx.lsb = $7;
	PEMemberAccess*member = new PEMemberAccess($1, lex_strings.make($3));
	PEPostSelect*tmp = new PEPostSelect(member, idx);
	FILE_NAME(tmp, @2);
	delete[]$3;
	$$ = tmp;
      }
  | expr_primary '.' IDENTIFIER '[' expression K_PO_NEG expression ']'
      { index_component_t idx;
	idx.sel = index_component_t::SEL_IDX_DO;
	idx.msb = $5;
	idx.lsb = $7;
	PEMemberAccess*member = new PEMemberAccess($1, lex_strings.make($3));
	PEPostSelect*tmp = new PEPostSelect(member, idx);
	FILE_NAME(tmp, @2);
	delete[]$3;
	$$ = tmp;
      }
  | expr_primary K_with '[' expression ']'
      {
	PEStreamWith*tmp = new PEStreamWith($1, IVL_STREAM_RANGE_INDEX,
	                                    $4, 0);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expr_primary K_with '[' expression ':' expression ']'
      {
	PEStreamWith*tmp = new PEStreamWith($1, IVL_STREAM_RANGE_RANGE,
	                                    $4, $6);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expr_primary K_with '[' expression K_PO_POS expression ']'
      {
	PEStreamWith*tmp = new PEStreamWith($1, IVL_STREAM_RANGE_UP,
	                                    $4, $6);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expr_primary K_with '[' expression K_PO_NEG expression ']'
      {
	PEStreamWith*tmp = new PEStreamWith($1, IVL_STREAM_RANGE_DOWN,
	                                    $4, $6);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  | expr_primary K_with '(' expression ')'
	      { /* A package-qualified receiver call reduces to expr_primary
		   before the trailing with-clause. Keep the predicate on the
		   existing call node. The keyword-named paren-less `unique`
		   form reduces to a PEIdent, so rebuild that one as a call before
		   attaching the predicate instead of silently deleting it. */
	PExpr*result = $1;
	PECallFunction*call = dynamic_cast<PECallFunction*>(result);
	if (!call) {
	      if (PEIdent*id = dynamic_cast<PEIdent*>(result)) {
		    pform_scoped_name_t path = id->path();
		    if (!path.name.empty()
			&& path.back().index.empty()
			&& (peek_tail_name(path.name) == "unique"
			    || peek_tail_name(path.name) == "unique_index")) {
			  std::list<named_pexpr_t> no_args;
			  call = path.package
			      ? new PECallFunction(path.package, path.name, no_args)
			      : new PECallFunction(path.name, no_args);
			  FILE_NAME(call, @2);
			  delete id;
			  result = call;
		    }
	      }
	}
	if (!call) {
	      /* A named paren-less method on an arbitrary primary first
	       * reduces to PEMemberAccess because syntax alone cannot tell a
	       * property from a method.  A trailing with-clause resolves that
	       * ambiguity: preserve the member base as the locator receiver. */
	      if (PEMemberAccess*member =
		    dynamic_cast<PEMemberAccess*>(result)) {
		    if (member->member_name() == "unique_index") {
			  std::list<named_pexpr_t> no_args;
			  call = new PECallFunction(
				member->take_base(), member->member_name(), no_args);
			  FILE_NAME(call, @2);
			  delete member;
			  result = call;
		    }
	      }
	}
	if (call) {
	      std::vector<PExpr*> wc;
	      wc.push_back($4);
	      call->set_with_constraints(std::move(wc));
	} else {
	      yyerror(@2, "error: A with-clause requires a method call.");
	      delete $4;
	}
	$$ = result;
      }
  | K_this
      { PEIdent*tmp = new PEIdent(perm_string::literal(THIS_TOKEN), UINT_MAX);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | class_hierarchy_identifier
      { PEIdent*tmp = new PEIdent(*$1, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	delete $1;
	$$ = tmp;
      }
  | parameterized_scoped_identifier '.' identifier_name argument_list_parens
      { PECallFunction*tmp = pform_receiver_method_call(
              @1, pform_scoped_method_receiver(
                    @1, dynamic_cast<PEIdent*>($1)),
              lex_strings.make($3), $4, 0);
        delete[]$3;
        $$ = tmp;
      }
  | parameterized_scoped_identifier
      { $$ = $1; }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$4;
	delete[]$6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$4.text;
	delete[]$6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$4.text;
	delete[]$6.text;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$4;
	delete[]$6;
	$$ = tmp;
      }
  | IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_leading_type_args($2);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$4.text;
	delete[]$6;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3;
	delete[]$5;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3.text;
	delete[]$5;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3.text;
	delete[]$5.text;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3;
	delete[]$5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3.text;
	delete[]$5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5.text)));
	PEIdent*tmp = pform_new_ident(@1, hident);
	FILE_NAME(tmp, @1);
	retain_class_type_prefix(tmp, $1.type);
	delete[]$1.text;
	delete[]$3.text;
	delete[]$5.text;
	$$ = tmp;
      }
  /* Many of the VAMS built-in functions are available as builtin
     functions with $system_function equivalents. */

  | K_acos '(' expression ')'
      { perm_string tn = perm_string::literal("$acos");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_acosh '(' expression ')'
      { perm_string tn = perm_string::literal("$acosh");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_asin '(' expression ')'
      { perm_string tn = perm_string::literal("$asin");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_asinh '(' expression ')'
      { perm_string tn = perm_string::literal("$asinh");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_atan '(' expression ')'
      { perm_string tn = perm_string::literal("$atan");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_atanh '(' expression ')'
      { perm_string tn = perm_string::literal("$atanh");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_atan2 '(' expression ',' expression ')'
      { perm_string tn = perm_string::literal("$atan2");
	PECallFunction*tmp = make_call_function(tn, $3, $5);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_ceil '(' expression ')'
      { perm_string tn = perm_string::literal("$ceil");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_cos '(' expression ')'
      { perm_string tn = perm_string::literal("$cos");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_cosh '(' expression ')'
      { perm_string tn = perm_string::literal("$cosh");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_exp '(' expression ')'
      { perm_string tn = perm_string::literal("$exp");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_floor '(' expression ')'
      { perm_string tn = perm_string::literal("$floor");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_hypot '(' expression ',' expression ')'
      { perm_string tn = perm_string::literal("$hypot");
	PECallFunction*tmp = make_call_function(tn, $3, $5);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_ln '(' expression ')'
      { perm_string tn = perm_string::literal("$ln");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_log '(' expression ')'
      { perm_string tn = perm_string::literal("$log10");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_pow '(' expression ',' expression ')'
      { perm_string tn = perm_string::literal("$pow");
        PECallFunction*tmp = make_call_function(tn, $3, $5);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_sin '(' expression ')'
      { perm_string tn = perm_string::literal("$sin");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_sinh '(' expression ')'
      { perm_string tn = perm_string::literal("$sinh");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_sqrt '(' expression ')'
      { perm_string tn = perm_string::literal("$sqrt");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_tan '(' expression ')'
      { perm_string tn = perm_string::literal("$tan");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_tanh '(' expression ')'
      { perm_string tn = perm_string::literal("$tanh");
	PECallFunction*tmp = make_call_function(tn, $3);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  /* These mathematical functions are conveniently expressed as unary
     and binary expressions. They behave much like unary/binary
     operators, even though they are parsed as functions.  */

  | K_abs '(' expression ')'
      { PEUnary*tmp = new PEUnary('m', $3);
        FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_max '(' expression ',' expression ')'
      { PEBinary*tmp = new PEBinary('M', $3, $5);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  | K_min '(' expression ',' expression ')'
      { PEBinary*tmp = new PEBinary('m', $3, $5);
	FILE_NAME(tmp,@1);
	$$ = tmp;
      }

  /* Parenthesized expressions are primaries. */

  | '(' expr_mintypmax ')'
      { if (PEBinary*bin = dynamic_cast<PEBinary*>($2))
              bin->mark_parenthesized();
        $$ = $2; }

  /* A blocking assignment may be used as an expression only when it is
     enclosed in parentheses (IEEE 1800-2017 11.3.6). Keep this in the
     primary grammar so the ordinary statement assignment remains
     unambiguous and an unparenthesized assignment chain stays illegal. */
  | '(' lpvalue '=' expression ')'
      { PEAssignExpr*tmp = new PEAssignExpr('=', $2, $4);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }
  | '(' lpvalue compressed_operator expression ')'
      { PEAssignExpr*tmp = new PEAssignExpr($3, $2, $4);
	FILE_NAME(tmp, @3);
	$$ = tmp;
      }

  /* Various kinds of concatenation expressions. */

  | '{' expression_list_proper '}'
      { PEConcat*tmp = new PEConcat(*$2);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  | '{' expression_list_proper '}' '[' expression ']'
      { PEConcat*base = new PEConcat(*$2);
	FILE_NAME(base, @1);
	delete $2;
	index_component_t idx;
	idx.sel = index_component_t::SEL_BIT;
	idx.msb = $5;
	PEPostSelect*tmp = new PEPostSelect(base, idx);
	FILE_NAME(tmp, @4);
	$$ = tmp;
      }
  | '{' expression_list_proper '}' '[' expression ':' expression ']'
      { PEConcat*base = new PEConcat(*$2);
	FILE_NAME(base, @1);
	delete $2;
	index_component_t idx;
	idx.sel = index_component_t::SEL_PART;
	idx.msb = $5;
	idx.lsb = $7;
	PEPostSelect*tmp = new PEPostSelect(base, idx);
	FILE_NAME(tmp, @4);
	$$ = tmp;
      }
  | '{' expression_list_proper '}' '[' expression K_PO_POS expression ']'
      { PEConcat*base = new PEConcat(*$2);
	FILE_NAME(base, @1);
	delete $2;
	index_component_t idx;
	idx.sel = index_component_t::SEL_IDX_UP;
	idx.msb = $5;
	idx.lsb = $7;
	PEPostSelect*tmp = new PEPostSelect(base, idx);
	FILE_NAME(tmp, @4);
	$$ = tmp;
      }
  | '{' expression_list_proper '}' '[' expression K_PO_NEG expression ']'
      { PEConcat*base = new PEConcat(*$2);
	FILE_NAME(base, @1);
	delete $2;
	index_component_t idx;
	idx.sel = index_component_t::SEL_IDX_DO;
	idx.msb = $5;
	idx.lsb = $7;
	PEPostSelect*tmp = new PEPostSelect(base, idx);
	FILE_NAME(tmp, @4);
	$$ = tmp;
      }
  | '{' expression '{' expression_list_proper '}' '}'
      { PExpr*rep = $2;
	PEConcat*tmp = new PEConcat(*$4, rep);
	FILE_NAME(tmp, @1);
	delete $4;
	$$ = tmp;
      }
  | '{' expression '{' expression_list_proper '}' error '}'
      { PExpr*rep = $2;
	PEConcat*tmp = new PEConcat(*$4, rep);
	FILE_NAME(tmp, @1);
	delete $4;
	$$ = tmp;
	yyerror(@5, "error: Syntax error between internal '}' "
		"and closing '}' of repeat concatenation.");
	yyerrok;
      }

  | '{' '}'
      { // This is the empty queue syntax.
	if (gn_system_verilog()) {
	      std::list<PExpr*> empty_list;
	      PEConcat*tmp = new PEConcat(empty_list);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	} else {
	      yyerror(@1, "error: Concatenations are not allowed to be empty.");
	      $$ = 0;
	}
      }

  /* Cast expressions are primaries */

  | expr_primary '\'' '(' expression ')'
      { PExpr*base = $4;
	if (pform_requires_sv(@1, "Size cast")) {
	      PExpr*tmp = 0;
	      /* IEEE 1800-2017 6.23 permits a type() reference anywhere a
	       * type name can be used, including as a cast target. */
	      if (PETypename*type_expr = dynamic_cast<PETypename*>($1)) {
		    if (dynamic_cast<type_reference_t*>(type_expr->get_type())) {
			  tmp = new PECastType(type_expr->get_type(), base);
			  FILE_NAME(tmp, @1);
			  delete $1;
		    }
	      }
	      if (!tmp)
		    tmp = pform_self_package_type_cast(@1, $1, base);
	      data_type_t*cast_type = tmp ? 0 : class_scoped_type_of_ident(@1, $1);
	      if (cast_type) {
		    // `C::enum_t'(x)' names a class-scoped type (IEEE 6.24.1).
		    delete $1;
		    tmp = new PECastType(cast_type, base);
		    FILE_NAME(tmp, @1);
	      }
	      if (tmp) {
	            $$ = tmp;
	      } else {
	            tmp = new PECastSize($1, base);
	            FILE_NAME(tmp, @1);
	            $$ = tmp;
	      }
	} else {
	      $$ = base;
	}
      }

  | simple_type_or_string '\'' '(' expression ')'
      { PExpr*base = $4;
	if (pform_requires_sv(@1, "Type cast")) {
	      PECastType*tmp = new PECastType($1, base);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	} else {
	      $$ = base;
	}
      }
  | signing '\'' '(' expression ')'
      { PExpr*base = $4;
	if (pform_requires_sv(@1, "Signing cast")) {
	      PECastSign*tmp = new PECastSign($1, base);
	      FILE_NAME(tmp, @1);
	      $$ = tmp;
	} else {
	      $$ = base;
	}
      }

  | K_const '\'' '(' expression ')'
      { std::list<named_pexpr_t> args;
	named_pexpr_t arg;
	arg.parm = $4;
	args.push_back(arg);
	PECallFunction*tmp = new PECallFunction(
	      lex_strings.make("$ivl_const_cast"), args);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* Aggregate literals are primaries. */

  | assignment_pattern
      { $$ = $1; }

  /* Phase 63b/B7 (real impl): tagged-union constructor expression
     IEEE 1800-2017 Â§6.13:  tagged TAG VALUE  or  tagged TAG  (void tag).
     Lower to a named assignment-pattern with one entry, so existing
     struct/union elaboration handles it.  Tag-set tracking is still
     advisory (no runtime mismatch enforcement) â€” see B7 plan. */
  | K_tagged IDENTIFIER expr_primary
      { pform_requires_sv(@1, "tagged-union constructor");
	std::list<std::pair<perm_string,PExpr*> > pat;
	pat.push_back(std::make_pair(lex_strings.make($2), $3));
	PEAssignPattern*tmp = new PEAssignPattern(pat);
	FILE_NAME(tmp, @1);
	delete[] $2;
	$$ = tmp;
      }
  | K_tagged IDENTIFIER %prec UNARY_PREC
      { pform_requires_sv(@1, "tagged-union void constructor");
	/* Void-tag form: `tagged TAG` with no value.  Lower to an
	   empty named pattern; downstream elab keeps default values. */
	std::list<std::pair<perm_string,PExpr*> > pat;
	pat.push_back(std::make_pair(lex_strings.make($2),
				     (PExpr*)new PENumber(new verinum((uint64_t)0,32))));
	PEAssignPattern*tmp = new PEAssignPattern(pat);
	FILE_NAME(tmp, @1);
	delete[] $2;
	$$ = tmp;
      }

  /* Type-prefixed assignment pattern: T'{expr, expr, ...} or T'{key: val, ...}.
     IEEE 1800-2012 Â§10.9. Preserve the prefix as a type cast so elaboration
     can use it as the assignment pattern's required target-type context.
     The lexer token K_LP already includes the apostrophe and opening brace,
     so assignment_pattern immediately follows its expression type. */
  | assignment_pattern_expression_type assignment_pattern
      { PECastType*tmp = new PECastType($1, $2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* SystemVerilog supports streaming concatenation */
  | streaming_concatenation
      { $$ = $1; }

  | K_null
      { PENull*tmp = new PENull;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  ;

  /* A tf_item_list is shared between functions and tasks to match
     declarations of ports. We check later to make sure there are no
     output or inout ports actually used for functions. */
tf_item_list_opt /* IEEE1800-2017: A.2.7 */
  : tf_item_list %prec block_item_decls_done
      { $$ = $1; }
  | %prec block_item_decls_done
      { $$ = 0; }
  ;

tf_item_list /* IEEE1800-2017: A.2.7 */
  : tf_item_declaration
      { $$ = $1; }
  | tf_item_list tf_item_declaration
      { if ($1 && $2) {
	      std::vector<pform_tf_port_t>*tmp = $1;
	      size_t s1 = tmp->size();
	      tmp->resize(s1 + $2->size());
	      for (size_t idx = 0 ; idx < $2->size() ; idx += 1)
		    tmp->at(s1+idx) = $2->at(idx);
	      delete $2;
	      $$ = tmp;
	} else if ($1) {
	      $$ = $1;
	} else {
	      $$ = $2;
	}
      }
 ;

tf_item_declaration /* IEEE1800-2017: A.2.7 */
  : tf_port_declaration { $$ = $1; }
  | block_item_decl     { $$ = 0; }
  /* Prefer the declaration-list path for a leading Verilog `reg`
     declaration. Without this explicit token-prefixed form, the empty
     K_const_opt reduction in block_item_decl loses a reduce/reduce conflict
     to the empty tf_item_list_opt production, so a following localparam is
     misparsed as a statement (ivtest decl_before_use6). */
  | K_reg unsigned_signed_opt dimensions_opt list_of_variable_decl_assignments ';'
      { vector_type_t*data_type =
	      new vector_type_t(IVL_VT_LOGIC, $2, $3);
	FILE_NAME(data_type, @1);
	pform_make_var(@1, $4, data_type, attributes_in_context, false);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	$$ = 0;
      }
  /* Preserve Icarus's `reg <data_type> name;` extension after the explicit
     K_reg shift above has selected the declaration-list path. */
  | K_reg data_type list_of_variable_decl_assignments ';'
      { if ($2)
	      pform_make_var(@2, $3, $2, attributes_in_context, false);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	$$ = 0;
      }
  ;

  /* A gate_instance is a module instantiation or a built in part
     type. In any case, the gate has a set of connections to ports. */
gate_instance
  : IDENTIFIER '(' port_conn_expression_list_with_nuls ')'
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = $3;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  /* Degenerate modules and user-type declarations may appear with no
     port list. The module/type distinction is resolved later. */
  | IDENTIFIER
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->no_port_list = true;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  | IDENTIFIER dimensions '(' port_conn_expression_list_with_nuls ')'
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = $4;
	tmp->ranges = $2;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  | '(' port_conn_expression_list_with_nuls ')'
      { lgate*tmp = new lgate;
	tmp->name = "";
	tmp->parms = $2;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* Degenerate modules can have no ports. */

  | IDENTIFIER dimensions
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->no_port_list = true;
	tmp->ranges = $2;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  /* A user-type variable declaration parsed through the no-port
     instantiation shape can carry a declaration initializer
     (`type_t v = expr;`). pform_make_modgates reinterprets it; a real
     module instantiation with an initializer is rejected there. */
  | IDENTIFIER '=' expression
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->decl_init = $3;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  | IDENTIFIER dimensions '=' expression
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->ranges = $2;
	tmp->decl_init = $4;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  /* `new` is not derivable from `expression` (class_new/dynamic_array_new
     live only in var_decl_initializer_opt), so a module-level
     `C c = new;` / `T d = new[n];` committed to this instantiation shape
     needs its own alternatives (ivtest sv_class_* cluster). */
  | IDENTIFIER '=' class_new
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->decl_init = $3;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  | IDENTIFIER dimensions '=' dynamic_array_new
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->ranges = $2;
	tmp->decl_init = $4;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  /* Modules can also take ports by port-name expressions. */

  | IDENTIFIER '(' port_name_list ')'
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = $3;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  | IDENTIFIER dimensions '(' port_name_list ')'
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = $4;
	tmp->ranges = $2;
	FILE_NAME(tmp, @1);
	delete[]$1;
	$$ = tmp;
      }

  | IDENTIFIER '(' error ')'
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	FILE_NAME(tmp, @1);
	yyerror(@2, "error: Syntax error in instance port "
	        "expression(s).");
	delete[]$1;
	$$ = tmp;
      }

  | IDENTIFIER dimensions '(' error ')'
      { lgate*tmp = new lgate;
	tmp->name = $1;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->ranges = $2;
	FILE_NAME(tmp, @1);
	yyerror(@3, "error: Syntax error in instance port "
	        "expression(s).");
	delete[]$1;
	$$ = tmp;
      }

  /* Instance name same as type name: e.g. "clk_rst_if clk_rst_if(...)" */
  | TYPE_IDENTIFIER '(' port_conn_expression_list_with_nuls ')'
      { lgate*tmp = new lgate;
	tmp->name = $1.text;
	tmp->parms = $3;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | TYPE_IDENTIFIER '(' port_name_list ')'
      { lgate*tmp = new lgate;
	tmp->name = $1.text;
	tmp->parms = 0;
	tmp->parms_by_name = $3;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | TYPE_IDENTIFIER
      { lgate*tmp = new lgate;
	tmp->name = $1.text;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	tmp->no_port_list = true;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | TYPE_IDENTIFIER dimensions '(' port_conn_expression_list_with_nuls ')'
      { lgate*tmp = new lgate;
	tmp->name = $1.text;
	tmp->parms = $4;
	tmp->ranges = $2;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | TYPE_IDENTIFIER dimensions '(' port_name_list ')'
      { lgate*tmp = new lgate;
	tmp->name = $1.text;
	tmp->parms = 0;
	tmp->parms_by_name = $4;
	tmp->ranges = $2;
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | TYPE_IDENTIFIER '(' error ')'
      { lgate*tmp = new lgate;
	tmp->name = $1.text;
	tmp->parms = 0;
	tmp->parms_by_name = 0;
	FILE_NAME(tmp, @1);
	yyerror(@2, "error: Syntax error in instance port "
	        "expression(s).");
	$$ = tmp;
      }
  ;

gate_instance_list
  : gate_instance_list ',' gate_instance
      { $1->push_back(*$3);
	delete $3;
	$$ = $1;
      }
  | gate_instance
      { $$ = new std::vector<lgate>(1, *$1);
	delete $1;
      }
  ;

/* Factor the leading parenthesis so it can be distinguished from a
   UDP drive strength without hiding the anonymous-instance form. */
anonymous_gate_instance_list
  : '(' port_conn_expression_list_with_nuls ')'
      { lgate tmp;
	tmp.name = "";
	tmp.parms = $2;
	FILE_NAME(&tmp, @1);
	$$ = new std::vector<lgate>(1, tmp);
      }
  | anonymous_gate_instance_list ',' gate_instance
      { $1->push_back(*$3);
	delete $3;
	$$ = $1;
      }
  ;

gatetype
  : K_and    { $$ = PGBuiltin::AND; }
  | K_nand   { $$ = PGBuiltin::NAND; }
  | K_or     { $$ = PGBuiltin::OR; }
  | K_nor    { $$ = PGBuiltin::NOR; }
  | K_xor    { $$ = PGBuiltin::XOR; }
  | K_xnor   { $$ = PGBuiltin::XNOR; }
  | K_buf    { $$ = PGBuiltin::BUF; }
  | K_bufif0 { $$ = PGBuiltin::BUFIF0; }
  | K_bufif1 { $$ = PGBuiltin::BUFIF1; }
  | K_not    { $$ = PGBuiltin::NOT; }
  | K_notif0 { $$ = PGBuiltin::NOTIF0; }
  | K_notif1 { $$ = PGBuiltin::NOTIF1; }
  ;

switchtype
  : K_nmos     { $$ = PGBuiltin::NMOS; }
  | K_rnmos    { $$ = PGBuiltin::RNMOS; }
  | K_pmos     { $$ = PGBuiltin::PMOS; }
  | K_rpmos    { $$ = PGBuiltin::RPMOS; }
  | K_cmos     { $$ = PGBuiltin::CMOS; }
  | K_rcmos    { $$ = PGBuiltin::RCMOS; }
  | K_tran     { $$ = PGBuiltin::TRAN; }
  | K_rtran    { $$ = PGBuiltin::RTRAN; }
  | K_tranif0  { $$ = PGBuiltin::TRANIF0; }
  | K_tranif1  { $$ = PGBuiltin::TRANIF1; }
  | K_rtranif0 { $$ = PGBuiltin::RTRANIF0; }
  | K_rtranif1 { $$ = PGBuiltin::RTRANIF1; }
  ;


  /* A general identifier is a hierarchical name, with the right most
     name the base of the identifier. This rule builds up a
     hierarchical name from the left to the right, forming a list of
     names. */

hierarchy_identifier
  : IDENTIFIER %prec pattern_subject_identifier
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	delete[]$1;
      }
  | TYPE_IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1.text)));
	delete[]$1.text;
      }
    /* An interface INSTANCE may be named after its own interface type
       (`rstmgr_if rstmgr_if(...)', `tl_if tl_if(...)'), which is pervasive in
       OpenTitan DV. The lexer then hands the name back as TYPE_IDENTIFIER, and
       `expr_primary: TYPE_IDENTIFIER' -- declared earlier, so it wins the
       reduce/reduce -- swallowed it. Member access still parsed, but the result
       could not be indexed and was not a valid l-value:

	   assign w = rstmgr_if.resets_o;      // accepted
	   assign w = rstmgr_if.resets_o[0];   // syntax error
	   rstmgr_if.resets_o = 4'd1;          // syntax error

       Spelling the two-token form as one production gives the parser a SHIFT at
       the TYPE_IDENTIFIER decision point, and bison prefers shift over reduce,
       so expr_primary keeps winning wherever a `.' does NOT follow -- which is
       what that rule exists for (type names as parameter actuals, e.g.
       uvm_object_registry #(uvm_pool #(KEY,T))). */
  | TYPE_IDENTIFIER '.' IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1.text)));
	$$->push_back(name_component_t(lex_strings.make($3)));
	delete[]$1.text;
	delete[]$3;
      }
  /* local::var â€” retain the qualifier for inline-constraint binding. */
  | K_local K_SCOPE_RES IDENTIFIER
      { check_local_scope_qualifier(@1);
	$$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($3)));
	$$->back().local_scope = true;
	delete[]$3;
      }
  | K_local K_SCOPE_RES TYPE_IDENTIFIER
      { check_local_scope_qualifier(@1);
	$$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($3.text)));
	$$->back().local_scope = true;
	delete[]$3.text;
      }
  | K_local K_SCOPE_RES K_this
      { check_local_scope_qualifier(@1);
	$$ = new pform_name_t;
	$$->push_back(name_component_t(perm_string::literal(THIS_TOKEN)));
	$$->back().local_scope = true;
      }
  | K_local K_SCOPE_RES K_super
      { check_local_scope_qualifier(@1);
	$$ = new pform_name_t;
	$$->push_back(name_component_t(perm_string::literal(SUPER_TOKEN)));
	$$->back().local_scope = true;
      }
  | hierarchy_identifier '.' IDENTIFIER
      { pform_name_t * tmp = $1;
	tmp->push_back(name_component_t(lex_strings.make($3)));
	delete[]$3;
	$$ = tmp;
      }
  | hierarchy_identifier '.' TYPE_IDENTIFIER
      { pform_name_t * tmp = $1;
	tmp->push_back(name_component_t(lex_strings.make($3.text)));
	delete[]$3.text;
	$$ = tmp;
      }
  | hierarchy_identifier '[' expression ']'
      { pform_name_t * tmp = $1;
	bind_queue_last_placeholders_($1, nullptr, @2, @4, $3);
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_BIT;
	itmp.msb = $3;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  | hierarchy_identifier '[' '$' ']'
      { pform_requires_sv(@3, "Last element expression ($)");
	bind_queue_last_placeholders_($1, nullptr, @2, @4);
        pform_name_t * tmp = $1;
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_BIT_LAST;
	itmp.msb = 0;
	itmp.lsb = 0;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  | hierarchy_identifier '[' expression ':' expression ']'
      { pform_name_t * tmp = $1;
	PExpr*last_offset = take_last_minus_offset_($5);
	bind_queue_last_placeholders_($1, nullptr, @2, @6);
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = last_offset ? index_component_t::SEL_PART_LAST
			       : index_component_t::SEL_PART;
	itmp.msb = $3;
	itmp.lsb = last_offset ? last_offset : $5;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  | hierarchy_identifier '[' '$' ':' expression ']'
      { pform_requires_sv(@3, "Queue slice [$:hi]");
	bind_queue_last_placeholders_($1, nullptr, @2, @6);
	pform_name_t * tmp = $1;
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_PART_LEFT_LAST;
	itmp.msb = 0;
	itmp.lsb = $5;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  | hierarchy_identifier '[' expression ':' '$' ']'
      { pform_requires_sv(@5, "Queue slice [lo:$]");
	bind_queue_last_placeholders_($1, nullptr, @2, @6);
	pform_name_t * tmp = $1;
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_PART_LAST;
	itmp.msb = $3;  /* lo index */
	itmp.lsb = 0;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  | hierarchy_identifier '[' expression K_PO_POS expression ']'
      { pform_name_t * tmp = $1;
	bind_queue_last_placeholders_($1, nullptr, @2, @6);
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_IDX_UP;
	itmp.msb = $3;
	itmp.lsb = $5;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  | hierarchy_identifier '[' expression K_PO_NEG expression ']'
      { pform_name_t * tmp = $1;
	bind_queue_last_placeholders_($1, nullptr, @2, @6);
	name_component_t&tail = tmp->back();
	index_component_t itmp;
	itmp.sel = index_component_t::SEL_IDX_DO;
	itmp.msb = $3;
	itmp.lsb = $5;
	tail.index.push_back(itmp);
	$$ = tmp;
      }
  ;

/*
 * Foreach array targets may be hierarchical member paths, but the loop index
 * list syntax uses [] and must not be consumed as part-select syntax here.
 */
foreach_array_identifier
  : IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	delete[]$1;
      }
  | K_this
      { $$ = pform_create_this(); }
  | TYPE_IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1.text)));
	delete[]$1.text;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	$$->push_back(name_component_t(lex_strings.make($3)));
	delete[]$1;
	delete[]$3;
      }

    /* The lexer hands back PACKAGE_IDENTIFIER, not IDENTIFIER, for a
       package it has already seen, so the IDENTIFIER K_SCOPE_RES form
       above never fires for a real package-qualified foreach target
       (`foreach (pkg::q[i])'). Without these the whole production fails
       to match and the statement dies as a bare "syntax error". */
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t($1->pscope_name()));
	$$->push_back(name_component_t(lex_strings.make($3)));
	delete[]$3;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t($1->pscope_name()));
	$$->push_back(name_component_t(lex_strings.make($3.text)));
	delete[]$3.text;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1)));
	$$->push_back(name_component_t(lex_strings.make($3.text)));
	delete[]$1;
	delete[]$3.text;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1.text)));
	$$->push_back(name_component_t(lex_strings.make($3)));
	delete[]$1.text;
	delete[]$3;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { $$ = new pform_name_t;
	$$->push_back(name_component_t(lex_strings.make($1.text)));
	$$->push_back(name_component_t(lex_strings.make($3.text)));
	delete[]$1.text;
	delete[]$3.text;
      }
  | foreach_array_identifier '.' IDENTIFIER
      { pform_name_t*tmp = $1;
	tmp->push_back(name_component_t(lex_strings.make($3)));
	delete[]$3;
	$$ = tmp;
      }
  | foreach_array_identifier '.' TYPE_IDENTIFIER
      { pform_name_t*tmp = $1;
	tmp->push_back(name_component_t(lex_strings.make($3.text)));
	delete[]$3.text;
	$$ = tmp;
      }
  ;

  /* This is a list of identifiers. The result is a list of strings,
     each one of the identifiers in the list. These are simple,
     non-hierarchical names separated by ',' characters. */
list_of_identifiers
  : IDENTIFIER
      { $$ = list_from_identifier($1, @1.lexical_pos); }
  | list_of_identifiers ',' IDENTIFIER
      { $$ = list_from_identifier($1, $3, @3.lexical_pos); }
  ;

list_of_port_identifiers
  : IDENTIFIER dimensions_opt
      { $$ = make_port_list($1, @1.lexical_pos, $2, 0); }
  | list_of_port_identifiers ',' IDENTIFIER dimensions_opt
      { $$ = make_port_list($1, $3, @3.lexical_pos, $4, 0); }
  ;

list_of_variable_port_identifiers
  : IDENTIFIER dimensions_opt initializer_opt
      { $$ = make_port_list($1, @1.lexical_pos, $2, $3); }
  | list_of_variable_port_identifiers ',' IDENTIFIER dimensions_opt initializer_opt
      { $$ = make_port_list($1, $3, @3.lexical_pos, $4, $5); }
  ;


  /* The list_of_ports and list_of_port_declarations rules are the
     port list formats for module ports. The list_of_ports_opt rule is
     only used by the module start rule.

     The first, the list_of_ports, is the 1364-1995 format, a list of
     port names, including .name() syntax.

     The list_of_port_declarations the 1364-2001 format, an in-line
     declaration of the ports.

     In both cases, the list_of_ports and list_of_port_declarations
     returns an array of Module::port_t* items that include the name
     of the port internally and externally. The actual creation of the
     nets/variables is done in the declaration, whether internal to
     the port list or in amongst the module items. */

list_of_ports
  : port_opt
      { std::vector<Module::port_t*>*tmp = new std::vector<Module::port_t*>(1);
	(*tmp)[0] = $1;
	$$ = tmp;
      }
  | list_of_ports ',' port_opt
      { std::vector<Module::port_t*>*tmp = $1;
	tmp->push_back($3);
	$$ = tmp;
      }
  ;

list_of_port_declarations
  : port_declaration
      { std::vector<Module::port_t*>*tmp = new std::vector<Module::port_t*>(1);
	(*tmp)[0] = $1;
	$$ = tmp;
      }
  | port_direction_opt '.' IDENTIFIER '(' expression_opt ')'
      { std::vector<Module::port_t*>*tmp = new std::vector<Module::port_t*>;
        NetNet::PortType direction = $1 == NetNet::PIMPLICIT
              ? port_declaration_context.port_type : $1;
        Module::port_t* port = module_declare_explicit_port(
              @3, $3, $5, direction);
        if (port) tmp->push_back(port);
        $$ = tmp;
        // As for an explicitly named port following a comma, its direction
        // is inherited by subsequent ports, but its expression does not
        // establish port-kind or data-type defaults.
        port_declaration_context.port_type = direction;
        port_declaration_context.port_net_type = NetNet::IMPLICIT;
        port_declaration_context.data_type = nullptr;
        port_declaration_context.user_nettype = nullptr;
        port_declaration_context.interconnect = false;
        port_declaration_context.event_type = false;
        port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;
      }
  | list_of_port_declarations ',' port_declaration
      { std::vector<Module::port_t*>*tmp = $1;
	tmp->push_back($3);
	$$ = tmp;
      }
  | list_of_port_declarations ',' IDENTIFIER dimensions_opt initializer_opt
      { std::vector<Module::port_t*> *ports = $1;

	Module::port_t* port;
	port = module_declare_port_continuation(@3, $3, $4, $5, nullptr);
	ports->push_back(port);
	$$ = ports;
      }
  | list_of_port_declarations ',' attribute_instance_list IDENTIFIER dimensions_opt initializer_opt
      { std::vector<Module::port_t*> *ports = $1;

	Module::port_t* port;
	port = module_declare_port_continuation(@4, $4, $5, $6, $3);
	ports->push_back(port);
	$$ = ports;
      }
  | list_of_port_declarations ',' port_direction_opt '.' IDENTIFIER '(' expression_opt ')'
      { std::vector<Module::port_t*> *ports = $1;
        NetNet::PortType direction = $3 == NetNet::PIMPLICIT
              ? port_declaration_context.port_type : $3;
        Module::port_t* port = module_declare_explicit_port(
              @5, $5, $7, direction);
        if (port) ports->push_back(port);
        // An explicitly named port contributes only its direction to the
        // following port. Its expression does not establish inherited
        // port-kind or data-type defaults.
        port_declaration_context.port_type = direction;
        port_declaration_context.port_net_type = NetNet::IMPLICIT;
        port_declaration_context.data_type = nullptr;
        port_declaration_context.user_nettype = nullptr;
        port_declaration_context.interconnect = false;
        port_declaration_context.event_type = false;
        port_declaration_context.assertion_kind = Module::port_t::AssertionKind::NONE;
      }
  | list_of_port_declarations ','
      { yyerror(@2, "error: Superfluous comma in port declaration list."); }
  | list_of_port_declarations ';'
      { yyerror(@2, "error: ';' is an invalid port declaration separator."); }
  ;

/*
 * Keep class-scoped typedef references separate from ps_type_identifier and
 * define this rule later in the grammar so reduce/reduce conflicts prefer
 * TYPE::member expression forms when ambiguous.
 */
class_scoped_type_identifier
  : TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER
      { $$ = make_class_scoped_typeref(@1, @3, $1.type, $3);
	delete[] $1.text;
	delete[] $3;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER
      { $$ = make_class_scoped_typeref(@1, @3, $1.type, $3.text);
	delete[] $1.text;
	delete[] $3.text;
      }
  ;

/* A specialized class-scoped typedef is a complete type in module variable
   declarations and function return types. */
parameterized_class_scoped_type_identifier
  : TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER
      { $$ = make_class_scoped_typeref(@1, @4, $1.type, $4, nullptr, $2);
	delete[] $1.text;
	delete[] $4;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER
      { $$ = make_class_scoped_typeref(@1, @4, $1.type, $4.text, nullptr, $2);
	delete[] $1.text;
	delete[] $4.text;
      }
  | package_type_identifier_base type_parameter_value K_SCOPE_RES IDENTIFIER
      { $$ = make_class_scoped_typeref(@1, @4, $1.type, $4, $1.package, $2);
	delete[] $1.text;
	delete[] $4;
      }
  | package_type_identifier_base type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER
      { $$ = make_class_scoped_typeref(@1, @4, $1.type, $4.text, $1.package, $2);
	delete[] $1.text;
	delete[] $4.text;
      }
  ;

/* Assertion formal types use the existing checker port representation for
   instance lowering, with a separate kind for declaration type inheritance. */
checker_assertion_formal_type
  : K_sequence { $$ = Module::port_t::AssertionKind::SEQUENCE; }
  | K_property { $$ = Module::port_t::AssertionKind::PROPERTY; }
  ;

  // All of port direction, port kind and data type are optional, but at least
  // one has to be specified, so we need multiple rules.
port_declaration
  : port_direction K_event IDENTIFIER dimensions_opt initializer_opt
      { $$ = module_declare_event_port(@3, $3, $1, $4, $5); }
  | K_event IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@1, "ANSI event port");
	$$ = module_declare_event_port(
	      @2, $2, port_declaration_context.port_type, $3, $4);
      }
  | port_direction NETTYPE_IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { pform_set_nettype_referenced(@2, $2.type);
	$$ = module_declare_nettype_port(@3, $3, $1, $2.type,
					 $4, $5, nullptr);
	delete[]$2.text;
      }
  | NETTYPE_IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@2, "Partial ANSI user-defined nettype port");
	pform_set_nettype_referenced(@1, $1.type);
	$$ = module_declare_nettype_port(
	      @2, $2, port_declaration_context.port_type, $1.type,
	      $3, $4, nullptr);
	delete[]$1.text;
      }
  | port_direction K_interconnect interconnect_implicit_type IDENTIFIER dimensions_opt initializer_opt
      { $$ = module_declare_interconnect_port(@4, $4, $1, $3,
					    $5, $6, nullptr); }
  | K_interconnect interconnect_implicit_type IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@3, "Partial ANSI interconnect port");
	$$ = module_declare_interconnect_port(
	      @3, $3, port_declaration_context.port_type, $2,
	      $4, $5, nullptr);
      }
  | port_direction K_interconnect data_type IDENTIFIER dimensions_opt initializer_opt
      { yyerror(@2, "error: Interconnect nets cannot have an explicit data type.");
	delete $3;
	vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @2);
	$$ = module_declare_interconnect_port(@4, $4, $1, tmp,
					    $5, $6, nullptr);
      }
  | K_interconnect data_type IDENTIFIER dimensions_opt initializer_opt
      { yyerror(@1, "error: Interconnect nets cannot have an explicit data type.");
	delete $2;
	vector_type_t*tmp = new vector_type_t(IVL_VT_LOGIC, false, nullptr);
	tmp->implicit_flag = true;
	FILE_NAME(tmp, @1);
	$$ = module_declare_interconnect_port(
	      @3, $3, port_declaration_context.port_type, tmp,
	      $4, $5, nullptr);
      }
  | port_direction net_type_or_var_opt data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
      { if (pform_module_is_checker() && !$3)
	    yyerror(@1, "error: Checker formal with explicit direction must include a type.");
	$$ = module_declare_port(@4, $4, $1, $2, $3, $5, $6, nullptr);
      }
  | attribute_instance_list port_direction net_type_or_var_opt data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
      { if (pform_module_is_checker() && !$4)
	    yyerror(@2, "error: Checker formal with explicit direction must include a type.");
	$$ = module_declare_port(@5, $5, $2, $3, $4, $6, $7, $1);
      }
  | port_direction checker_assertion_formal_type IDENTIFIER dimensions_opt initializer_opt
      { $$ = module_declare_port(@3, $3, $1, NetNet::IMPLICIT,
				 nullptr, $4, $5, nullptr, $2);
      }
  | attribute_instance_list port_direction checker_assertion_formal_type IDENTIFIER dimensions_opt initializer_opt
      { $$ = module_declare_port(@4, $4, $2, NetNet::IMPLICIT,
				 nullptr, $5, $6, $1, $3);
      }
  | checker_assertion_formal_type IDENTIFIER dimensions_opt initializer_opt
      { $$ = module_declare_port(@2, $2, port_declaration_context.port_type,
				 NetNet::IMPLICIT, nullptr, $3, $4, nullptr, $1);
      }
  | attribute_instance_list checker_assertion_formal_type IDENTIFIER dimensions_opt initializer_opt
      { $$ = module_declare_port(@3, $3, port_declaration_context.port_type,
				 NetNet::IMPLICIT, nullptr, $4, $5, $1, $2);
      }
  | net_type_or_var data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@3, "Partial ANSI port declaration");
	$$ = module_declare_port(@3, $3, port_declaration_context.port_type,
			         $1, $2, $4, $5, nullptr);
      }
  | attribute_instance_list net_type_or_var data_type_or_implicit IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@4, "Partial ANSI port declaration");
	$$ = module_declare_port(@4, $4, port_declaration_context.port_type,
			         $2, $3, $5, $6, $1);
      }
  | data_type_or_implicit_no_opt IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@2, "Partial ANSI port declaration");
	$$ = module_declare_port(@2, $2, port_declaration_context.port_type,
			         NetNet::IMPLICIT, $1, $3, $4, nullptr);
      }
  | attribute_instance_list data_type_or_implicit_no_opt IDENTIFIER dimensions_opt initializer_opt
      { pform_requires_sv(@3, "Partial ANSI port declaration");
	$$ = module_declare_port(@3, $3, port_declaration_context.port_type,
			         NetNet::IMPLICIT, $2, $4, $5, $1);
      }
  /* An interface can be declared later in the same compilation unit, so
     its name is still an ordinary IDENTIFIER while this ANSI port is
     parsed. Treat the two-identifier form as an interface port; a visible
     typedef or interface is returned as TYPE_IDENTIFIER and follows the
     ordinary data-type rule above. */
  | IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { interface_type_t*it = new interface_type_t(lex_strings.make($1));
	FILE_NAME(it, @1);
	delete[] $1;
	pform_requires_sv(@2, "forward-referenced interface port");
	$$ = module_declare_port(@2, $2, NetNet::PINPUT,
			         NetNet::IMPLICIT, it, $3, $4, nullptr);
      }
  | attribute_instance_list IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { interface_type_t*it = new interface_type_t(lex_strings.make($2));
	FILE_NAME(it, @2);
	delete[] $2;
	pform_requires_sv(@3, "forward-referenced interface port");
	$$ = module_declare_port(@3, $3, NetNet::PINPUT,
			         NetNet::IMPLICIT, it, $4, $5, $1);
      }
  /* Phase 63a/A1: interface_port_header form per IEEE 1800 A.2.2.3.
     `counter_if.master dut_if` â€” interface_identifier '.' modport_identifier port_identifier.
     The modport name is recorded for elaboration; a forward-declared
     interface (IDENTIFIER not yet visible as TYPE_IDENTIFIER) goes
     through the same path. */
  | TYPE_IDENTIFIER '.' IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { perm_string ifname = lex_strings.make($1.text);
	interface_type_t*it = new interface_type_t(ifname);
	it->modport = lex_strings.make($3);
	FILE_NAME(it, @1);
	delete[] $1.text;
	delete[] $3;
	pform_requires_sv(@4, "interface_port_header");
	// An interface port is a handle whose member directions come from
	// the selected modport. Do not inherit the previous ANSI port's
	// scalar direction (or the initial inout default) for the handle
	// placeholder; in particular, interface-port arrays are legal.
	$$ = module_declare_port(@4, $4, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $5, $6, nullptr);
      }
  | attribute_instance_list TYPE_IDENTIFIER '.' IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { perm_string ifname = lex_strings.make($2.text);
	interface_type_t*it = new interface_type_t(ifname);
	it->modport = lex_strings.make($4);
	FILE_NAME(it, @2);
	delete[] $2.text;
	delete[] $4;
	pform_requires_sv(@5, "interface_port_header");
	$$ = module_declare_port(@5, $5, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $6, $7, $1);
      }
  | IDENTIFIER '.' IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { perm_string ifname = lex_strings.make($1);
	interface_type_t*it = new interface_type_t(ifname);
	it->modport = lex_strings.make($3);
	FILE_NAME(it, @1);
	delete[] $1;
	delete[] $3;
	pform_requires_sv(@4, "interface_port_header");
	$$ = module_declare_port(@4, $4, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $5, $6, nullptr);
      }
  | attribute_instance_list IDENTIFIER '.' IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { perm_string ifname = lex_strings.make($2);
	interface_type_t*it = new interface_type_t(ifname);
	it->modport = lex_strings.make($4);
	FILE_NAME(it, @2);
	delete[] $2;
	delete[] $4;
	pform_requires_sv(@5, "interface_port_header");
	$$ = module_declare_port(@5, $5, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $6, $7, $1);
      }
  | port_direction K_wreal IDENTIFIER
      { real_type_t*real_type = new real_type_t(real_type_t::REAL);
	FILE_NAME(real_type, @2);
	$$ = module_declare_port(@3, $3, $1, NetNet::WIRE,
				 real_type, nullptr, nullptr, nullptr);
      }
  | attribute_instance_list port_direction K_wreal IDENTIFIER
      { real_type_t*real_type = new real_type_t(real_type_t::REAL);
	FILE_NAME(real_type, @3);
	$$ = module_declare_port(@4, $4, $2, NetNet::WIRE,
				 real_type, nullptr, nullptr, $1);
      }
  /* M5-5: GENERIC interface ports (IEEE 1800-2017 25.3.3, A.2.2.3,
     `interface b` / `interface.mp b`). The port's actual interface
     type comes from the connected instance at each instantiation, so
     the pform records an interface_type_t with a NIL name; the type
     is resolved per instance at port-binding time from the actual. */
  | K_interface IDENTIFIER dimensions_opt initializer_opt
      { interface_type_t*it = new interface_type_t(perm_string());
	FILE_NAME(it, @1);
	pform_requires_sv(@2, "generic interface port");
	  /* An interface port is a handle, not a wire: input-kind
	     avoids the inout-vs-variable check on the placeholder. */
	$$ = module_declare_port(@2, $2, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $3, $4, nullptr);
      }
  | attribute_instance_list K_interface IDENTIFIER dimensions_opt initializer_opt
      { interface_type_t*it = new interface_type_t(perm_string());
	FILE_NAME(it, @2);
	pform_requires_sv(@3, "generic interface port");
	  /* An interface port is a handle, not a wire: input-kind
	     avoids the inout-vs-variable check on the placeholder. */
	$$ = module_declare_port(@3, $3, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $4, $5, $1);
      }
  | K_interface '.' IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { interface_type_t*it = new interface_type_t(perm_string());
	it->modport = lex_strings.make($3);
	FILE_NAME(it, @1);
	delete[] $3;
	pform_requires_sv(@4, "generic interface port");
	$$ = module_declare_port(@4, $4, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $5, $6, nullptr);
      }
  | attribute_instance_list K_interface '.' IDENTIFIER IDENTIFIER dimensions_opt initializer_opt
      { interface_type_t*it = new interface_type_t(perm_string());
	it->modport = lex_strings.make($4);
	FILE_NAME(it, @2);
	delete[] $4;
	pform_requires_sv(@5, "generic interface port");
	$$ = module_declare_port(@5, $5, NetNet::PINPUT,
				 NetNet::IMPLICIT, it, $6, $7, $1);
      }
  ;

  /*
   * The signed_opt rule will return "true" if K_signed is present,
   * for "false" otherwise. This rule corresponds to the declaration
   * defaults for reg/bit/logic.
   *
   * The signed_unsigned_opt rule with match K_signed or K_unsigned
   * and return true or false as appropriate. The default is
   * "true". This corresponds to the declaration defaults for
   * byte/shortint/int/longint.
   */
unsigned_signed_opt
  : K_signed   { $$ = true; }
  | K_unsigned { $$ = false; }
  |            { $$ = false; }
  ;

signed_unsigned_opt
  : K_signed   { $$ = true; }
  | K_unsigned { $$ = false; }
  |            { $$ = true; }
  ;

  /*
   * In some places we can take any of the 4 2-value atom-type
   * names. All the context needs to know if that type is its width.
   */
atom_type
  : K_byte     { $$ = atom_type_t::BYTE; }
  | K_shortint { $$ = atom_type_t::SHORTINT; }
  | K_int %prec sva_decl_expr_start { $$ = atom_type_t::INT; }
  | K_longint  { $$ = atom_type_t::LONGINT; }
  | K_integer  { $$ = atom_type_t::INTEGER; }
  | K_chandle  { $$ = atom_type_t::CHANDLE; }
  ;

  /* An lpvalue is the expression that can go on the left side of a
     procedural assignment. This rule handles only procedural
     assignments. It is more limited than the general expr_primary
     rule to reflect the rules for assignment l-values. */
lpvalue
  : hierarchy_identifier
      { PEIdent*tmp = pform_new_ident(@1, *$1);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete $1;
      }

  | class_hierarchy_identifier
      { PEIdent*tmp = new PEIdent(*$1, @1.lexical_pos);
	FILE_NAME(tmp, @1);
	$$ = tmp;
	delete $1;
      }

  | '{' expression_list_proper '}'
      { PEConcat*tmp = new PEConcat(*$2);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }

  /* Positional assignment patterns are also valid l-values (IEEE 1800
     2017/2023 10.9).  Their members are the corresponding destinations in
     a bit-stream assignment, so use the established concatenation l-value
     lowering.  Keyed patterns are intentionally absent from lpvalue. */
  | K_LP expression_list_proper '}'
      { PEConcat*tmp = new PEConcat(*$2);
	tmp->set_lvalue_pattern();
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }

  | streaming_concatenation
      { /* Phase 63a/A3: streaming-concatenation l-value reachable
	   only via this fallback; the dedicated statement-level rules
	   for `{<<N{x}} = rhs` rewrite the assignment directly. */
	pform_requires_sv(@1, "Streaming concatenation l-value");
	$$ = $1;
      }

  /* Package-scoped variable as lvalue: pkg::var = expr;
     Use package_scope (which calls lex_in_package_scope) so that the
     identifier is fetched in the correct package scope.  The reduce-reduce
     conflict with expr_primary: package_scope hierarchy_identifier is
     resolved by lookahead: '=' is only in FOLLOW(lpvalue), not
     FOLLOW(expr_primary), so bison picks lpvalue for assignment contexts. */
  | package_scope hierarchy_identifier
      { lex_in_package_scope(0);
	qualify_queue_last_placeholders_($1, $2, @2);
	$$ = pform_package_ident(@2, $1, $2);
	delete $2;
      }
  ;


  /* Continuous assignments have a list of individual assignments. */

cont_assign
  : lpvalue '=' expression
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($1);
	tmp->push_back($3);
	$$ = tmp;
      }
  ;

cont_assign_list
  : cont_assign_list ',' cont_assign
      { std::list<PExpr*>*tmp = $1;
	tmp->splice(tmp->end(), *$3);
	delete $3;
	$$ = tmp;
      }
  | cont_assign
      { $$ = $1; }
  ;

  /* This is the global structure of a module. A module is a start
     section, with optional ports, then an optional list of module
     items, and finally an end marker. */


  /* IEEE 1800-2017/2023 23.5: an extern module declaration is the module
     header alone. It is kept aside for a later definition, which either
     repeats a matching header or takes the extern ports with (.*). It is
     a description, not a module item: inside a module, `extern' already
     starts an extern task/function prototype. */
extern_module_declaration
  : K_extern module_start lifetime_opt module_identifier
      { if ($2 != K_module)
	      yyerror(@2, "error: Only a module can be declared extern "
			  "(IEEE 1800 23.5).");
	pform_startmodule(@2, $4, false, false, false, $3, nullptr);
	port_declaration_context_init();
      }
    module_package_import_list_opt
    module_parameter_port_list_opt
    module_port_list_opt ';'
      { pform_module_set_ports($8);
	pform_end_extern_module();
	delete[]$4;
      }
  ;

module
  : attribute_list_opt module_start lifetime_opt module_identifier
      { pform_startmodule(@2, $4, $2==K_program, $2==K_interface,
			  false, $3, $1);
        port_declaration_context_init();
      }
    module_package_import_list_opt
    module_parameter_port_list_opt
    module_port_list_opt
    module_attribute_foreign ';'
      { pform_module_set_ports($8);
	pform_check_extern_module_header();
      }
    timeunits_declaration_opt
      { pform_set_scope_timescale(@2); }
    module_item_list_opt
    module_end
      { Module::UCDriveType ucd;
	  // The lexor detected `unconnected_drive directives and
	  // marked what it found in the uc_drive variable. Use that
	  // to generate a UCD flag for the module.
	switch (uc_drive) {
	    case UCD_NONE:
	    default:
	      ucd = Module::UCD_NONE;
	      break;
	    case UCD_PULL0:
	      ucd = Module::UCD_PULL0;
	      break;
	    case UCD_PULL1:
	      ucd = Module::UCD_PULL1;
	      break;
	}
	  // Check that program/endprogram and module/endmodule
	  // keywords match.
	if ($2 != $15) {
	      switch ($2) {
		  case K_module:
		    yyerror(@15, "error: module not closed by endmodule.");
		    break;
		  case K_program:
		    yyerror(@15, "error: program not closed by endprogram.");
		    break;
		  case K_interface:
		    yyerror(@15, "error: interface not closed by endinterface.");
		    break;
		  default:
		    break;
	      }
	}
	pform_finish_fsm_pragmas(@15.first_column);
	pform_endmodule($4, in_celldefine, ucd);
      }
    label_opt
      { // Last step: check any closing name. This is done late so
	// that the parser can look ahead to detect the present
	// label_opt but still have the pform_endmodule() called
	// early enough that the lexor can know we are outside the
	// module.
	switch ($2) {
	    case K_module:
	      check_end_label(@17, "module", $4, $17);
	      break;
	    case K_program:
	      check_end_label(@17, "program", $4, $17);
	      break;
	    case K_interface:
	      check_end_label(@17, "interface", $4, $17);
	      break;
	    default:
	      break;
	}
	delete[]$4;
      }
  | attribute_list_opt K_program ';'
      { pform_set_anonymous_program(true); }
    anonymous_program_item_list_opt K_endprogram
      { pform_set_anonymous_program(false); }
  ;

/* Keep checker declarations separate from module/interface/program
   declarations so they can also be accepted as package items. */
checker_declaration
  : attribute_list_opt K_checker lifetime_opt module_identifier
      { pform_error_in_generate(@2, "checker declaration");
        pform_startmodule(@2, $4, false, false, true, $3, $1);
        port_declaration_context_init();
        port_declaration_context.port_type = NetNet::PINPUT;
      }
    module_package_import_list_opt
    module_parameter_port_list_opt
    module_port_list_opt
    module_attribute_foreign ';'
      { pform_module_set_ports($8); }
    timeunits_declaration_opt
      { pform_set_scope_timescale(@2); }
    module_item_list_opt
    K_endchecker
      { Module::UCDriveType ucd;
        switch (uc_drive) {
            case UCD_PULL0: ucd = Module::UCD_PULL0; break;
            case UCD_PULL1: ucd = Module::UCD_PULL1; break;
            case UCD_NONE:
            default: ucd = Module::UCD_NONE; break;
        }
        pform_finish_fsm_pragmas(@15.first_column);
        pform_endmodule($4, in_celldefine, ucd);
      }
    label_opt
      { check_end_label(@17, "checker", $4, $17);
        delete[]$4;
      }
  ;

  /* Modules start with a module/macromodule, program, or interface
     keyword, and end with an endmodule, endprogram, or endinterface
     keyword. The syntax for modules programs, and interfaces is
     almost identical, so let semantics sort out the differences. */
module_start
  : K_module
      { pform_error_in_generate(@1, "module declaration");
        $$ = K_module;
      }
  | K_macromodule
      { pform_error_in_generate(@1, "module declaration");
        $$ = K_module;
      }
  | K_program
      { pform_error_in_generate(@1, "program declaration");
        $$ = K_program;
      }
  | K_interface
      { pform_error_in_generate(@1, "interface declaration");
        $$ = K_interface;
      }
  ;

/* A package and a design unit occupy distinct global name spaces. The
   lexer classifies a previously declared package spelling as
   PACKAGE_IDENTIFIER, but it remains a valid design-unit identifier. */
module_identifier
  : IDENTIFIER { $$ = $1; }
  | PACKAGE_IDENTIFIER { $$ = dup_cstr($1->pscope_name().str()); }
  /* IEEE 1800-2017/2023 25.3, 33.3.1: an interface declaration also
     declares a type, so the lexer classifies a second same-named
     interface spelling as TYPE_IDENTIFIER. It remains a valid
     design-unit name in a declaration. */
  | TYPE_IDENTIFIER { $$ = $1.text; }
  ;

module_end
  : K_endmodule    { $$ = K_module; }
  | K_endprogram   { $$ = K_program; }
  | K_endinterface { $$ = K_interface; }
  ;

label_opt
  : ':' IDENTIFIER      { $$ = $2; }
  | ':' TYPE_IDENTIFIER { $$ = $2.text; } /* covergroup/class names become TYPE_IDENTIFIER */
  | ':' PACKAGE_IDENTIFIER
      { $$ = dup_cstr($2->pscope_name().str()); }
  | ':' K_new           { $$ = dup_cstr("new"); }
  |                     { $$ = 0; }
  ;

module_attribute_foreign
  : K_PSTAR IDENTIFIER K_integer IDENTIFIER '=' STRING ';' K_STARP { $$ = 0; }
  | { $$ = 0; }
  ;

module_port_list_opt
  : '(' list_of_ports ')'
      { $$ = $2; }
  | '(' list_of_port_declarations ')'
      { $$ = $2; }
  | '(' K_DOTSTAR ')'
      { pform_module_use_extern_ports(@2);
	$$ = 0;
      }
  |
      { $$ = 0; }
  | '(' error ')'
      { yyerror(@2, "Errors in port declarations.");
	yyerrok;
	$$ = 0;
      }
  ;

  /* Module declarations include optional ANSI style module parameter
     ports. These are simply advance ways to declare parameters, so
     that the port declarations may use them. */
module_parameter_port_list_opt
  :
  | '#' '('
      { fsm_parameter_port_decl = {};
	pform_start_parameter_port_list();
      }
    module_parameter_port_list_maybe ')'
      { finish_fsm_parameter_port_decl();
	pform_end_parameter_port_list();
      }
  ;

module_parameter_port_list_maybe
  :
  | module_parameter_port_list
  ;

type_param
  : K_type
      { param_is_type = true;
	param_type_restriction = type_parameter_restriction_t::NONE;
      }
  | K_type class_type_parameter_restriction
      { param_is_type = true;
	param_type_restriction = $2;
      }
  ;

module_parameter
  : parameter param_type parameter_assign
      { finish_fsm_parameter_port_decl();
	fsm_parameter_port_decl = {@2.last_column, @3.first_column, @3.last_column};
      }
  | localparam param_type parameter_assign
      { finish_fsm_parameter_port_decl();
	pform_requires_sv(@1, "Local parameter in module parameter port list");
      }
  ;

module_parameter_port_list
  : module_parameter
  | data_type_opt
      { param_data_type = $1;
        param_is_local = false;
        param_is_type = false;
      }
    parameter_assign
      { pform_requires_sv(@3, "Omitting initial `parameter` in parameter port "
			      "list");
      }
  | type_param
      { param_is_local = false; }
    parameter_assign
  | module_parameter_port_list ',' module_parameter
  | module_parameter_port_list ',' data_type_opt
      { if ($3) {
	      pform_requires_sv(@3, "Omitting `parameter`/`localparam` before "
				    "data type in parameter port list");
	      param_data_type = $3;
	      param_is_type = false;
        }
      }
    parameter_assign
      { if ($3)
	      finish_fsm_parameter_port_decl();
	else
	      fsm_parameter_port_decl.end = @5.last_column;
      }
  | module_parameter_port_list ',' type_param parameter_assign
      { finish_fsm_parameter_port_decl(); }
  ;

module_item

  /* Modules can contain further sub-module definitions. */
  : module
  | checker_declaration

  /* IEEE 1800-2023 17.7 / Syntax 17-1: a checker variable may be a free
     variable, `rand [const] data_declaration'. */
  | attribute_list_opt K_rand K_const_opt data_type list_of_variable_decl_assignments ';'
      { pform_checker_free_vars(@2, $5, $4, $3);
	delete $1;
      }

  | nettype_declaration

  /* SystemVerilog permits package imports as module items. */
  | package_import_declaration

  | attribute_list_opt NETTYPE_IDENTIFIER delay1_opt net_variable_list ';'
      { pform_requires_sv(@2, "User-defined net declaration");
	pform_set_nettype_referenced(@2, $2.type);
	pform_set_nettype_wires(@2, $2.type, $4, $1);
	if ($3) {
	      yyerror(@3, "sorry: User-defined net delays are not supported.");
	      delete $3;
	}
	delete[]$2.text;
      }

  | attribute_list_opt NETTYPE_IDENTIFIER delay1_opt net_decl_assigns ';'
      { pform_requires_sv(@2, "User-defined net declaration assignment");
	pform_set_nettype_referenced(@2, $2.type);
	pform_make_nettype_wires(@2, $2.type, $3, str_strength, $4, $1);
	delete[]$2.text;
      }

  | attribute_list_opt K_interconnect interconnect_implicit_type delay3_opt net_variable_list ';'
      { pform_requires_sv(@2, "interconnect declaration");
	pform_set_interconnect_wires(@2, $3, $5, $1);
	if ($4) {
	      if ($4->size() > 1)
		    yyerror(@2, "error: Interconnect net delays can have only one value.");
	      delete $4;
	}
      }

  | attribute_list_opt K_interconnect interconnect_implicit_type delay3_opt net_decl_assigns ';'
      { pform_requires_sv(@2, "interconnect declaration");
	pform_make_interconnect_wires(@2, $3, $5, $1);
	if ($4) {
	      if ($4->size() > 1)
		    yyerror(@2, "error: Interconnect net delays can have only one value.");
	      delete $4;
	}
      }

  | attribute_list_opt K_interconnect data_type delay3_opt net_variable_list ';'
      { yyerror(@2, "error: Interconnect nets cannot have an explicit data type.");
	pform_set_interconnect_wires(@2, nullptr, $5, $1);
	delete $3;
	if ($4 && $4->size() > 1)
	      yyerror(@2, "error: Interconnect net delays can have only one value.");
	if ($4) delete $4;
      }

  | attribute_list_opt K_interconnect data_type delay3_opt net_decl_assigns ';'
      { yyerror(@2, "error: Interconnect nets cannot have an explicit data type.");
	pform_make_interconnect_wires(@2, nullptr, $5, $1);
	delete $3;
	if ($4 && $4->size() > 1)
	      yyerror(@2, "error: Interconnect net delays can have only one value.");
	if ($4) delete $4;
      }

  | attribute_list_opt K_wreal delay3 net_variable_list ';'
      { real_type_t*tmpt = new real_type_t(real_type_t::REAL);
	pform_set_net_delay(@2, $3, $4);
	pform_set_data_type(@2, tmpt, $4, NetNet::WIRE, $1);
	delete $1;
      }

  | attribute_list_opt K_wreal net_variable_list ';'
      { real_type_t*tmpt = new real_type_t(real_type_t::REAL);
	pform_set_data_type(@2, tmpt, $3, NetNet::WIRE, $1);
	delete $1;
      }

  /* Built-in net declarations accept an optional initializer on each name. */

  | attribute_list_opt net_type data_type_or_implicit delay3_opt net_decl_assigns_mixed ';'
      { data_type_t*data_type = $3;
        pform_check_net_data_type(@2, $2, $3);
	if (data_type == 0) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
	}
	pform_makewire(@2, $4, str_strength, $5, $2, data_type, $1);
	delete $1;
      }

  /* IEEE 1800-2023 Syntax 6-2 places drive strength immediately after
     the net type and before the optional data type and delay. A declaration
     without an initializer has no assignment driver to which the strength
     applies, but it is nevertheless a legal net declaration. */

  | attribute_list_opt net_type drive_strength data_type_or_implicit delay3_opt net_decl_assigns_mixed ';'
      { data_type_t*data_type = $4;
        pform_check_net_data_type(@2, $2, $4);
	if (data_type == 0) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
	}
	pform_makewire(@2, $5, $3, $6, $2, data_type, $1);
	delete $1;
      }

  /* IEEE 1800-2017/2023 Annex A.2 (net_declaration) places the optional
     drive strength BEFORE data_type_or_implicit; there is no production
     putting strength after a nonempty data type. The historical Icarus
     extension is rejected in the IEEE 1800-2017/2023 editions and kept,
     with a warning, under -gcommercial-unsafe; earlier language modes
     retain the silent historical behavior. Restricting the carrier to
     the nonempty form avoids competing with the standards-order
     production when the data type is omitted. */
  | attribute_list_opt net_type data_type_or_implicit_no_opt drive_strength delay3_opt net_decl_assigns_mixed ';'
      { data_type_t*data_type = $3;
        pform_check_net_data_type(@2, $2, $3);
	if (gn_commercial_unsafe_flag) {
	      cerr << @4 << ": warning: Drive strength after the net data "
		      "type is a historical Icarus extension, not IEEE 1800 "
		      "net_declaration syntax (allowed only under "
		      "-gcommercial-unsafe)." << endl;
	} else if (generation_flag >= GN_VER2017) {
	      yyerror(@4, "error: Drive strength after the net data type "
		      "is not allowed by the IEEE 1800-2017/2023 "
		      "net_declaration grammar; place the drive strength "
		      "before the data type (accepted only under "
		      "-gcommercial-unsafe).");
	}
	pform_makewire(@2, $5, $4, $6, $2, data_type, $1);
	delete $1;
      }

  | attribute_list_opt K_wreal net_decl_assigns ';'
      { real_type_t*data_type = new real_type_t(real_type_t::REAL);
	pform_makewire(@2, 0, str_strength, $3, NetNet::WIRE, data_type, $1);
	delete $1;
      }

  /* A trireg net may give a charge strength where other nets give a drive
     strength (IEEE 1800-2023 Syntax 6-2, 6.3.2.1). The net type is parsed
     as net_type so that the '(' needs no early decision. */

  | attribute_list_opt net_type charge_strength data_type_or_implicit delay3_opt net_decl_assigns_mixed ';'
      { data_type_t*data_type = $4;
        pform_check_net_data_type(@2, $2, $4);
        if ($2 != NetNet::TRIREG) {
	      yyerror(@3, "error: A charge strength shall only be used with "
		      "a trireg net (IEEE 1800-2023 6.3.2.1).");
	      pform_set_charge_strength(IVL_DR_MEDIUM);
	}
	if (data_type == 0) {
	      data_type = new vector_type_t(IVL_VT_LOGIC, false, 0);
	      FILE_NAME(data_type, @2);
	}
	pform_makewire(@2, $5, str_strength, $6, $2, data_type, $1);
	delete $1;
      }


  /* The next two rules handle port declarations that include a net type, e.g.
       input wire signed [h:l] <list>;
     This creates the wire and sets the port type all at once. */

  | attribute_list_opt port_direction net_type_or_var data_type_or_implicit list_of_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	pform_module_define_port(@2, $5, $2, $3, $4, $1); }

  | attribute_list_opt port_direction NETTYPE_IDENTIFIER list_of_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	pform_set_nettype_referenced(@3, $3.type);
	pform_module_define_nettype_port(@2, $4, $2, $3.type, $1);
	delete[]$3.text;
      }

  | attribute_list_opt port_direction K_interconnect interconnect_implicit_type list_of_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	pform_module_define_interconnect_port(@2, $5, $2, $4, $1); }

  | attribute_list_opt port_direction K_wreal list_of_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	real_type_t*real_type = new real_type_t(real_type_t::REAL);
	pform_module_define_port(@2, $4, $2, NetNet::WIRE, real_type, $1);
      }

  /* The next three rules handle port declarations that include a variable
     type, e.g.
       output reg signed [h:l] <list>;
     and also handle incomplete port declarations, e.g.
       input signed [h:l] <list>;
   */
  | attribute_list_opt K_inout data_type_or_implicit list_of_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	NetNet::Type use_type = $3 ? NetNet::IMPLICIT : NetNet::NONE;
	if (const vector_type_t*dtype = dynamic_cast<vector_type_t*> ($3)) {
	      if (dtype->implicit_flag)
		    use_type = NetNet::NONE;
	}
	if (use_type == NetNet::NONE)
	      pform_set_port_type(@2, $4, NetNet::PINOUT, $3, $1);
	else
	      pform_module_define_port(@2, $4, NetNet::PINOUT, use_type, $3, $1);
      }

  | attribute_list_opt K_input data_type_or_implicit list_of_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	NetNet::Type use_type = $3 ? NetNet::IMPLICIT : NetNet::NONE;
	if (const vector_type_t*dtype = dynamic_cast<vector_type_t*> ($3)) {
	      if (dtype->implicit_flag)
		    use_type = NetNet::NONE;
	}
	if (use_type == NetNet::NONE)
	      pform_set_port_type(@2, $4, NetNet::PINPUT, $3, $1);
	else
	      pform_module_define_port(@2, $4, NetNet::PINPUT, use_type, $3, $1);
      }

  | attribute_list_opt K_output data_type_or_implicit list_of_variable_port_identifiers ';'
      { pform_error_in_generate(@2, "port declaration");
	NetNet::Type use_type = $3 ? NetNet::IMPLICIT : NetNet::NONE;
	if (const vector_type_t*dtype = dynamic_cast<vector_type_t*> ($3)) {
	      if (dtype->implicit_flag)
		    use_type = NetNet::NONE;
	      else
		    use_type = NetNet::IMPLICIT_REG;

		// The SystemVerilog types that can show up as
		// output ports are implicitly (on the inside)
		// variables because "reg" is not valid syntax
		// here.
	} else if ($3) {
	      use_type = NetNet::IMPLICIT_REG;
	}
	if (use_type == NetNet::NONE)
	      pform_set_port_type(@2, $4, NetNet::POUTPUT, $3, $1);
	else
	      pform_module_define_port(@2, $4, NetNet::POUTPUT, use_type, $3, $1);
      }

  | attribute_list_opt port_direction net_type_or_var data_type_or_implicit error ';'
      { pform_error_in_generate(@2, "port declaration");
	yyerror(@2, "error: Invalid variable list in port declaration.");
	if ($1) delete $1;
	if ($4) delete $4;
	yyerrok;
      }

  | attribute_list_opt K_inout data_type_or_implicit error ';'
      { pform_error_in_generate(@2, "port declaration");
	yyerror(@2, "error: Invalid variable list in port declaration.");
	if ($1) delete $1;
	if ($3) delete $3;
	yyerrok;
      }

  | attribute_list_opt K_input data_type_or_implicit error ';'
      { pform_error_in_generate(@2, "port declaration");
	yyerror(@2, "error: Invalid variable list in port declaration.");
	if ($1) delete $1;
	if ($3) delete $3;
	yyerrok;
      }

  | attribute_list_opt K_output data_type_or_implicit error ';'
      { pform_error_in_generate(@2, "port declaration");
	yyerror(@2, "error: Invalid variable list in port declaration.");
	if ($1) delete $1;
	if ($3) delete $3;
	yyerrok;
      }

  /* Maybe this is a discipline declaration? If so, then the lexor
     will see the discipline name as an identifier. We match it to the
     discipline or type name semantically. */
  | DISCIPLINE_IDENTIFIER list_of_identifiers ';'
      { pform_attach_discipline(@1, $1, $2); }

  /* block_item_decl rule is shared with task blocks and named
     begin/end. Careful to pass attributes to the block_item_decl. */

  | attribute_list_opt { attributes_in_context = $1; } block_item_decl
      { delete attributes_in_context;
	attributes_in_context = 0;
      }

  /* */

  | K_defparam defparam_assign_list ';'

  /* Most gate types have an optional drive strength and optional
     two/three-value delay. These rules handle the different cases.
     We check that the actual number of delays is correct later. */

  | attribute_list_opt gatetype gate_instance_list ';'
      { pform_makegates(@2, $2, str_strength, 0, $3, $1); }

  | attribute_list_opt gatetype delay3 gate_instance_list ';'
      { pform_makegates(@2, $2, str_strength, $3, $4, $1); }

  | attribute_list_opt gatetype drive_strength gate_instance_list ';'
      { pform_makegates(@2, $2, $3, 0, $4, $1); }

  | attribute_list_opt gatetype drive_strength delay3 gate_instance_list ';'
      { pform_makegates(@2, $2, $3, $4, $5, $1); }

  /* The switch type gates do not support a strength. */
  | attribute_list_opt switchtype gate_instance_list ';'
      { pform_makegates(@2, $2, str_strength, 0, $3, $1); }

  | attribute_list_opt switchtype delay3 gate_instance_list ';'
      { pform_makegates(@2, $2, str_strength, $3, $4, $1); }

  /* Pullup and pulldown devices cannot have delays, and their
     strengths are limited. */

  | K_pullup gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLUP, pull_strength, 0, $2, 0); }
  | K_pulldown gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLDOWN, pull_strength, 0, $2, 0); }

  | K_pullup '(' dr_strength1 ')' gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLUP, $3, 0, $5, 0); }

  | K_pullup '(' dr_strength1 ',' dr_strength0 ')' gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLUP, $3, 0, $7, 0); }

  | K_pullup '(' dr_strength0 ',' dr_strength1 ')' gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLUP, $5, 0, $7, 0); }

  | K_pulldown '(' dr_strength0 ')' gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLDOWN, $3, 0, $5, 0); }

  | K_pulldown '(' dr_strength1 ',' dr_strength0 ')' gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLDOWN, $5, 0, $7, 0); }

  | K_pulldown '(' dr_strength0 ',' dr_strength1 ')' gate_instance_list ';'
      { pform_makegates(@1, PGBuiltin::PULLDOWN, $3, 0, $7, 0); }

  /* Modules and UDPs share the instantiation path. For UDPs, parameter
     values are interpreted as delays during elaboration. */

  | attribute_list_opt IDENTIFIER drive_strength parameter_value_opt gate_instance_list ';'
      { perm_string name = lex_strings.make($2);
	pform_make_modgates(@2, name, $4, $5, $1, &$3);
	delete[] $2;
      }
  | attribute_list_opt IDENTIFIER anonymous_gate_instance_list ';'
      { perm_string name = lex_strings.make($2);
	pform_make_modgates(@2, name, 0, $3, $1);
	delete[] $2;
      }

  | attribute_list_opt
	  IDENTIFIER parameter_value_opt gate_instance_list ';'
      { perm_string tmp1 = lex_strings.make($2);
		  pform_make_modgates(@2, tmp1, $3, $4, $1);
		  delete[]$2;
      }
  | attribute_list_opt
	  TYPE_IDENTIFIER parameter_value_opt gate_instance_list ';'
      { perm_string tmp1 = lex_strings.make($2.text);
		  pform_make_modgates(@2, tmp1, $3, $4, $1);
		  delete[]$2.text;
      }
  | attribute_list_opt
	  PACKAGE_IDENTIFIER parameter_value_opt gate_instance_list ';'
      { perm_string tmp1 = $2->pscope_name();
		  pform_make_modgates(@2, tmp1, $3, $4, $1);
      }

        | attribute_list_opt
	  IDENTIFIER parameter_value_opt error ';'
      { yyerror(@2, "error: Invalid module instantiation");
		  delete[]$2;
		  if ($1) delete $1;
      }
        | attribute_list_opt
	  TYPE_IDENTIFIER parameter_value_opt error ';'
      { yyerror(@2, "error: Invalid module instantiation");
		  delete[]$2.text;
		  if ($1) delete $1;
      }

  /* SystemVerilog `bind` directive (IEEE 1800-2017 23.11). Allowed as
     a module item as well as at the description level. */
  | bind_directive

  /* Packed array of typedef: e.g. "my_t [N-1:0] arr;" in module scope.
     The TYPE_IDENTIFIER followed by '[' is ambiguous with module instantiation,
     so we add an explicit rule here that shifts '[' before the error path fires. */
  | attribute_list_opt
	TYPE_IDENTIFIER dimensions list_of_variable_decl_assignments ';'
      { typeref_t*tref = pform_make_type_reference(@2, $2.type);
	parray_type_t*arr = new parray_type_t(tref, $3);
	FILE_NAME(arr, @2);
	attributes_in_context = $1;
	pform_make_var(@2, $4, arr, attributes_in_context, 0);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$2.text;
      }

  /* IEEE1800-2017/2023 8.23: a complete class may qualify a member
     type in a module variable declaration. Keep this on the declaration
     frontier, alongside package-qualified types and module instantiations. */
  | attribute_list_opt class_scoped_type_identifier dimensions_opt
    list_of_variable_decl_assignments ';'
      { data_type_t*type = $2;
        if (type) {
              if ($3) {
                    type = new parray_type_t(type, $3);
                    FILE_NAME(type, @2);
              }
              attributes_in_context = $1;
              pform_make_var(@2, $4, type, attributes_in_context, 0);
        } else {
              // The class/member resolver has already diagnosed the error.
              auto discard_ranges = [](const std::list<pform_range_t>&ranges) {
                    for (const auto&range : ranges) {
                          delete range.first;
                          if (range.second != range.first) delete range.second;
                    }
              };
              for (auto*decl : *$4) {
                    discard_ranges(decl->index);
                    delete decl;
              }
              delete $4;
              if ($3) discard_ranges(*$3);
              delete $3;
              pform_discard_call_attributes($1);
        }
        var_lifetime = LexicalScope::INHERITED;
        pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }
  | attribute_list_opt parameterized_class_scoped_type_identifier dimensions_opt
    list_of_variable_decl_assignments ';'
      { data_type_t*type = $2;
        if (type) {
              if ($3) {
                    type = new parray_type_t(type, $3);
                    FILE_NAME(type, @2);
              }
              attributes_in_context = $1;
              pform_make_var(@2, $4, type, attributes_in_context, 0);
        } else {
              auto discard_ranges = [](const std::list<pform_range_t>&ranges) {
                    for (const auto&range : ranges) {
                          delete range.first;
                          if (range.second != range.first) delete range.second;
                    }
              };
              for (auto*decl : *$4) {
                    discard_ranges(decl->index);
                    delete decl;
              }
              delete $4;
              if ($3) discard_ranges(*$3);
              delete $3;
              pform_discard_call_attributes($1);
        }
        var_lifetime = LexicalScope::INHERITED;
        pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
      }

  /* IEEE 1800 17.3: checker_instantiation names a ps_checker_identifier,
     so a package checker is instantiated as p::c u(...). A non-type name
     after the package scope reaches only this rule; the package-typed
     declarations below take TYPE_IDENTIFIER. */
  | attribute_list_opt package_scope IDENTIFIER gate_instance_list ';'
      { lex_in_package_scope(0);
	pform_make_pkg_checker_instance(@3, $2, lex_strings.make($3), $4);
	delete $1;
	delete[]$3;
      }

  /* Package-qualified variable: "pkg::type_t arr;" or "pkg::type_t [N:0] arr;" in module scope.
     Uses package_scope to call lex_in_package_scope so the type name is looked up correctly. */
  | attribute_list_opt
	package_scope TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*tref = pform_make_type_reference(@3, $3.type, $2);
	attributes_in_context = $1;
	pform_make_var(@3, $4, tref, attributes_in_context, 0);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
      }
  | attribute_list_opt
	package_scope TYPE_IDENTIFIER dimensions list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*tref = pform_make_type_reference(@3, $3.type, $2);
	parray_type_t*arr = new parray_type_t(tref, $4);
	FILE_NAME(arr, @3);
	attributes_in_context = $1;
	pform_make_var(@3, $5, arr, attributes_in_context, 0);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
      }
  | attribute_list_opt
	package_scope TYPE_IDENTIFIER type_parameter_value dimensions_opt list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*tref = pform_make_type_reference(@3, $3.type, $2, $4);
	data_type_t*type = tref;
	if ($5) {
	      type = new parray_type_t(tref, $5);
	      FILE_NAME(type, @3);
	}
	attributes_in_context = $1;
	pform_make_var(@3, $6, type, attributes_in_context, 0);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$3.text;
      }

  /* Continuous assignment can have an optional drive strength, then
     an optional delay3 that applies to all the assignments in the
     cont_assign_list. */

  | K_assign drive_strength_opt delay3_opt cont_assign_list ';'
      { pform_make_pgassign_list(@1, $4, $3, $2); }

  /* A net alias (IEEE 1800-2017 23.3.1): two or more nets made one. */

  | K_alias alias_net_list ';'
      { pform_make_alias(@1, $2); }

  /* Always and initial items are behavioral processes. */

  | attribute_list_opt K_always statement_item
      { if (pform_module_is_checker())
	    yyerror(@2, "error: plain always procedure is not allowed in a checker.");
	/* IEEE 1800-2023 16.14.5: `always assert property' is static. */
	Statement*init = pform_sva_static_always_assertion($3);
	if (init) {
	      coverage_source_statement(init, false);
	      delete $3;
	}
	PProcess*tmp = pform_make_behavior(init ? IVL_PR_INITIAL : IVL_PR_ALWAYS,
					   init ? init : $3, $1);
	tmp->source_type(IVL_PR_ALWAYS);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
      }
  /* Attributes between always and the body (IEEE 1800-2017 A.6.4:
     statement ::= {attribute_instance} statement_item), e.g. the
     OpenTitan AST models' always (* xprop_off *) @( * ). Consume and
     ignore, as for the always_comb/always_ff spellings below. */
  | attribute_list_opt K_always attribute_instance_list statement_item
      { if (pform_module_is_checker())
	    yyerror(@2, "error: plain always procedure is not allowed in a checker.");
	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS, $4, $1);
	tmp->source_type(IVL_PR_ALWAYS);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
	if ($3) delete $3;
      }
  | attribute_list_opt K_always_comb statement_item
      { 	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_COMB, $3, $1);
	tmp->source_type(IVL_PR_ALWAYS_COMB);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
      }
  /* Vendor-specific attributes between always_comb and the body
     (e.g., always_comb (* xprop_off *) begin) â€” consume and ignore. */
  | attribute_list_opt K_always_comb attribute_instance_list statement_item
      { 	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_COMB, $4, $1);
	tmp->source_type(IVL_PR_ALWAYS_COMB);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
	if ($3) delete $3;
      }
  | attribute_list_opt K_always_ff statement_item
      { 	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_FF, $3, $1);
	tmp->source_type(IVL_PR_ALWAYS_FF);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
      }
  | attribute_list_opt K_always_ff attribute_instance_list statement_item
      { 	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_FF, $4, $1);
	tmp->source_type(IVL_PR_ALWAYS_FF);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
	if ($3) delete $3;
      }
  | attribute_list_opt K_always_latch statement_item
      { 	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_LATCH, $3, $1);
	tmp->source_type(IVL_PR_ALWAYS_LATCH);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
      }
  | attribute_list_opt K_always_latch attribute_instance_list statement_item
      { 	PProcess*tmp = pform_make_behavior(IVL_PR_ALWAYS_LATCH, $4, $1);
	tmp->source_type(IVL_PR_ALWAYS_LATCH);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
	if ($3) delete $3;
      }
  | attribute_list_opt K_initial
      { checker_initial_context = pform_module_is_checker(); }
    statement_item
      { checker_initial_context = false;
        PProcess*tmp = pform_make_behavior(IVL_PR_INITIAL, $4, $1);
	tmp->source_type(IVL_PR_INITIAL);
	tmp->source_static_process(true);
	FILE_NAME(tmp, @2);
      }
  | attribute_list_opt K_final statement_item
      { PProcess*tmp = pform_make_behavior(IVL_PR_FINAL, $3, $1);
	tmp->source_type(IVL_PR_FINAL);
	FILE_NAME(tmp, @2);
      }

  | attribute_list_opt K_analog analog_statement
      { pform_make_analog_behavior(@2, IVL_PR_ALWAYS, $3); }

  | attribute_list_opt assertion_item

  | timeunits_declaration
      { pform_error_in_generate(@1, "timeunit declaration"); }

  | class_declaration

  /* IEEE 1800-2017 18.5.1: an external constraint block follows its
     class declaration in the same module, interface, or program scope. */
  | package_constraint_declaration

  /* M11-2: MODULE/interface-scope covergroup declaration (IEEE
     1800-2017 19.3): declares a type; instances are created with
     `new`. Coverpoint sources are scope signals, resolved at each
     sample() site. */
  | module_cg_port_prefix ';' covergroup_item_list_opt K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	pform_standalone_covergroup(@1, $1, $3, nullptr, nullptr, nullptr,
				    pending_cg_ctor_names_,
				    pending_cg_ctor_types_,
				    pending_cg_ctor_is_ref_,
				    pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($5) delete[] $5;
      }
  | module_cg_port_prefix '@' '(' event_expression_list ')' ';' covergroup_item_list_opt K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	pform_standalone_covergroup(@1, $1, $7, $4, nullptr, nullptr,
				    pending_cg_ctor_names_,
				    pending_cg_ctor_types_,
				    pending_cg_ctor_is_ref_,
				    pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($9) delete[] $9;
      }
  | module_cg_port_prefix '@' '@' '(' block_event_expression_list ')' ';' covergroup_item_list_opt K_endgroup label_opt
      { pform_pop_scope(); current_function = 0;
	pform_standalone_covergroup(@1, $1, $8, $5, nullptr, nullptr,
			    pending_cg_ctor_names_,
			    pending_cg_ctor_types_,
			    pending_cg_ctor_is_ref_,
			    pending_cg_ctor_defaults_);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; if ($10) delete[] $10;
      }
  /* M11-4: `with function sample(<formals>)` (IEEE 1800-2017
     19.8.1). The formal names become the coverpoint sample sources,
     bound positionally to the sample() call arguments at each call
     site. */
  | module_cg_port_prefix K_with K_function function_identifier
      { pform_pop_scope();
	current_function = pform_push_function_scope_unbound(
	      @4, $4, LexicalScope::INHERITED, false); }
    tf_port_list_parens_opt ';' covergroup_item_list_opt K_endgroup label_opt
      { if (strcmp($4, "sample") != 0)
	      yyerror(@4, "error: The covergroup `with function` method must be named `sample` (IEEE 1800-2017 19.8.1).");
	std::vector<perm_string>*formals__ = 0;
	std::vector<PWire*>*ftypes__ = 0;
	std::vector<PExpr*>*fdefaults__ = 0;
	if ($6) {
	      formals__ = new std::vector<perm_string>;
	      ftypes__ = new std::vector<PWire*>;
	      fdefaults__ = new std::vector<PExpr*>;
	      for (size_t idx__ = 0; idx__ < $6->size(); idx__ += 1)
		    if ((*$6)[idx__].port) {
			  if ((*$6)[idx__].port->get_port_type() == NetNet::POUTPUT)
				yyerror(@4, "error: Covergroup sample formal '%s' cannot "
					"have output direction (IEEE 1800 19.8.1).",
					(*$6)[idx__].port->basename().operator const char*());
			  formals__->push_back((*$6)[idx__].port->basename());
			  ftypes__->push_back((*$6)[idx__].port);
			  fdefaults__->push_back((*$6)[idx__].defe);
		    }
	      current_function->set_ports($6);
	}
	pform_pop_scope();
	current_function = 0;
	pform_standalone_covergroup(@1, $1, $8, nullptr, formals__, ftypes__,
				    pending_cg_ctor_names_,
				    pending_cg_ctor_types_,
				    pending_cg_ctor_is_ref_,
				    pending_cg_ctor_defaults_, fdefaults__);
	pending_cg_ctor_names_ = nullptr;
	pending_cg_ctor_types_ = nullptr;
	pending_cg_ctor_is_ref_ = nullptr;
	pending_cg_ctor_defaults_ = nullptr;
	delete[] $1; delete[] $4;
	if ($10) delete[] $10;
      }

  /* M5-if: a bare module-scope virtual-interface variable
     (`virtual bus_if v;`). The generic route (block_item_decl ->
     data_type -> K_virtual TYPE_IDENTIFIER) is unreachable here: the
     mid-rule attributes action forces the parser to commit before
     shifting K_virtual, and the post-K_virtual module state only
     expects K_class (class_declaration). These dedicated alternatives
     give that state the TYPE_IDENTIFIER/IDENTIFIER shifts; the reduce
     to K_virtual_opt stays confined to the K_class lookahead. */
  | K_virtual virtual_interface_type list_of_variable_decl_assignments ';'
      { FILE_NAME($2, @1);
	pform_make_var(@1, $3, $2, nullptr, false);
      }

  | task_declaration

  | scoped_task_declaration

  | function_declaration

  | scoped_function_declaration

  /* IEEE 1800-2017/2023 25.7.4: the interface declaration is a prototype;
     exported module tasks supply the definitions through connected
     interface ports. */
  | K_extern K_forkjoin K_task IDENTIFIER
      { assert(current_task == 0);
	pform_requires_sv(@1, "extern forkjoin task declaration");
	if (!pform_in_interface())
	      yyerror(@1, "error: An extern forkjoin task shall be declared in an interface (IEEE 1800-2017/2023 25.7.4).");
	current_task = pform_push_task_scope(@3, $4, LexicalScope::INHERITED);
	current_task->set_extern_forkjoin_task(true);
      }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($6);
	pform_pop_scope();
	current_task = 0;
	delete[] $4;
      }

  /* IEEE 1800-2017/2023 25.7.3 (A.1.6 extern_tf_declaration): the interface
     holds only the prototype; the one module that defines the task
     through a connected interface port supplies the body. */
  | K_extern K_task IDENTIFIER
      { assert(current_task == 0);
	pform_requires_sv(@1, "extern task declaration");
	if (!pform_in_interface())
	      yyerror(@1, "error: An extern task shall be declared in an interface (IEEE 1800-2017/2023 25.7.3).");
	current_task = pform_push_task_scope(@2, $3, LexicalScope::INHERITED);
	current_task->set_extern_prototype(true);
      }
    tf_port_list_parens_opt ';'
      { current_task->set_ports($5);
	pform_pop_scope();
	current_task = 0;
	delete[] $3;
      }

  | K_extern K_function data_type_or_void function_identifier
      { recover_stale_function_scope(@2);
	pform_requires_sv(@1, "extern function declaration");
	if (!pform_in_interface())
	      yyerror(@1, "error: An extern interface function shall be declared in an interface (IEEE 1800-2017/2023 25.7).");
	/* The prototype has no storage lifetime of its own. Its forwarding
	   body uses a separate frame for every call to the provider. */
	current_function = pform_push_function_scope(@2, $4, LexicalScope::AUTOMATIC);
	current_function->set_return($3);
	current_function->set_extern_prototype(true);
      }
    tf_port_list_parens_opt ';'
      { current_function->set_ports($6);
	pform_pop_scope();
	current_function = 0;
	delete[] $4;
      }

    /* `static'/`automatic' as a prefix qualifier (rather than
       `lifetime_opt' following `task'/`function', IEEE 1800-2017/2023
       A.2.7's ordinary module-scope form) belongs only to a class-body
       method declaration (`class_item_qualifier_opt task_declaration'
       above uses exactly this shape) or an out-of-block method
       definition -- never an ordinary module-scope task/function.
       Accepting it here syntactically (reusing task_declaration/
       function_declaration wholesale, exactly as the class_item
       qualifier forms already do) avoids entering bison's normal
       unmatched-token error recovery for the *entire* task/function
       body that follows: an unhandled `static' here previously forced
       panic-mode recovery from the very first token, corrupting
       farther-reaching parser state until a later, unrelated construct
       crashed (see DISCOVERED_DEBT.md DD-038). The construct is still
       rejected -- with a clear, specific diagnostic instead of a raw
       `syntax error' -- not accepted as valid. */
  | K_static task_declaration
      { /* Commercial simulators accept a leading `static' here and
	   read it as the task/function's lifetime. Under
	   -gcommercial-unsafe accept it where static is already the
	   enclosing default; an automatic enclosing scope would need
	   the qualifier to override the lifetime, which is not done. */
	if (!gn_commercial_unsafe_flag) {
	      cerr << @1 << ": error: A `static' qualifier is not allowed "
		      "on an ordinary module-scope task declaration (only on "
		      "a class method)." << endl;
	      error_count += 1;
	} else if (pform_peek_scope()->default_lifetime
		   == LexicalScope::AUTOMATIC) {
	      cerr << @1 << ": sorry: A leading `static' qualifier on a "
		      "task in an automatic scope is not supported; write "
		      "`task static' instead." << endl;
	      error_count += 1;
	}
      }

  | K_static function_declaration
      { /* Commercial simulators accept a leading `static' here and
	   read it as the task/function's lifetime. Under
	   -gcommercial-unsafe accept it where static is already the
	   enclosing default; an automatic enclosing scope would need
	   the qualifier to override the lifetime, which is not done. */
	if (!gn_commercial_unsafe_flag) {
	      cerr << @1 << ": error: A `static' qualifier is not allowed "
		      "on an ordinary module-scope function declaration (only on "
		      "a class method)." << endl;
	      error_count += 1;
	} else if (pform_peek_scope()->default_lifetime
		   == LexicalScope::AUTOMATIC) {
	      cerr << @1 << ": sorry: A leading `static' qualifier on a "
		      "function in an automatic scope is not supported; write "
		      "`function static' instead." << endl;
	      error_count += 1;
	}
      }

  | K_automatic task_declaration
      { cerr << @1 << ": error: An `automatic' qualifier is not "
	        "allowed before `task' on an ordinary module-scope task "
	        "declaration (only on a class method); write `task "
	        "automatic name(...);' instead." << endl;
	error_count += 1;
      }

  | K_automatic function_declaration
      { cerr << @1 << ": error: An `automatic' qualifier is not "
	        "allowed before `function' on an ordinary module-scope "
	        "function declaration (only on a class method); write "
	        "`function automatic ... name(...);' instead." << endl;
	error_count += 1;
      }

  | dpi_import_export_declaration

  /* A generate region can contain further module items. Actually, it
     is supposed to be limited to certain kinds of module items, but
     the semantic tests will check that for us. Do check that the
     generate/endgenerate regions do not nest. Generate schemes nest,
     but generate regions do not. */

  | K_generate { check_in_gen_region(@1); } generate_item_list_opt K_endgenerate { in_gen_region = false; }

  | K_genvar list_of_identifiers ';'
      { pform_genvars(@1, $2); }

  | K_for '(' K_genvar_opt IDENTIFIER '=' expression ';'
              expression ';'
              genvar_iteration ')'
      { pform_start_generate_for(@2, $3, $4, $6, $8, $10.text, $10.expr); }
    generate_block
      { pform_endgenerate(false); }

  | generate_if
    generate_block
    K_else
      { pform_start_generate_else(@1); }
    generate_block
      { pform_endgenerate(true); }

  | generate_if
    generate_block %prec less_than_K_else
      { pform_endgenerate(true); }

  | K_else generate_block { yyerror(@1, "error: generate else is missing matching if."); }

  | K_case '(' expression ')'
      { pform_start_generate_case(@1, $3); }
    generate_case_items
    K_endcase
      { pform_endgenerate(true); }

  /* Elaboration system tasks. */
  | SYSTEM_IDENTIFIER argument_list_parens_opt ';'
      { pform_make_elab_task(@1, lex_strings.make($1), *$2);
	delete[]$1;
	delete $2;
      }

  | modport_declaration

  | clocking_declaration

  /* 1364-2001 and later allow specparam declarations outside specify blocks. */

  | attribute_list_opt K_specparam
      { if (pform_in_interface())
	      yyerror(@2, "error: specparam declarations are not allowed "
			  "in interfaces.");
        pform_error_in_generate(@2, "specparam declaration");
      }
    specparam_decl ';'

  /* specify blocks are parsed but ignored. */

  | K_specify
      { /* IEEE 1800-2017/2023 30.3: a specify block "shall appear inside
	   a module declaration". Owner ruling on #1299 (2026-11-16): one
	   inside an interface is illegal; keep rejecting it (#3652). */
	if (pform_in_interface())
	      yyerror(@1, "error: specify blocks are not allowed "
			  "in interfaces (IEEE 1800-2017/2023 30.3).");
        pform_error_in_generate(@1, "specify block");
      }

    specify_item_list_opt K_endspecify

  | K_specify error K_endspecify
      { yyerror(@1, "error: Syntax error in specify block");
	yyerrok;
      }

  /* These rules match various errors that the user can type into
     module items. These rules try to catch them at a point where a
     reasonable error message can be produced. */

  | error ';'

      { pform_abort_modport_item();
	yyerror(@2, "error: Invalid module item.");
	yyerrok;
      }

    /* ivlpp concatenates top-level sources. If one ends inside a modport
       prototype, consume its level-0 boundary as the missing module-item
       terminator. The lexer follows it with a synthetic endinterface, so the
       ordinary module reduction unwinds exactly that incomplete interface
       before scanning the next physical source. */
  | error K_SOURCE_FILE_BOUNDARY
      { pform_abort_modport_item();
	yyerrok;
      }

  | K_assign error '=' expression ';'
      { yyerror(@1, "error: Syntax error in left side of "
	            "continuous assignment.");
	yyerrok;
      }

  | K_assign error ';'
      { yyerror(@1, "error: Syntax error in continuous assignment");
	yyerrok;
      }

  | K_function error K_endfunction label_opt
      { yyerror(@1, "error: I give up on this function definition.");
	if ($4) {
	    pform_requires_sv(@4, "Function end label");
	    delete[]$4;
	}
	yyerrok;
      }

  /* These rules are for the Icarus Verilog specific $attribute
     extensions. Then catch the parameters of the $attribute keyword. */

  | KK_attribute '(' IDENTIFIER ',' STRING ',' STRING ')' ';'
      { perm_string tmp3 = lex_strings.make($3);
	perm_string tmp5 = lex_strings.make($5);
	pform_set_attrib(tmp3, tmp5, $7);
	delete[] $3;
	delete[] $5;
      }
  | KK_attribute '(' error ')' ';'
      { yyerror(@1, "error: Malformed $attribute parameter list."); }

  | ';'
      { }

  ;

let_declaration
  : K_let IDENTIFIER
      { pform_start_let(); }
    let_port_list_opt '=' expression ';'
      { pform_make_let(@2, lex_strings.make($2), $4, $6);
	delete[] $2;
      }
  ;

let_port_list_opt
  : '(' let_port_list ')'
      { $$ = $2; }
  | '(' ')'
      { $$ = 0; }
  |
      { $$ = 0; }
  ;

let_port_list
  : let_port_item
      { std::list<PLet::let_port_t*>*tmp = new std::list<PLet::let_port_t*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | let_port_list ',' let_port_item
      { std::list<PLet::let_port_t*>*tmp = $1;
        tmp->push_back($3);
        $$ = tmp;
      }
  ;

  // FIXME: What about the attributes?
let_port_item
  : attribute_list_opt let_formal_type IDENTIFIER dimensions_opt initializer_opt
      { perm_string tmp3 = lex_strings.make($3);
        $$ = pform_make_let_port($2, tmp3, $4, $5);
      }
  ;

let_formal_type
  : data_type_or_implicit
      { $$ = $1; }
  | K_untyped
      { $$ = 0; }
  ;

module_item_list
  : module_item_list module_item
  | module_item
  ;

module_item_list_opt
  : module_item_list
  |
  ;

generate_if
  : K_if '(' expression ')'
      { pform_start_generate_if(@1, $3); }
  ;

generate_case_items
  : generate_case_items generate_case_item
  | generate_case_item
  ;

generate_case_item
  : expression_list_proper ':'
      { pform_generate_case_item(@1, $1); }
    generate_block
      { pform_endgenerate(false); }
  | K_default ':'
      { pform_generate_case_item(@1, 0); }
    generate_block
      { pform_endgenerate(false); }
  ;

generate_item
  : module_item
  /* Handle some anachronistic syntax cases. */
  | K_begin generate_item_list_opt K_end
      { /* Detect and warn about anachronistic begin/end use */
	if (generation_flag > GN_VER2001 && warn_anachronisms) {
	      warn_count += 1;
	      cerr << @1 << ": warning: Anachronistic use of begin/end to surround generate schemes." << endl;
	}
      }
  | K_begin ':' IDENTIFIER
      { pform_start_generate_nblock(@1, $3); }
    generate_item_list_opt K_end
      { /* Detect and warn about anachronistic named begin/end use */
	if (generation_flag > GN_VER2001 && warn_anachronisms) {
	      warn_count += 1;
	      cerr << @1 << ": warning: Anachronistic use of named begin/end to surround generate schemes." << endl;
	}
	pform_endgenerate(false);
      }
  ;

generate_item_list
  : generate_item_list generate_item
  | generate_item
  ;

generate_item_list_opt
  :   { pform_generate_single_item = false; }
    generate_item_list
  |
  ;

  /* A generate block is the thing within a generate scheme. It may be
     a single module item, an anonymous block of module items, or a
     named module item. In all cases, the meat is in the module items
     inside, and the processing is done by the module_item rules. We
     only need to take note here of the scope name, if any. */

generate_block
  :   { pform_generate_single_item = true; }
    module_item
      { pform_generate_single_item = false; }
  | K_begin label_opt generate_item_list_opt K_end label_opt
      { if ($2)
	    pform_generate_block_name($2);
	check_end_label(@5, "block", $2, $5);
	delete[]$2;
      }
  ;

  /* A net declaration assignment allows the programmer to combine the
     net declaration and the continuous assignment into a single
     statement.

     Note that the continuous assignment statement is generated as a
     side effect, and all I pass up is the name of the l-value. */

net_decl_assign
  : IDENTIFIER '=' expression
      { decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { lex_strings.make($1), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	tmp->expr.reset($3);
	delete[]$1;
	$$ = tmp;
      }
  | NETTYPE_IDENTIFIER '=' expression
      { decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { lex_strings.make($1.text), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	tmp->expr.reset($3);
	delete[]$1.text;
	$$ = tmp;
      }
  ;

net_decl_assigns
  : net_decl_assigns ',' net_decl_assign
      { std::list<decl_assignment_t*>*tmp = $1;
	tmp->push_back($3);
	$$ = tmp;
      }
  | net_decl_assign
      { std::list<decl_assignment_t*>*tmp = new std::list<decl_assignment_t*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  ;

/* Built-in net declarations use the optional initializer on every
   declarator that net_decl_assignment specifies. */
net_decl_assign_mixed
  : IDENTIFIER dimensions_opt initializer_opt
      { decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { lex_strings.make($1), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	if ($2) tmp->index.splice(tmp->index.end(), *$2);
	tmp->expr.reset($3);
	delete $2;
	delete[]$1;
	$$ = tmp;
      }
  | NETTYPE_IDENTIFIER dimensions_opt initializer_opt
      { decl_assignment_t*tmp = new decl_assignment_t;
	tmp->name = { lex_strings.make($1.text), @1.lexical_pos };
	tmp->token_pos = @1.first_column;
	if ($2) tmp->index.splice(tmp->index.end(), *$2);
	tmp->expr.reset($3);
	delete $2;
	delete[]$1.text;
	$$ = tmp;
      }
  ;

net_decl_assigns_mixed
  : net_decl_assigns_mixed ',' net_decl_assign_mixed
	  { $1->push_back($3);
	$$ = $1;
      }
  | net_decl_assign_mixed
      { std::list<decl_assignment_t*>*tmp =
		new std::list<decl_assignment_t*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  ;

net_type
  : K_wire    { $$ = NetNet::WIRE; }
  | K_tri     { $$ = NetNet::TRI; }
  | K_tri1    { $$ = NetNet::TRI1; }
  | K_supply0 { $$ = NetNet::SUPPLY0; }
  | K_wand    { $$ = NetNet::WAND; }
  | K_triand  { $$ = NetNet::TRIAND; }
  | K_tri0    { $$ = NetNet::TRI0; }
  | K_supply1 { $$ = NetNet::SUPPLY1; }
  | K_wor     { $$ = NetNet::WOR; }
  | K_trior   { $$ = NetNet::TRIOR; }
  | K_wone    { $$ = NetNet::UNRESOLVED_WIRE;
		cerr << @1.text << ":" << @1.first_line << ": warning: "
		        "'wone' is deprecated, please use 'uwire' "
		        "instead." << endl;
	      }
  | K_uwire   { $$ = NetNet::UNRESOLVED_WIRE; }
  | K_trireg  { $$ = NetNet::TRIREG; }
  ;

net_type_opt
  : net_type { $$ = $1; }
  |          { $$ = NetNet::IMPLICIT; }
  ;

net_type_or_var
  : net_type { $$ = $1; }
  | K_var    { $$ = NetNet::REG; }

net_type_or_var_opt
  : net_type_opt { $$ = $1; }
  | K_var        { $$ = NetNet::REG; }
  ;

  /* The param_type rule is just the data_type_or_implicit rule wrapped
     with an assignment to para_data_type with the figured data type.
     This is used by parameter_assign, which is found to the right of
     the param_type in various rules. */

param_type
  : data_type_or_implicit
      { param_is_type = false;
        param_data_type = $1;
      }
  | type_param

parameter
  : K_parameter
      { param_is_local = false; }
  ;

localparam
  : K_localparam
      { param_is_local = true; }
  ;

parameter_declaration
  : parameter_or_localparam param_type parameter_assign_list ';'
      { pform_tag_fsm_parameters(@2.last_column, @3.first_column, @3.last_column); }

parameter_or_localparam
  : parameter
  | localparam
  ;

  /* parameter and localparam assignment lists are broken into
     separate BNF so that I can call slightly different parameter
     handling code. localparams parse the same as parameters, they
     just behave differently when someone tries to override them. */

parameter_assign_list
  : parameter_assign
  | parameter_assign_list ',' parameter_assign
  ;

parameter_assign
  : IDENTIFIER dimensions_opt parameter_initializer_opt parameter_value_ranges_opt
      { pform_set_parameter(@1, lex_strings.make($1), param_is_local,
			    param_is_type, param_data_type, $2, $3, $4,
			    param_type_restriction);
	delete[]$1;
      }
  ;

parameter_value_ranges_opt : parameter_value_ranges { $$ = $1; } | { $$ = 0; } ;

parameter_value_ranges
  : parameter_value_ranges parameter_value_range
      { $$ = $2; $$->next = $1; }
  | parameter_value_range
      { $$ = $1; $$->next = 0; }
  ;

parameter_value_range
  : from_exclude '[' value_range_expression ':' value_range_expression ']'
      { $$ = pform_parameter_value_range($1, false, $3, false, $5); }
  | from_exclude '[' value_range_expression ':' value_range_expression ')'
      { $$ = pform_parameter_value_range($1, false, $3, true, $5); }
  | from_exclude '(' value_range_expression ':' value_range_expression ']'
      { $$ = pform_parameter_value_range($1, true, $3, false, $5); }
  | from_exclude '(' value_range_expression ':' value_range_expression ')'
      { $$ = pform_parameter_value_range($1, true, $3, true, $5); }
  | K_exclude expression
      { $$ = pform_parameter_value_range(true, false, $2, false, $2); }
  ;

value_range_expression
  : expression { $$ = $1; }
  | K_inf      { $$ = 0; }
  | '+' K_inf  { $$ = 0; }
  | '-' K_inf  { $$ = 0; }
  ;

from_exclude : K_from { $$ = false; } | K_exclude { $$ = true; } ;

  /* The parameters of a module instance can be overridden by writing
     a list of expressions in a syntax much like a delay list. (The
     difference being the list can have any length.) The pform that
     attaches the expression list to the module checks that the
     expressions are constant.

     Although the BNF in IEEE1364-1995 implies that parameter value
     lists must be in parentheses, in practice most compilers will
     accept simple expressions outside of parentheses if there is only
     one value, so I'll accept simple numbers here. This also catches
     the case of a UDP with a single delay value, so we need to accept
     real values as well as decimal ones.

     The parameter value by name syntax is OVI enhancement BTF-B06 as
     approved by WG1364 on 6/28/1998. */

parameter_value_opt
  : '#' '(' expression_list_with_nuls ')'
      { struct parmvalue_t*tmp = new struct parmvalue_t;
	tmp->by_order = $3;
	tmp->by_name = 0;
	$$ = tmp;
      }
  | '#' '(' parameter_value_byname_list ')'
      { struct parmvalue_t*tmp = new struct parmvalue_t;
	tmp->by_order = 0;
	tmp->by_name = $3;
	$$ = tmp;
      }
  | '#' DEC_NUMBER
      { assert($2);
	PENumber*tmp = new PENumber($2);
	FILE_NAME(tmp, @1);

	struct parmvalue_t*lst = new struct parmvalue_t;
	lst->by_order = new std::list<PExpr*>;
	lst->by_order->push_back(tmp);
	lst->by_name = 0;
	$$ = lst;
	based_size = 0;
      }
  | '#' REALTIME
      { assert($2);
	PEFNumber*tmp = new PEFNumber($2);
	FILE_NAME(tmp, @1);

	struct parmvalue_t*lst = new struct parmvalue_t;
	lst->by_order = new std::list<PExpr*>;
	lst->by_order->push_back(tmp);
	lst->by_name = 0;
	$$ = lst;
      }
  | '#' error
      { yyerror(@1, "error: Syntax error in parameter value assignment list.");
	$$ = 0;
      }
  |
      { $$ = 0; }
  ;

type_parameter_value
  : '#' '(' expression_list_with_nuls ')'
      { struct parmvalue_t*tmp = new struct parmvalue_t;
	tmp->by_order = $3;
	tmp->by_name = 0;
	$$ = tmp;
      }
  | '#' '(' parameter_value_byname_list ')'
      { struct parmvalue_t*tmp = new struct parmvalue_t;
	tmp->by_order = 0;
	tmp->by_name = $3;
	$$ = tmp;
      }
  | '#' DEC_NUMBER
      { assert($2);
	PENumber*tmp = new PENumber($2);
	FILE_NAME(tmp, @1);

	struct parmvalue_t*lst = new struct parmvalue_t;
	lst->by_order = new std::list<PExpr*>;
	lst->by_order->push_back(tmp);
	lst->by_name = 0;
	$$ = lst;
	based_size = 0;
      }
  | '#' REALTIME
      { assert($2);
	PEFNumber*tmp = new PEFNumber($2);
	FILE_NAME(tmp, @1);

	struct parmvalue_t*lst = new struct parmvalue_t;
	lst->by_order = new std::list<PExpr*>;
	lst->by_order->push_back(tmp);
	lst->by_name = 0;
	$$ = lst;
      }
  | '#' error
      { yyerror(@1, "error: Syntax error in parameter value assignment list.");
	$$ = 0;
      }
  ;

named_expression
  : '.' IDENTIFIER '(' expression ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2);
	tmp->parm = $4;
	delete[]$2;
	$$ = tmp;
      }
  | '.' IDENTIFIER '(' '$' ')'
      { pform_requires_sv(@4, "unbounded parameter value");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2);
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @4);
	tmp->parm = value;
	delete[]$2;
	$$ = tmp;
      }
  /* Allow TYPE_IDENTIFIER as named parameter key (e.g. type param names) */
  | '.' TYPE_IDENTIFIER '(' expression ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2.text);
	tmp->parm = $4;
	delete[]$2.text;
	$$ = tmp;
      }
  | '.' TYPE_IDENTIFIER '(' '$' ')'
      { pform_requires_sv(@4, "unbounded parameter value");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2.text);
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @4);
	tmp->parm = value;
	delete[]$2.text;
	$$ = tmp;
      }

named_expression_opt
  : named_expression
  | '.' IDENTIFIER '(' ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2);
	tmp->parm = 0;
	delete[]$2;
	$$ = tmp;
      }
  /* Allow TYPE_IDENTIFIER as named parameter key with no value */
  | '.' TYPE_IDENTIFIER '(' ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2.text);
	tmp->parm = 0;
	delete[]$2.text;
	$$ = tmp;
      }
  ;

parameter_value_byname_item
  : named_expression_opt
      { $$ = $1;
      }
  | '.' IDENTIFIER
      { if (!gn_commercial_unsafe_flag) {
	  yyerror(@2, "error: Implicit named parameter assignment "
			"without parentheses requires -gcommercial-unsafe.");
	}
	pform_requires_sv(@2, "Implicit named parameter assignments");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2);
	tmp->parm = new PEIdent(tmp->name, @2.lexical_pos, true);
	FILE_NAME(tmp->parm, @2);
	delete[]$2;
	$$ = tmp;
      }
  /* Allow TYPE_IDENTIFIER as an implicit named parameter key. */
  | '.' TYPE_IDENTIFIER
      { if (!gn_commercial_unsafe_flag) {
	  yyerror(@2, "error: Implicit named parameter assignment "
			"without parentheses requires -gcommercial-unsafe.");
	}
	pform_requires_sv(@2, "Implicit named parameter assignments");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($2.text);
	tmp->parm = new PEIdent(tmp->name, @2.lexical_pos, true);
	FILE_NAME(tmp->parm, @2);
	delete[]$2.text;
	$$ = tmp;
      }
  ;

parameter_value_byname_list
  : parameter_value_byname_item
      { std::list<named_pexpr_t>*tmp = new std::list<named_pexpr_t>;
	tmp->push_back(*$1);
	delete $1;
	$$ = tmp;
      }
  | parameter_value_byname_list ',' parameter_value_byname_item
      { std::list<named_pexpr_t>*tmp = $1;
	tmp->push_back(*$3);
	delete $3;
	$$ = tmp;
      }
  ;


  /* The port (of a module) is a fairly complex item. Each port is
     handled as a Module::port_t object. A simple port reference has a
     name and a PExpr object, but more complex constructs are possible
     where the name can be attached to a list of PWire objects.

     The port_reference returns a Module::port_t, and so does the
     port_reference_list. The port_reference_list may have built up a
     list of PWires in the port_t object, but it is still a single
     Module::port_t object.

     The port rule below takes the built up Module::port_t object and
     tweaks its name as needed. */

port
  : port_reference
      { $$ = $1; }

  /* This syntax attaches an external name to the port reference so
     that the caller can bind by name to non-trivial port
     references. The port_t object gets its PWire from the
     port_reference, but its name from the IDENTIFIER. */

  | '.' IDENTIFIER '(' port_reference ')'
      { Module::port_t*tmp = $4;
	tmp->name = lex_strings.make($2);
	delete[]$2;
	$$ = tmp;
      }

  /* A port can also be a concatenation of port references. In this
     case the port does not have a name available to the outside, only
     positional parameter passing is possible here. */

  | '{' port_reference_list '}'
      { Module::port_t*tmp = $2;
	tmp->name = perm_string();
	$$ = tmp;
      }

  /* This attaches a name to a port reference concatenation list so
     that parameter passing be name is possible. */

  | '.' IDENTIFIER '(' '{' port_reference_list '}' ')'
      { Module::port_t*tmp = $5;
	tmp->name = lex_strings.make($2);
	delete[]$2;
	$$ = tmp;
      }
  ;

port_opt
  : port { $$ = $1; }
  |      { $$ = 0; }
  ;

  /* The port_name rule is used with a module is being *instantiated*,
     and not when it is being declared. See the port rule if you are
     looking for the ports of a module declaration. */

port_name
  : attribute_list_opt '.' IDENTIFIER '(' '$' ')'
      { pform_requires_sv(@4, "unbounded parameter value");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3);
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @4);
	tmp->parm = value;
	delete[]$3;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' TYPE_IDENTIFIER '(' '$' ')'
      { pform_requires_sv(@4, "unbounded parameter value");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3.text);
	PEUnbounded*value = new PEUnbounded;
	FILE_NAME(value, @4);
	tmp->parm = value;
	delete[]$3.text;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' IDENTIFIER '(' property_actual_arg ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3);
	tmp->parm = $5;
	delete[]$3;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' TYPE_IDENTIFIER '(' property_actual_arg ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3.text);
	tmp->parm = $5;
	delete[]$3.text;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' IDENTIFIER '(' ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3);
	tmp->parm = 0;
	delete[]$3;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' TYPE_IDENTIFIER '(' ')'
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3.text);
	tmp->parm = 0;
	delete[]$3.text;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' IDENTIFIER '(' error ')'
      { yyerror(@3, "error: Invalid port connection expression.");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3);
	tmp->parm = 0;
	delete[]$3;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' TYPE_IDENTIFIER '(' error ')'
      { yyerror(@3, "error: Invalid port connection expression.");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3.text);
	tmp->parm = 0;
	delete[]$3.text;
	delete $1;
	$$ = tmp;
      }
  | attribute_list_opt '.' IDENTIFIER
      { pform_requires_sv(@3, "Implicit named port connections");
	named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make($3);
	tmp->parm = new PEIdent(lex_strings.make($3), @3.lexical_pos, true);
	FILE_NAME(tmp->parm, @3);
	delete[]$3;
	delete $1;
	$$ = tmp;
      }
  | K_DOTSTAR
      { named_pexpr_t*tmp = new named_pexpr_t;
	FILE_NAME(tmp, @$);
	tmp->name = lex_strings.make("*");
	tmp->parm = 0;
	$$ = tmp;
      }
  ;

port_name_list
  : port_name_list ',' port_name
      { std::list<named_pexpr_t>*tmp = $1;
        tmp->push_back(*$3);
	delete $3;
	$$ = tmp;
      }
  | port_name
      { std::list<named_pexpr_t>*tmp = new std::list<named_pexpr_t>;
        tmp->push_back(*$1);
	delete $1;
	$$ = tmp;
      }
  ;

port_conn_expression_list_with_nuls
  : port_conn_expression_list_with_nuls ',' attribute_list_opt property_actual_arg
      { std::list<PExpr*>*tmp = $1;
	tmp->push_back($4);
	delete $3;
	$$ = tmp;
      }
  | attribute_list_opt property_actual_arg
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($2);
	delete $1;
	$$ = tmp;
      }
  |
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
        tmp->push_back(0);
	$$ = tmp;
      }
  | port_conn_expression_list_with_nuls ','
      { std::list<PExpr*>*tmp = $1;
	tmp->push_back(0);
	$$ = tmp;
      }
  ;

  /* A port reference is an internal (to the module) name of the port,
     possibly with a part of bit select to attach it to specific bits
     of a signal fully declared inside the module.

     The parser creates a PEIdent for every port reference, even if the
     signal is bound to different ports. The elaboration figures out
     the mess that this creates. The port_reference (and the
     port_reference_list below) puts the port reference PEIdent into the
     port_t object to pass it up to the module declaration code. */

port_reference
  : IDENTIFIER
      { Module::port_t*ptmp;
	perm_string name = lex_strings.make($1);
	ptmp = pform_module_port_reference(@1, name);
	delete[]$1;
	$$ = ptmp;
      }
  | IDENTIFIER '[' expression ':' expression ']'
      { index_component_t itmp;
	itmp.sel = index_component_t::SEL_PART;
	itmp.msb = $3;
	itmp.lsb = $5;

	name_component_t ntmp (lex_strings.make($1));
	ntmp.index.push_back(itmp);

	pform_name_t pname;
	pname.push_back(ntmp);

	PEIdent*wtmp = new PEIdent(pname, @1.lexical_pos);
	FILE_NAME(wtmp, @1);

	Module::port_t*ptmp = new Module::port_t;
	ptmp->name = perm_string();
	ptmp->expr.push_back(wtmp);
	ptmp->default_value = 0;

	delete[]$1;
	$$ = ptmp;
      }
  | IDENTIFIER '[' expression ']'
      { index_component_t itmp;
	itmp.sel = index_component_t::SEL_BIT;
	itmp.msb = $3;
	itmp.lsb = 0;

	name_component_t ntmp (lex_strings.make($1));
	ntmp.index.push_back(itmp);

	pform_name_t pname;
	pname.push_back(ntmp);

	PEIdent*tmp = new PEIdent(pname, @1.lexical_pos);
	FILE_NAME(tmp, @1);

	Module::port_t*ptmp = new Module::port_t;
	ptmp->name = perm_string();
	ptmp->expr.push_back(tmp);
	ptmp->default_value = 0;
	delete[]$1;
	$$ = ptmp;
      }
  | IDENTIFIER '[' error ']'
      { yyerror(@1, "error: Invalid port bit select");
	Module::port_t*ptmp = new Module::port_t;
	PEIdent*wtmp = new PEIdent(lex_strings.make($1), @1.lexical_pos);
	FILE_NAME(wtmp, @1);
	ptmp->name = lex_strings.make($1);
	ptmp->expr.push_back(wtmp);
	ptmp->default_value = 0;
	delete[]$1;
	$$ = ptmp;
      }
  ;


port_reference_list
  : port_reference
      { $$ = $1; }
  | port_reference_list ',' port_reference
      { Module::port_t*tmp = $1;
	append(tmp->expr, $3->expr);
	delete $3;
	$$ = tmp;
      }
  ;

  /* The range is a list of variable dimensions. */
dimensions_opt
  :            { $$ = 0; }
  | dimensions { $$ = $1; }
  ;

dimensions
  : variable_dimension
      { $$ = $1; }
  | dimensions variable_dimension
      { std::list<pform_range_t> *tmp = $1;
	if ($2) {
	      tmp->splice(tmp->end(), *$2);
	      delete $2;
	}
	$$ = tmp;
      }
  ;

net_variable
  : IDENTIFIER dimensions_opt
      { pform_ident_t name = { lex_strings.make($1), @1.lexical_pos };
	$$ = pform_makewire(@1, name, NetNet::IMPLICIT, $2);
	delete [] $1;
      }
  | NETTYPE_IDENTIFIER dimensions_opt
      { pform_ident_t name = { lex_strings.make($1.text), @1.lexical_pos };
	$$ = pform_makewire(@1, name, NetNet::IMPLICIT, $2);
	delete [] $1.text;
      }
  ;

net_variable_list
  : net_variable
      { std::vector<PWire*> *tmp = new std::vector<PWire*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | net_variable_list ',' net_variable
      { $1->push_back($3);
	$$ = $1;
      }
  ;

event_variable
  : IDENTIFIER dimensions_opt initializer_opt
      { pform_event_ident_t*tmp = new pform_event_ident_t;
	tmp->ident = pform_ident_t(lex_strings.make($1), @1.lexical_pos);
	tmp->array_dims = $2;
	tmp->initializer.reset($3);
	if ($2 && $2->size() > 1) {
	      yyerror(@2, "sorry: multi-dimensional event arrays are "
		      "not supported.");
	      delete $2;
	      tmp->array_dims = 0;
	}
	delete[] $1;
	$$ = tmp;
      }
  ;

event_variable_list
  : event_variable
      { std::list<pform_event_ident_t*>*tmp = new std::list<pform_event_ident_t*>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | event_variable_list ',' event_variable
      { $1->push_back($3);
	$$ = $1;
      }
  ;

specify_item
  : K_specparam specparam_decl ';'
  | specify_simple_path_decl ';'
      { pform_module_specify_path($1); }
  | specify_edge_path_decl ';'
      { pform_module_specify_path($1); }
  | K_if '(' expression ')' specify_simple_path_decl ';'
      { PSpecPath*tmp = $5;
	if (tmp) {
	      tmp->conditional = true;
	      tmp->condition = $3;
	}
	pform_module_specify_path(tmp);
      }
  | K_if '(' expression ')' specify_edge_path_decl ';'
      { PSpecPath*tmp = $5;
	if (tmp) {
	      tmp->conditional = true;
	      tmp->condition = $3;
	}
	pform_module_specify_path(tmp);
      }
  | K_ifnone specify_simple_path_decl ';'
      { PSpecPath*tmp = $2;
	if (tmp) {
	      tmp->conditional = true;
	      tmp->condition = 0;
	}
	pform_module_specify_path(tmp);
      }
  | K_ifnone specify_edge_path_decl ';'
      { yyerror(@1, "ifnone may only be used with a simple module path (IEEE 1800 30.4.4.4).");
	yyerrok;
      }
  | K_Sfullskew '(' spec_reference_event ',' spec_reference_event
    ',' delay_value ',' delay_value fullskew_opt_args ')' ';'
      {
	// $fullskew(ref, data, l1, l2): skew check in both directions.
	pform_timing_check_fullskew(@1, *$3, *$5, $7, $9,
				    $10->notifier, $10->event_based_flag,
				    $10->remain_active_flag);
	delete $3;
	delete $5;
	delete $10->notifier;
	delete $10->event_based_flag;
	delete $10->remain_active_flag;
	delete $10; // fullskew_opt_args
      }
  | K_Shold '(' spec_reference_event ',' spec_reference_event
    ',' delay_value spec_notifier_opt ')' ';'
      {
	// $hold(ref, data, limit): timestamp=ref, timecheck=data.
	pform_timing_check_pair(@1, "$hold", *$3, *$5, $7, false, $8);
	delete $3;
	delete $5;
	delete $8;
      }
  | K_Snochange '(' spec_reference_event ',' spec_reference_event
	  ',' delay_value ',' delay_value spec_notifier_opt ')' ';'
      {
	// $nochange(edge ref, data, start_off, end_off): data must not
	// change during the reference level following the edge.
	pform_timing_check_nochange(@1, *$3, *$5, $7, $9, $10);
	delete $3;
	delete $5;
	delete $10; // spec_notifier_opt
      }
  | K_Speriod '(' spec_reference_event ',' delay_value
    spec_notifier_opt ')' ';'
      {
	pform_timing_check_period(@1, *$3, $5, $6);
	delete $3;
	delete $6;
      }
  | K_Srecovery '(' spec_reference_event ',' spec_reference_event
    ',' delay_value spec_notifier_opt ')' ';'
      {
	// $recovery(ref, data, limit): timestamp=ref, timecheck=data.
	pform_timing_check_pair(@1, "$recovery", *$3, *$5, $7, false, $8);
	delete $3;
	delete $5;
	delete $8;
      }
  | K_Srecrem '(' spec_reference_event ',' spec_reference_event
    ',' expr_mintypmax ',' expr_mintypmax recrem_opt_args ')' ';'
      {
	// $recrem(ref, data, rec, rem) = $recovery(ref, data, rec) +
	// $removal(ref, data, rem).
	pform_timing_check_setuphold_recrem(@1, "$recrem",
						  *$3, *$5, $7, $9,
						  $10->notifier,
						  $10->timestamp_cond,
						  $10->timecheck_cond);

	PRecRem*recrem = pform_make_recrem(@1, $3, $5, $7, $9, $10);
	pform_module_timing_check(recrem);

	delete $10; // setuphold_recrem_opt_notifier
      }
  | K_Sremoval '(' spec_reference_event ',' spec_reference_event
    ',' delay_value spec_notifier_opt ')' ';'
      {
	// $removal(ref, data, limit): the check fires at the async
	// control (reference) event, measured since the clock (data).
	pform_timing_check_pair(@1, "$removal", *$5, *$3, $7, false, $8);
	delete $3;
	delete $5;
	delete $8;
      }
  | K_Ssetup '(' spec_reference_event ',' spec_reference_event
    ',' delay_value spec_notifier_opt ')' ';'
      {
	// $setup(data, ref, limit): timestamp=data, timecheck=ref.
	pform_timing_check_pair(@1, "$setup", *$3, *$5, $7, false, $8);
	delete $3;
	delete $5;
	delete $8;
      }
  | K_Ssetuphold '(' spec_reference_event ',' spec_reference_event
    ',' expr_mintypmax ',' expr_mintypmax setuphold_opt_args ')' ';'
      {
	// The synthesized checkers use clones of limits and conditions;
	// originals go to PSetupHold for delayed-signal aliasing.
	pform_timing_check_setuphold_recrem(@1, "$setuphold",
						  *$3, *$5, $7, $9,
						  $10->notifier,
						  $10->timestamp_cond,
						  $10->timecheck_cond);

	PSetupHold*setuphold = pform_make_setuphold(@1, $3, $5, $7, $9, $10);
	pform_module_timing_check(setuphold);

	delete $10; // setuphold_recrem_opt_notifier
      }
  | K_Sskew '(' spec_reference_event ',' spec_reference_event
    ',' delay_value spec_notifier_opt ')' ';'
      {
	// $skew(ref, data, limit): violation if data lags ref by MORE
	// than the limit.
	pform_timing_check_pair(@1, "$skew", *$3, *$5, $7, true, $8);
	delete $3;
	delete $5;
	delete $8;
      }
  | K_Stimeskew '(' spec_reference_event ',' spec_reference_event
    ',' delay_value timeskew_opt_args ')' ';'
      {
	// $timeskew(ref, data, limit): timer-based unless the
	// event_based flag is set (IEEE 1800-2017/2023 31.4.2).
	pform_timing_check_timeskew(@1, *$3, *$5, $7,
				    $8->notifier, $8->event_based_flag,
				    $8->remain_active_flag);
	delete $3;
	delete $5;
	delete $8->notifier;
	delete $8->event_based_flag;
	delete $8->remain_active_flag;
	delete $8; // timeskew_opt_args
      }
  | K_Swidth '(' spec_reference_event ',' delay_value ',' expression
    spec_notifier_opt ')' ';'
      {
	pform_timing_check_width(@1, *$3, $5, $7, $8);
	delete $3;
	delete $8;
      }
  | K_Swidth '(' spec_reference_event ',' delay_value ')' ';'
      {
	pform_timing_check_width(@1, *$3, $5, nullptr, nullptr);
	delete $3;
      }
  | K_pulsestyle_onevent specify_path_identifiers ';'
      {
	for (const pform_specify_terminal_t&terminal : *$2) {
	      if (pform_specify_path_output_previously_declared(terminal))
		    yyerror(@3, "error: A module path output cannot appear in a pulse style declaration after it has appeared in a module path declaration (IEEE 1800-2017/2023 30.7.4.1).");
	      pform_specify_path_ondetect(terminal, false);
	}
	delete $2; // specify_path_identifiers
      }
  | K_pulsestyle_ondetect specify_path_identifiers ';'
      {
	for (const pform_specify_terminal_t&terminal : *$2) {
	      if (pform_specify_path_output_previously_declared(terminal))
		    yyerror(@3, "error: A module path output cannot appear in a pulse style declaration after it has appeared in a module path declaration (IEEE 1800-2017/2023 30.7.4.1).");
	      pform_specify_path_ondetect(terminal, true);
	}
	delete $2; // specify_path_identifiers
      }
  | K_showcancelled specify_path_identifiers ';'
      {
	for (const pform_specify_terminal_t&terminal : *$2) {
	      if (pform_specify_path_output_previously_declared(terminal))
		    yyerror(@3, "error: A module path output cannot appear in a showcancelled declaration after it has appeared in a module path declaration (IEEE 1800-2017/2023 30.7.4.2).");
	      pform_specify_path_showcancelled(terminal, true);
	}
	delete $2; // specify_path_identifiers
      }
  | K_noshowcancelled specify_path_identifiers ';'
      {
	for (const pform_specify_terminal_t&terminal : *$2) {
	      if (pform_specify_path_output_previously_declared(terminal))
		    yyerror(@3, "error: A module path output cannot appear in a noshowcancelled declaration after it has appeared in a module path declaration (IEEE 1800-2017/2023 30.7.4.2).");
	      pform_specify_path_showcancelled(terminal, false);
	}
	delete $2; // specify_path_identifiers
      }
  ;

specify_item_list
  : specify_item
  | specify_item_list specify_item
  ;

specify_item_list_opt
  : /* empty */
      {  }
  | specify_item_list
      {  }

specify_edge_path_decl
  : specify_edge_path '=' '(' delay_value_list ')'
      { $$ = pform_assign_path_delay($1, $4); }
  | specify_edge_path '=' delay_value_simple
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($3);
	$$ = pform_assign_path_delay($1, tmp);
      }
  ;

edge_operator
  : K_posedge { $$ = '+'; }
  | K_negedge { $$ = '-'; }
  | K_edge    { $$ = '*'; }
  ;

specify_edge_path
  : '('               specify_path_identifiers spec_polarity
    K_EG '(' specify_path_identifiers polarity_operator expression ')' ')'
      { $$ = pform_make_specify_edge_path(@1, 0, $2, $3, false, $6, $8); }
  | '(' edge_operator specify_path_identifiers spec_polarity
    K_EG '(' specify_path_identifiers polarity_operator expression ')' ')'
      { $$ = pform_make_specify_edge_path(@1, $2, $3, $4, false, $7, $9);
      }
  | '('               specify_path_identifiers spec_polarity
    K_SG  '(' specify_path_identifiers polarity_operator expression ')' ')'
      { $$ = pform_make_specify_edge_path(@1, 0, $2, $3, true, $6, $8); }
  | '(' edge_operator specify_path_identifiers spec_polarity
    K_SG '(' specify_path_identifiers polarity_operator expression ')' ')'
      { $$ = pform_make_specify_edge_path(@1, $2, $3, $4, true, $7, $9);
      }
  ;

polarity_operator
  : K_PO_POS { $$ = '+'; }
  | K_PO_NEG { $$ = '-'; }
  | ':'      { $$ = ':'; }
  ;

specify_simple_path_decl
  : specify_simple_path '=' '(' delay_value_list ')'
      { $$ = pform_assign_path_delay($1, $4); }
  | specify_simple_path '=' path_delay_expr
      { std::list<PExpr*>*tmp = new std::list<PExpr*>;
	tmp->push_back($3);
	$$ = pform_assign_path_delay($1, tmp);
      }
  | specify_simple_path '=' '(' error ')'
      { yyerror(@3, "Syntax error in delay value list.");
	yyerrok;
	$$ = 0;
      }
  ;

specify_simple_path
  : '(' specify_path_identifiers spec_polarity K_EG specify_path_identifiers ')'
      { $$ = pform_make_specify_path(@1, $2, $3, false, $5); }
  | '(' specify_path_identifiers spec_polarity K_SG specify_path_identifiers ')'
      { $$ = pform_make_specify_path(@1, $2, $3, true, $5); }
  | '(' error ')'
      { yyerror(@1, "Invalid simple path");
	yyerrok;
      }
  ;

specify_path_identifiers
  : specify_path_terminal
      { std::list<pform_specify_terminal_t>*tmp =
	      new std::list<pform_specify_terminal_t>;
	tmp->push_back(*$1);
	delete $1;
	$$ = tmp;
      }
  | specify_path_identifiers ',' specify_path_terminal
      { std::list<pform_specify_terminal_t>*tmp = $1;
	tmp->push_back(*$3);
	delete $3;
	$$ = tmp;
      }
  ;

specify_path_terminal
  : IDENTIFIER
      { $$ = new pform_specify_terminal_t(lex_strings.make($1));
	delete[]$1;
      }
  | IDENTIFIER '[' expr_primary ']'
      { $$ = new pform_specify_terminal_t(lex_strings.make($1));
	$$->sel = 'b';
	$$->msb = $3;
	delete[]$1;
      }
  | IDENTIFIER '[' expr_primary polarity_operator expr_primary ']'
      { $$ = new pform_specify_terminal_t(lex_strings.make($1));
	$$->sel = $4;
	$$->msb = $3;
	$$->lsb = $5;
	delete[]$1;
      }
  | IDENTIFIER '.' IDENTIFIER
      { $$ = new pform_specify_terminal_t(lex_strings.make($1),
					       lex_strings.make($3));
	delete[]$1;
	delete[]$3;
      }
  | IDENTIFIER '.' IDENTIFIER '[' expr_primary ']'
      { $$ = new pform_specify_terminal_t(lex_strings.make($1),
					       lex_strings.make($3));
	$$->sel = 'b';
	$$->msb = $5;
	delete[]$1;
	delete[]$3;
      }
  | IDENTIFIER '.' IDENTIFIER '[' expr_primary polarity_operator expr_primary ']'
      { $$ = new pform_specify_terminal_t(lex_strings.make($1),
					       lex_strings.make($3));
	$$->sel = $6;
	$$->msb = $5;
	$$->lsb = $7;
	delete[]$1;
	delete[]$3;
      }
  ;

specparam
  : IDENTIFIER '=' expr_mintypmax
      { pform_set_specparam(@1, lex_strings.make($1), specparam_active_range, $3);
	delete[]$1;
      }
  | PATHPULSE_IDENTIFIER '=' expression
      { pform_set_pathpulse(@1, $1, $3, 0);
	delete[]$1;
      }
  | PATHPULSE_IDENTIFIER '=' '(' expression ',' expression ')'
      { pform_set_pathpulse(@1, $1, $4, $6);
	delete[]$1;
      }
  ;

specparam_list
  : specparam
  | specparam_list ',' specparam
  ;

specparam_decl
  : specparam_list
  | dimensions
      { specparam_active_range = $1; }
    specparam_list
      { specparam_active_range = 0; }
  ;

spec_polarity
  : '+'  { $$ = '+'; }
  | '-'  { $$ = '-'; }
  |      { $$ = 0;   }
  ;

// TODO spec_controlled_reference_event
spec_reference_event
  : hierarchy_identifier
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$1;
	event->posedge = false;
	event->negedge = false;
	event->condition = nullptr;
	delete $1;
	$$ = event;
      }
  | hierarchy_identifier K_TAND expression
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$1;
	event->posedge = false;
	event->negedge = false;
	event->condition = std::unique_ptr<PExpr>($3);
	delete $1;
	$$ = event;
      }
  | K_posedge hierarchy_identifier
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$2;
	event->posedge = true;
	event->negedge = false;
	event->condition = nullptr;
	delete $2;
	$$ = event;
      }
  | K_negedge hierarchy_identifier
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$2;
	event->posedge = false;
	event->negedge = true;
	event->condition = nullptr;
	delete $2;
	$$ = event;
      }
  | K_posedge hierarchy_identifier K_TAND expression
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$2;
	event->posedge = true;
	event->negedge = false;
	event->condition = std::unique_ptr<PExpr>($4);
	delete $2;
	$$ = event;
      }
  | K_negedge hierarchy_identifier K_TAND expression
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$2;
	event->posedge = false;
	event->negedge = true;
	event->condition = std::unique_ptr<PExpr>($4);
	delete $2;
	$$ = event;
      }
  | K_edge '[' edge_descriptor_list ']' hierarchy_identifier
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$5;
	event->posedge = false;
	event->negedge = false;
	event->edges = *$3;
	event->condition = nullptr;
	delete $3;
	delete $5;
	$$ = event;
      }
  | K_edge '[' edge_descriptor_list ']' hierarchy_identifier K_TAND expression
      { PTimingCheck::event_t* event = new PTimingCheck::event_t;
	event->name = *$5;
	event->posedge = false;
	event->negedge = false;
	event->edges = *$3;
	event->condition = std::unique_ptr<PExpr>($7);
	delete $3;
	delete $5;
	$$ = event;
      }
  ;

  /* The edge_descriptor is detected by the lexor as the various
     2-letter edge sequences (01, 0x, 0z, 10, 1x, 1z, x0, x1, z0, z1);
     the lexer passes the text through so the transition set reaches
     the timing-check synthesizer. */
edge_descriptor_list
  : edge_descriptor_list ',' K_edge_descriptor
      { $$ = $1;
	$$->push_back(edge_descriptor_type_($3));
	delete[]$3;
      }
  | K_edge_descriptor
      { $$ = new std::vector<PTimingCheck::EdgeType>;
	$$->push_back(edge_descriptor_type_($1));
	delete[]$1;
      }
  ;

setuphold_opt_args
  : setuphold_recrem_opt_notifier
    { $$ = $1; }
  |
    { $$ = new PTimingCheck::optional_args_t; }
  ;

recrem_opt_args
  : setuphold_recrem_opt_notifier
    { $$ = $1; }
  |
    { $$ = new PTimingCheck::optional_args_t; }
  ;

  /* The following rules are used for the optional arguments
     in $recrem and $setuphold */
setuphold_recrem_opt_notifier
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' hierarchy_identifier // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->notifier = $2;
        $$ = args;
      }
  | ',' setuphold_recrem_opt_timestamp_cond // Empty
      { $$ = $2; }
  | ',' hierarchy_identifier setuphold_recrem_opt_timestamp_cond
        {
          $$ = $3;
          $$->notifier = $2;
        }
  ;

setuphold_recrem_opt_timestamp_cond
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' expression // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->timestamp_cond = $2;
        $$ = args;
      }
  | ',' setuphold_recrem_opt_timecheck_cond // Empty
      { $$ = $2; }
  | ',' expression setuphold_recrem_opt_timecheck_cond
        {
          $$ = $3;
          $$->timestamp_cond = $2;
        }
  ;

setuphold_recrem_opt_timecheck_cond
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' expression // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->timecheck_cond = $2;
        $$ = args;
      }
  | ',' setuphold_recrem_opt_delayed_reference // Empty
      { $$ = $2; }
  | ',' expression setuphold_recrem_opt_delayed_reference
        {
          $$ = $3;
          $$->timecheck_cond = $2;
        }
  ;

setuphold_recrem_opt_delayed_reference
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' hierarchy_identifier // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->delayed_reference = $2;
        $$ = args;
      }
  | ',' setuphold_recrem_opt_delayed_data // Empty
      { $$ = $2; }
  | ',' hierarchy_identifier setuphold_recrem_opt_delayed_data
        {
          $$ = $3;
          $$->delayed_reference = $2;
        }
  ;

setuphold_recrem_opt_delayed_data
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' hierarchy_identifier // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->delayed_data = $2;
        $$ = args;
      }
  ;

timeskew_opt_args
  : timeskew_fullskew_opt_notifier
    { $$ = $1; }
  |
    { $$ = new PTimingCheck::optional_args_t; }
  ;

fullskew_opt_args
  : timeskew_fullskew_opt_notifier
    { $$ = $1; }
  |
    { $$ = new PTimingCheck::optional_args_t; }
  ;

  /* The following rules are used for the optional arguments
     in $timeskew and $fullskew */
timeskew_fullskew_opt_notifier
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' hierarchy_identifier // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->notifier = $2;
        $$ = args;
      }
  | ',' timeskew_fullskew_opt_event_based_flag // Empty
      { $$ = $2; }
  | ',' hierarchy_identifier timeskew_fullskew_opt_event_based_flag
        {
          $$ = $3;
          $$->notifier = $2;
        }
  ;

timeskew_fullskew_opt_event_based_flag
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' expression // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->event_based_flag = $2;
        $$ = args;
      }
  | ',' timeskew_fullskew_opt_remain_active_flag // Empty
      { $$ = $2; }
  | ',' expression timeskew_fullskew_opt_remain_active_flag
        {
          $$ = $3;
          $$->event_based_flag = $2;
        }
  ;

timeskew_fullskew_opt_remain_active_flag
  : ',' // Empty and end of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        $$ = args;
      }
  | ',' expr_mintypmax // End of list
      {
        PTimingCheck::optional_args_t* args = new PTimingCheck::optional_args_t;
        args->remain_active_flag = $2;
        $$ = args;
      }
  ;

spec_notifier_opt
  : /* empty */
      { $$ = nullptr; }
  | spec_notifier
      { $$ = $1; }
  ;

spec_notifier
  : ','
      { $$ = nullptr; }
  | ','  hierarchy_identifier
      { $$ = $2; }
  ;

subroutine_call
  : hierarchy_identifier argument_list_parens_opt
      { PCallTask*tmp = pform_make_call_task(@1, *$1, *$2);
	delete $1;
	delete $2;
	$$ = tmp;
      }
  | attributed_array_method_call
      { pform_attr_method_call_t*call = $1;
	if (call->path) {
	      PCallTask*tmp = pform_make_call_task(@1, *call->path, *call->args);
	      if (call->with_expr) {
		    std::vector<PExpr*> wc;
		    wc.push_back(call->with_expr);
		    tmp->set_with_constraints(std::move(wc));
	      }
	      $$ = tmp;
	      delete call->path;
	      delete call->args;
	} else {
	      $$ = pform_receiver_method_task(
		    @1, call->receiver, call->method,
		    call->args, call->with_expr);
	}
	call->receiver = 0;
	call->path = 0;
	call->args = 0;
	call->with_expr = 0;
	delete call;
      }
  | hierarchy_identifier argument_list_parens '.' IDENTIFIER argument_list_parens_opt
      { /* Method-call statement on a call result: f(args).method(args);
	   (IEEE 1800-2017 8.10). The receiver call is preserved as an
	   expression and the method is dispatched against its exact
	   result type at elaboration. */
	PECallFunction*rcv = pform_make_call_function(@1, *$1, *$2, 0);
	PCallTask*tmp = new PCallTask(rcv, lex_strings.make($4), *$5);
	FILE_NAME(tmp, @3);
	delete $1;
	delete $2;
	delete[]$4;
	delete $5;
	$$ = tmp;
      }
  | hierarchy_identifier argument_list_parens '.' IDENTIFIER
    attribute_instance_list argument_list_parens_opt
      { /* Syntax 7-5 attribute form of the call-result statement above.
	   Keep this beside the already-established receiver-call production:
	   introducing a second receiver prefix elsewhere steals ordinary f(). */
	PECallFunction*rcv = pform_make_call_function(@1, *$1, *$2, 0);
	$$ = pform_receiver_method_task(
	      @3, rcv, lex_strings.make($4), $6, 0);
	delete $1;
	delete $2;
	delete[]$4;
	pform_discard_call_attributes($5);
      }
  | hierarchy_identifier argument_list_parens '.' K_unique argument_list_parens_opt
      { /* Keyword-named locator statement on a call result:
	   make_queue().unique();.  Preserve the receiver exactly as the
	   IDENTIFIER sibling does. */
	PECallFunction*rcv = pform_make_call_function(@1, *$1, *$2, 0);
	PCallTask*tmp = new PCallTask(rcv, lex_strings.make("unique"), *$5);
	FILE_NAME(tmp, @3);
	delete $1;
	delete $2;
	delete $5;
	$$ = tmp;
      }
  | hierarchy_identifier argument_list_parens '.' K_unique
    attribute_instance_list argument_list_parens_opt
      { PECallFunction*rcv = pform_make_call_function(@1, *$1, *$2, 0);
	$$ = pform_receiver_method_task(
	      @3, rcv, lex_strings.make("unique"), $6, 0);
	delete $1;
	delete $2;
	pform_discard_call_attributes($5);
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens '.' IDENTIFIER argument_list_parens_opt
      { /* Method-call statement on a static-method call result:
	   Class::get(args).method(args); (IEEE 1800-2017 8.10, 8.23). */
	pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*rcv = pform_make_call_function(@1, hident, *$4, 0);
	rcv->set_scoped_type_prefix();
	PCallTask*tmp = new PCallTask(rcv, lex_strings.make($6), *$7);
	FILE_NAME(tmp, @5);
	delete[]$1.text;
	delete[]$3;
	delete $4;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER argument_list_parens '.' IDENTIFIER argument_list_parens_opt
      { /* Method-call statement on a parameterized static-method call
	   result: Class#(args)::get(args).method(args);
	   (IEEE 1800-2017 8.10, 8.25). */
	pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PECallFunction*rcv = pform_make_call_function(@1, hident, *$5, $2);
	PCallTask*tmp = new PCallTask(rcv, lex_strings.make($7), *$8);
	FILE_NAME(tmp, @6);
	delete[]$1.text;
	delete[]$4;
	delete $5;
	delete[]$7;
	delete $8;
	$$ = tmp;
      }
  | package_scope hierarchy_identifier { lex_in_package_scope(0); } argument_list_parens_opt
      { /* Statement form of `pkg::func(args)` â€” preserves the package
	   context so symbol_search resolves into the package, not into
	   `this.func` (which would mis-dispatch as a virtual method). */
	PCallTask*tmp = new PCallTask($1, *$2, *$4);
	tmp->set_scoped_type_prefix();
	FILE_NAME(tmp, @2);
	delete $2;
	delete $4;
	$$ = tmp;
      }
  | package_scoped_lvalue argument_list_parens_opt
      { PEIdent*prefix = dynamic_cast<PEIdent*>($1);
	assert(prefix);
	pform_scoped_name_t scoped = prefix->path();
	PCallTask*tmp = new PCallTask(scoped.package, scoped.name, *$2);
	tmp->set_leading_type_args(prefix->take_leading_type_args());
	tmp->set_scoped_type_prefix();
	FILE_NAME(tmp, @1);
	delete prefix;
	delete $2;
	$$ = tmp;
	}
  | hierarchy_identifier '.' K_unique argument_list_parens_opt
      { /* Statement form of q.unique() â€” `unique` is a keyword so it isn't
	   captured by the IDENTIFIER rule above. */
	pform_name_t *nm = $1;
	nm->push_back(name_component_t(lex_strings.make("unique")));
	PCallTask*tmp = pform_make_call_task(@1, *nm, *$4);
	delete nm;
	delete $4;
	$$ = tmp;
      }
  | class_hierarchy_identifier argument_list_parens_opt
      { PCallTask*tmp = new PCallTask(*$1, *$2);
	FILE_NAME(tmp, @1);
	delete $1;
	delete $2;
	$$ = tmp;
      }
  | parameterized_scoped_identifier '.' identifier_name argument_list_parens_opt
      { PCallTask*tmp = pform_receiver_method_task(
              @1, pform_scoped_method_receiver(
                    @1, dynamic_cast<PEIdent*>($1)),
              lex_strings.make($3), $4, 0);
        delete[]$3;
        $$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$5, $2);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$4;
	delete $5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$5, $2);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$4.text;
	delete $5;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$4);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3.text;
	delete $4;
	$$ = tmp;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1;
	delete[]$3;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$7, $2);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$4.text;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER type_parameter_value K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($4.text)));
	hident.push_back(name_component_t(lex_strings.make($6.text)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$7, $2);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$4.text;
	delete[]$6.text;
	delete $7;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3.text;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5.text)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$6);
	tmp->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3.text;
	delete[]$5.text;
	delete $6;
	$$ = tmp;
      }
  | SYSTEM_IDENTIFIER argument_list_parens_opt
	{ if (strcmp($1, "$dumpports") == 0) gn_dumpports_flag = true;
	if (strcmp($1, "$sdf_annotate") == 0) gn_sdf_annotate_flag = true;
	PCallTask*tmp = new PCallTask(lex_strings.make($1), *$2);
	FILE_NAME(tmp,@1);
	delete[]$1;
	delete $2;
	$$ = tmp;
      }
  | PRINTTIMESCALE argument_list_parens_opt
	{ $$ = pform_make_printtimescale_call(@1, $2); }
  | PRINTTIMESCALE '(' PACKAGE_IDENTIFIER ')'
	{ pform_name_t path;
	  path.push_back(name_component_t($3->pscope_name()));
	  PEIdent*scope_arg = new PEIdent($3, path, @3.lexical_pos);
	  FILE_NAME(scope_arg, @3);
	  std::list<named_pexpr_t>*args = new std::list<named_pexpr_t>;
	  named_pexpr_t parm;
	  FILE_NAME(&parm, @3);
	  parm.name = perm_string();
	  parm.parm = scope_arg;
	  args->push_back(parm);
	  $$ = pform_make_printtimescale_call(@1, args);
	}
  | expr_primary '.' IDENTIFIER argument_list_parens_opt
      { /* Method-call statement on an expression, e.g. pkg::queue.push_back(x).
	   When the expr_primary is a PEIdent (typical for TYPE_IDENTIFIER or
	   hierarchy_identifier reductions, including the case where an
	   interface instance shares its name with the interface type), splice
	   its path into the PCallTask hierarchy so the receiver is preserved.
	   Otherwise preserve the primary as an arbitrary receiver and defer
	   method/property dispatch until its exact type is elaborated. */
	PCallTask*tmp = nullptr;
	PEIdent*pid = dynamic_cast<PEIdent*>($1);
	if (pid && !pid->path().package) {
	      pform_name_t hident = pid->path().name;
	      hident.push_back(name_component_t(lex_strings.make($3)));
	      tmp = new PCallTask(hident, *$4);
	} else if (pid && pid->path().package) {
	      pform_name_t hident = pid->path().name;
	      hident.push_back(name_component_t(lex_strings.make($3)));
	      tmp = new PCallTask(pid->path().package, hident, *$4);
	} else {
	      tmp = new PCallTask($1, lex_strings.make($3), *$4);
	}
	if (pid && pid->has_scoped_type_prefix())
	      tmp->set_scoped_type_prefix();
	FILE_NAME(tmp, @2);
	if (pid)
	      delete pid;
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | package_scope hierarchy_identifier argument_list_parens_opt
      { PCallTask*tmp = new PCallTask($1, *$2, *$3);
	tmp->set_scoped_type_prefix();
	FILE_NAME(tmp, @2);
	lex_in_package_scope(0);
	delete $2;
	delete $3;
	$$ = tmp;
      }
  | package_scope hierarchy_identifier '.' IDENTIFIER argument_list_parens_opt
      { pform_name_t hident = *$2;
	hident.push_back(name_component_t(lex_strings.make($4)));
	PCallTask*tmp = new PCallTask($1, hident, *$5);
	FILE_NAME(tmp, @4);
	lex_in_package_scope(0);
	delete $2;
	delete[]$4;
	delete $5;
	$$ = tmp;
      }
  | package_scope TYPE_IDENTIFIER '.' IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($2.text)));
	hident.push_back(name_component_t(lex_strings.make($4)));
	PCallTask*tmp = new PCallTask($1, hident, *$5);
	FILE_NAME(tmp, @4);
	lex_in_package_scope(0);
	delete[]$2.text;
	delete[]$4;
	delete $5;
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*tmp = new PCallTask($1, hident, *$4);
	FILE_NAME(tmp, @3);
	delete[]$3;
	delete $4;
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens '.' IDENTIFIER
    argument_list_parens_opt
      { /* Method-call statement on a package function's result:
	   pkg::f(args).method(args); (IEEE 1800-2017/2023 8.10). OpenTitan's
	   sec_cm_pkg::find_sec_cm_if_proxy(.path(p), .is_regex(1)).disable_fi(). */
	pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3)));
	PECallFunction*rcv = new PECallFunction($1, hident, *$4);
	FILE_NAME(rcv, @3);
	PCallTask*tmp = new PCallTask(rcv, lex_strings.make($6), *$7);
	FILE_NAME(tmp, @5);
	delete[]$3;
	delete $4;
	delete[]$6;
	delete $7;
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER '.' IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PCallTask*tmp = new PCallTask($1, hident, *$6);
	FILE_NAME(tmp, @4);
	delete[]$3;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER '.' IDENTIFIER argument_list_parens_opt
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	PCallTask*tmp = new PCallTask($1, hident, *$6);
	FILE_NAME(tmp, @4);
	delete[]$3.text;
	delete[]$5;
	delete $6;
	$$ = tmp;
      }
  | hierarchy_identifier '(' error ')'
      { yyerror(@3, "error: Syntax error in task arguments.");
	std::list<named_pexpr_t> pt;
	PCallTask*tmp = pform_make_call_task(@1, *$1, pt);
	delete $1;
	$$ = tmp;
      }
  ;

statement_item
  : statement_item_unmarked
      { const PAssign_*assign = dynamic_cast<const PAssign_*>($1);
	$$ = coverage_source_statement($1, !assign || !assign->has_timing_control());
      }
  ;

statement_item_unmarked /* This is roughly statement_item in the LRM */

  /* assign and deassign statements are procedural code to do
     structural assignments, and to turn that structural assignment
     off. This is stronger than any other assign, but weaker than the
     force assignments. */

  : labeled_statement_scope_start attribute_list_opt statement_item
      { if ($3) pform_bind_attributes($3->attributes, $2);
	else yyerror(@1, "error: A statement label cannot precede a declaration.");
	$$ = pform_finish_labeled_statement($1, $3);
	$1 = nullptr;
	}

  | labeled_statement_scope_start attribute_list_opt ';'
      { PNoop*tmp = new PNoop;
	FILE_NAME(tmp, @3);
	pform_bind_attributes(tmp->attributes, $2);
	$$ = pform_finish_labeled_statement($1, tmp);
	$1 = nullptr;
      }
  | K_assign lpvalue '=' expression ';'
      { PCAssign*tmp = new PCAssign($2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_assign parameterized_scoped_identifier '=' expression ';'
      { PCAssign*tmp = new PCAssign($2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  /* IEEE 1800-2023 17.3: a checker instantiated in procedural code is a
     procedural checker instance. */
  | IDENTIFIER IDENTIFIER '(' port_conn_expression_list_with_nuls ')' ';'
      { lgate*gate = new lgate;
	gate->name = $2;
	gate->parms = $4;
	FILE_NAME(gate, @2);
	$$ = pform_procedural_checker_instance(@1, lex_strings.make($1), gate);
	delete[]$1;
	delete[]$2;
      }
  | IDENTIFIER IDENTIFIER '(' port_name_list ')' ';'
      { lgate*gate = new lgate;
	gate->name = $2;
	gate->parms_by_name = $4;
	FILE_NAME(gate, @2);
	$$ = pform_procedural_checker_instance(@1, lex_strings.make($1), gate);
	delete[]$1;
	delete[]$2;
      }
  /* IEEE 1800-2017 9.3.1 permits a statement label before a sequential
     block (`name: begin ... end`). Treat it as the equivalent named block
     form `begin : name ... end`, preserving its scope and disable target. */
  | labeled_begin_scope_start
    block_item_decls_opt
      { if ($2) pform_block_decls_requires_sv(); }
    statement_or_null_list_opt K_end label_opt
      { PBlock*tmp = pform_finish_procedural_block($1);
	if ($4) tmp->set_statement(*$4);
	delete $4;
	check_end_label(@6, "block", $1->label, $6);
	pform_destroy_procedural_block($1);
	$1 = nullptr;
	$$ = coverage_source_statement(tmp, true);
      }
  /* Work around ivlpp macro-default-arg expansion that may emit a stray
     ')' token immediately before a begin-end statement block. */
  | compat_begin_scope_start
    block_item_decls_opt
      { if ($2) pform_block_decls_requires_sv(); }
    statement_or_null_list_opt K_end label_opt
      { PBlock*tmp;
	tmp = pform_finish_procedural_block($1);
	if ($4) tmp->set_statement(*$4);
	delete $4;
	check_end_label(@6, "block", $1->label, $6);
	pform_destroy_procedural_block($1);
	$1 = nullptr;
	$$ = coverage_source_statement(tmp, true);
      }

  | K_deassign lpvalue ';'
      { PDeassign*tmp = new PDeassign($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_deassign parameterized_scoped_identifier ';'
      { PDeassign*tmp = new PDeassign($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }


  /* Force and release statements are similar to assignments,
     syntactically, but they will be elaborated differently. */

  | K_force lpvalue '=' expression ';'
      { PForce*tmp = new PForce($2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_force parameterized_scoped_identifier '=' expression ';'
      { PForce*tmp = new PForce($2, $4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_release lpvalue ';'
      { PRelease*tmp = new PRelease($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_release parameterized_scoped_identifier ';'
      { PRelease*tmp = new PRelease($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* Accept declaration-style statements for user types in procedural blocks.
     These are treated as declarations-only and emit no executable statement. */
  | K_const TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*tmp = pform_make_type_reference(@2, $2.type);
	pform_make_statement_var(@2, $3, tmp, nullptr, true);
	var_lifetime = LexicalScope::INHERITED;
	pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[]$2.text;
	$$ = nullptr;
      }
  | variable_lifetime_opt data_type list_of_variable_decl_assignments ';'
      { if ($2) pform_make_statement_var(@2, $3, $2, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	$$ = nullptr;
      }
  | data_type list_of_variable_decl_assignments ';'
      { if ($1) pform_make_statement_var(@1, $2, $1, nullptr, false);
	$$ = nullptr;
      }

  /* The lexer returns this carrier only while a task/function lexical scope
     is active. Register it as a true local parameter and emit no executable
     statement; the distinct token keeps the parser conflict profile stable. */
  | K_localparam_statement
      { param_is_local = true; }
    param_type parameter_assign_list ';'
      { $$ = nullptr; }

  /* `const <data_type> name = init;` intermixed with statements (not
     the first declaration in the block). The K_const TYPE_IDENTIFIER
     rule above only covers a user-defined type name; a `const` of a
     keyword-spelled type (`const int`, `const string`) or a
     package-scoped type (`const otp_ctrl_pkg::x_t`) never lexes as
     TYPE_IDENTIFIER, so it fell through to no rule at all here and
     was misparsed as the start of an ordinary (non-declaration)
     statement -- "Syntax in assignment statement l-value." A `const`
     declared FIRST in a block matched fine via block_item_decl before
     the parser committed to the statement-list path; only a `const`
     appearing after some other declaration or statement needed this
     alternative. Mirrors the two non-const rules just above. */
  | K_const variable_lifetime_opt data_type list_of_variable_decl_assignments ';'
      { if ($3) pform_make_statement_var(@3, $4, $3, nullptr, true);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	$$ = nullptr;
      }
  | K_const data_type list_of_variable_decl_assignments ';'
      { if ($2) pform_make_statement_var(@2, $3, $2, nullptr, true);
	$$ = nullptr;
      }

  /* An event declaration intermixed with statements. Leading variable
     declarations in a task/function/block body reduce out of the
     declaration section (the empty-K_const_opt vs empty-list conflict
     resolves toward the statement path) and are handled by the inline
     data_type declaration rule above â€” but `event e;` AFTER such a
     declaration then arrives in statement context, which had no event
     rule, so it exploded as "Malformed statement" (automatic_task,
     always_comb/ff/latch_warn). SystemVerilog allows declarations,
     including named events, intermixed with statements in procedural
     blocks (IEEE 1800-2017 6.18); register them exactly like the
     block_item_decl event rule does. */
  | K_event event_variable_list ';'
      { if ($2) pform_make_events(@1, $2);
	$$ = nullptr;
      }

  /* M4C-10: `static event`/`automatic event' arriving through this same
     intermixed-with-statements path (see the comment above -- this is
     exactly where a *leading* `event' declaration in a block lands, since
     the empty-K_const_opt vs empty-list conflict already resolves this
     position toward the statement path before block_item_decl ever gets
     a look at it). Mirrors the block_item_decl alternative of the same
     name; measured with bison -v: 495/1161 before and after, unchanged. */
  | lifetime K_event event_variable_list ';'
      { pform_requires_sv(@1, "Overriding default event lifetime");
	pform_check_event_lifetime(@1, $1);
	if ($3) pform_make_events(@2, $3,
		$1 == LexicalScope::STATIC ? IVL_VLT_STATIC
		                           : IVL_VLT_AUTOMATIC);
	$$ = nullptr;
      }

  /* The iverilog extension `reg <data_type> name;` (e.g.
     `reg bool [5:0] v;`) in statement context -- the same early-exit
     leaves it without a rule because data_type does not derive K_reg
     (ivtest constfunc8). Mirror the block_item_decl extension rule. */
  | K_reg data_type list_of_variable_decl_assignments ';'
      { if ($2) pform_make_statement_var(@2, $3, $2, nullptr, false);
	$$ = nullptr;
      }

  /* A non-ANSI task/function port direction declaration that arrives
     after the body has left the tf_item declaration section (same
     early-exit mechanism as the event rule above): `int x; input x;`
     or `input B; integer B; output C; ...` (ivtest task_nonansi_*2,
     task_iotypes). Route it back into the task-port machinery; the
     ports are appended now and set_ports() prepends the tf_item ports
     at end so declaration order is preserved. Only legal at the top
     level of a task/function body. */
  | tf_port_direction K_var_opt data_type_or_implicit list_of_port_identifiers ';'
      { PTaskFunc*routine = current_task
	      ? static_cast<PTaskFunc*>(current_task)
	      : static_cast<PTaskFunc*>(current_function);
	if (routine && pform_peek_scope() == routine) {
	      std::vector<pform_tf_port_t>*ports =
		    pform_make_task_ports(@1, $1.direction, $3, $4, true,
				  $1.is_const, $1.is_ref_static);
	      routine->append_stmt_port_decls(ports);
	} else {
	      yyerror(@1, "error: Task/function port direction declarations "
			  "are only allowed in a task or function body.");
	}
	$$ = nullptr;
      }
  | variable_lifetime_opt TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@2, $2.type);
	pform_make_statement_var(@2, $3, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $2.text;
	$$ = nullptr;
      }
  | TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@1, $1.type);
	pform_make_statement_var(@1, $2, dtype, nullptr, false);
	delete[] $1.text;
	$$ = nullptr;
      }
  | variable_lifetime_opt TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@2, $2.type, nullptr, $3);
	pform_make_statement_var(@2, $4, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $2.text;
	$$ = nullptr;
      }
  | TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@1, $1.type, nullptr, $2);
	pform_make_statement_var(@1, $3, dtype, nullptr, false);
	delete[] $1.text;
	$$ = nullptr;
      }
  | variable_lifetime_opt package_scope IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($2, $3);
	if (!type) {
	      // Package-scoped class handles can be referenced before class bodies.
	      pform_forward_typedef(@3, lex_strings.make($3), typedef_t::CLASS);
	      type = pform_test_type_identifier(@3, $3);
	}
	lex_in_package_scope(0);
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@3, type, $2, $4);
	      pform_make_statement_var(@3, $5, dtype, nullptr, false);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $3;
	$$ = nullptr;
      }
  | package_scope IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($1, $2);
	if (!type) {
	      // Package-scoped class handles can be referenced before class bodies.
	      pform_forward_typedef(@2, lex_strings.make($2), typedef_t::CLASS);
	      type = pform_test_type_identifier(@2, $2);
	}
	lex_in_package_scope(0);
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@2, type, $1, $3);
	      pform_make_statement_var(@2, $4, dtype, nullptr, false);
	}
	delete[] $2;
	$$ = nullptr;
      }
  | variable_lifetime_opt package_scope TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*dtype = pform_make_type_reference(@3, $3.type, $2, $4);
	pform_make_statement_var(@3, $5, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $3.text;
	$$ = nullptr;
      }
  | package_scope TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*dtype = pform_make_type_reference(@2, $2.type, $1, $3);
	pform_make_statement_var(@2, $4, dtype, nullptr, false);
	delete[] $2.text;
	$$ = nullptr;
      }
  | variable_lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { data_type_t*dtype = make_class_scoped_typeref(@2, @4, $2.type, $4);
	if (dtype) pform_make_statement_var(@2, $5, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $2.text;
	delete[] $4;
	$$ = nullptr;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { data_type_t*dtype = make_class_scoped_typeref(@1, @3, $1.type, $3);
	if (dtype) pform_make_statement_var(@1, $4, dtype, nullptr, false);
	delete[] $1.text;
	delete[] $3;
	$$ = nullptr;
      }
  | variable_lifetime_opt TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { data_type_t*dtype = make_class_scoped_typeref(@2, @4, $2.type, $4.text);
	if (dtype) pform_make_statement_var(@2, $5, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $2.text;
	delete[] $4.text;
	$$ = nullptr;
      }
  | TYPE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { data_type_t*dtype = make_class_scoped_typeref(@1, @3, $1.type, $3.text);
	if (dtype) pform_make_statement_var(@1, $4, dtype, nullptr, false);
	delete[] $1.text;
	delete[] $3.text;
	$$ = nullptr;
      }
  | variable_lifetime_opt IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@2, $2);
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@2, type);
	      pform_make_statement_var(@2, $3, dtype, nullptr, false);
	} else {
	      yyerror(@2, "error: %s doesn't name a type.", $2);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $2;
	$$ = nullptr;
      }
  | IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier(@1, $1);
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@1, type);
	      pform_make_statement_var(@1, $2, dtype, nullptr, false);
	} else {
	      yyerror(@1, "error: %s doesn't name a type.", $1);
	}
	delete[] $1;
	$$ = nullptr;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { yyerror(@1, "error: malformed declaration statement.");
	delete[] $1;
	delete[] $3;
	$$ = nullptr;
      }
  | variable_lifetime_opt IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@4, $4.type);
	pform_make_statement_var(@4, $5, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $2;
	delete[] $4.text;
	$$ = nullptr;
      }
  | IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@3, $3.type);
	pform_make_statement_var(@3, $4, dtype, nullptr, false);
	delete[] $1;
	delete[] $3.text;
	$$ = nullptr;
      }
  | package_scope IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($1, $2);
	if (!type) {
	      // Package-scoped class handles can be referenced before class bodies.
	      pform_forward_typedef(@2, lex_strings.make($2), typedef_t::CLASS);
	      type = pform_test_type_identifier(@2, $2);
	}
	lex_in_package_scope(0);
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@2, type, $1);
	      pform_make_statement_var(@2, $3, dtype, nullptr, false);
	}
	delete[] $2;
	$$ = nullptr;
      }
  | package_scope TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { lex_in_package_scope(0);
	typeref_t*dtype = pform_make_type_reference(@2, $2.type, $1);
	pform_make_statement_var(@2, $3, dtype, nullptr, false);
	delete[] $2.text;
	$$ = nullptr;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($1, $3);
	if (!type) {
	      pform_forward_typedef(@3, lex_strings.make($3), typedef_t::CLASS);
	      type = pform_test_type_identifier(@3, $3);
	}
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@3, type, $1);
	      pform_make_statement_var(@3, $4, dtype, nullptr, false);
	}
	delete[] $3;
	$$ = nullptr;
      }
    /* `automatic pkg::cls x;' in a block (IEEE 1800-2017/2023 6.21). The
       member token is read before package scope is entered, so a class not
       otherwise visible arrives as IDENTIFIER, as in the rule above. */
  | variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($2, $4);
	if (!type) {
	      pform_forward_typedef(@4, lex_strings.make($4), typedef_t::CLASS);
	      type = pform_test_type_identifier(@4, $4);
	}
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@4, type, $2);
	      pform_make_statement_var(@4, $5, dtype, nullptr, false);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $4;
	$$ = nullptr;
      }
  | variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@4, $4.type, $2);
	pform_make_statement_var(@4, $5, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $4.text;
	$$ = nullptr;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@3, $3.type, $1);
	pform_make_statement_var(@3, $4, dtype, nullptr, false);
	delete[] $3.text;
	$$ = nullptr;
      }
  | variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($2, $4);
	if (!type) {
	      pform_forward_typedef(@4, lex_strings.make($4), typedef_t::CLASS);
	      type = pform_test_type_identifier(@4, $4);
	}
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@4, type, $2, $5);
	      pform_make_statement_var(@4, $6, dtype, nullptr, false);
	}
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $4;
	$$ = nullptr;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typedef_t*type = pform_test_type_identifier($1, $3);
	if (!type) {
	      pform_forward_typedef(@3, lex_strings.make($3), typedef_t::CLASS);
	      type = pform_test_type_identifier(@3, $3);
	}
	if (type) {
	      typeref_t*dtype = pform_make_type_reference(@3, type, $1, $4);
	      pform_make_statement_var(@3, $5, dtype, nullptr, false);
	}
	delete[] $3;
	$$ = nullptr;
      }
  | variable_lifetime_opt PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@4, $4.type, $2, $5);
	pform_make_statement_var(@4, $6, dtype, nullptr, false);
	var_lifetime = LexicalScope::INHERITED; pform_set_var_lifetime(static_cast<ivl_lifetime_t>(var_lifetime));
	delete[] $4.text;
	$$ = nullptr;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER type_parameter_value list_of_variable_decl_assignments ';'
      { typeref_t*dtype = pform_make_type_reference(@3, $3.type, $1, $4);
	pform_make_statement_var(@3, $5, dtype, nullptr, false);
	delete[] $3.text;
	$$ = nullptr;
      }

  /* pkg::var = expr; â€” package-scoped variable assignment.
     IEEE 1800-2012: package members are l-values in procedural contexts.
     Disambiguated from type declarations by '=' lookahead (type decls start
     with another IDENTIFIER as the variable name, not '='). */
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER '=' expression ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3)));
	PEIdent*lv = new PEIdent($1, hident, @1.lexical_pos);
	FILE_NAME(lv, @1);
	delete[] $3;
	PAssign*tmp = new PAssign(lv, $5);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES IDENTIFIER '=' class_new ';'
      { pform_name_t hident;
        hident.push_back(name_component_t(lex_strings.make($3)));
        PEIdent*lv = new PEIdent($1, hident, @1.lexical_pos);
        FILE_NAME(lv, @1);
        delete[] $3;
        PAssign*tmp = new PAssign(lv, $5);
        FILE_NAME(tmp, @1);
        $$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER '=' class_new ';'
      { pform_name_t hident;
        hident.push_back(name_component_t(lex_strings.make($3.text)));
        PEIdent*lv = new PEIdent($1, hident, @1.lexical_pos);
        FILE_NAME(lv, @1);
        delete[] $3.text;
        PAssign*tmp = new PAssign(lv, $5);
        FILE_NAME(tmp, @1);
        $$ = tmp;
      }
  | PACKAGE_IDENTIFIER K_SCOPE_RES TYPE_IDENTIFIER '=' expression ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($3.text)));
	PEIdent*lv = new PEIdent($1, hident, @1.lexical_pos);
	FILE_NAME(lv, @1);
	delete[] $3.text;
	PAssign*tmp = new PAssign(lv, $5);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | package_scoped_lvalue '=' expression ';'
      { PAssign*tmp = new PAssign($1, $3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  | type_declaration
      { $$ = nullptr; }

  /* begin-end blocks come in a variety of forms, including named and
     anonymous. The named blocks can also carry their own reg
     variables, which are placed in the scope created by the block
     name. These are handled by pushing the scope name, then matching
     the declarations. The scope is popped at the end of the block. */

  /* In SystemVerilog an unnamed block can contain variable declarations. */
  | begin_scope_start
	    block_item_decls_opt
	      {
		if (!$1->label && $2) pform_block_decls_requires_sv();
		if (!$1->label && $2) $1->block->vpi_block_frame();
	      }
	    statement_or_null_list_opt K_end label_opt
	      { PBlock*tmp;
		/* Inline SV-style var decls in statements also need the SV check. */
		if (!$1->label && !$2 && !pform_block_scope_is_empty())
		      pform_block_decls_requires_sv();
		bool scope_empty = !$1->label && !$2 && pform_block_scope_is_empty();
		if (!$1->label && !$2 && !pform_block_scope_is_empty())
		      $1->block->vpi_block_frame();
		tmp = pform_finish_procedural_block($1);
		if (scope_empty) {
		      delete tmp;
		      tmp = new PBlock(PBlock::BL_SEQ);
		      FILE_NAME(tmp, @1);
		}
	if ($4) tmp->set_statement(*$4);
	delete $4;
	check_end_label(@6, "block", $1->label, $6);
	pform_destroy_procedural_block($1);
	$1 = nullptr;
	$$ = coverage_source_statement(tmp, true);
      }

  /* fork-join blocks are very similar to begin-end blocks. In fact,
     from the parser's perspective there is no real difference. All we
     need to do is remember that this is a parallel block so that the
     code generator can do the right thing. */

  /* In SystemVerilog an unnamed block can contain variable declarations. */
  | fork_scope_start
	    block_item_decls_opt
	      {
		if (!$1->label && $2) {
		      pform_requires_sv(@2, "Variable declaration in unnamed block");
		      $1->block->vpi_fork_frame();
		}
	      }
	    parallel_statement_or_null_list_opt join_keyword label_opt
	      { PBlock*tmp;
		/* Inline SV-style var decls in statements also need the SV check. */
		if (!$1->label && !$2 && !pform_block_scope_is_empty()) {
		      pform_block_decls_requires_sv();
		      $1->block->vpi_fork_frame();
		}
		/* An unnamed fork with no declarations of its own needs no
		   scope: keeping the synthesized $unm_blk scope makes the
		   backend allocate a spurious per-block activation frame that
		   breaks resolution of the enclosing (automatic) task's
		   locals when it runs concurrently, and it hides join_any/
		   join_none children from a `disable` of the enclosing named
		   block (children fork into $unm_blk, so %disable of the
		   parent scope never reaches them -- ivtest fork_join_dis).
		   Upstream never creates this scope, so drop it, as the
		   begin/end path does. The one exception is a join_any/
		   join_none fork lexically inside a TASK or FUNCTION: in a
		   function the scope distinguishes a deferred task call in
		   the forked process from an illegal direct task call (UVM
		   uvm_objection::m_init_objections relies on this), and in
		   a task the runtime treats a %fork child targeting a task
		   scope as a compiled task call that shares the caller's
		   logical process, which would alias process::self() in the
		   forked process with the caller (breaks the UVM sequencer
		   handshake). So inside a routine the scope is kept even
		   when empty. */
		bool scope_empty = !$1->label && !$2 && pform_block_scope_is_empty()
		      && ($5 == PBlock::BL_PAR || !pform_scope_in_routine());
		tmp = pform_finish_procedural_block($1);
		if (scope_empty) {
		      delete tmp;
		      tmp = new PBlock(PBlock::BL_PAR);
		      FILE_NAME(tmp, @1);
		}
		tmp->set_join_type($5);
	if ($4) tmp->set_statement(*$4);
	delete $4;
	check_end_label(@6, "fork", $1->label, $6);
	pform_destroy_procedural_block($1);
	$1 = nullptr;
	$$ = coverage_source_statement(tmp, true);
      }

  | K_disable hierarchy_identifier ';'
      { PDisable*tmp = new PDisable(*$2);
	FILE_NAME(tmp, @1);
	delete $2;
	$$ = tmp;
      }
  | K_disable K_fork ';'
      { pform_name_t tmp_name;
	PDisable*tmp = new PDisable(tmp_name);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_TRIGGER hierarchy_identifier ';'
      { PTrigger*tmp = pform_new_trigger(@2, 0, *$2, @2.lexical_pos);
	delete $2;
	$$ = tmp;
      }
  | K_TRIGGER package_scope hierarchy_identifier ';'
      { lex_in_package_scope(0);
	PTrigger*tmp = pform_new_trigger(@3, $2, *$3, @3.lexical_pos);
	delete $3;
	$$ = tmp;
      }
    /* FIXME: Does this need support for package resolution like above? */
  | K_NB_TRIGGER hierarchy_identifier ';'
      { PNBTrigger*tmp = pform_new_nb_trigger(@2, 0, *$2, @2.lexical_pos);
	delete $2;
	$$ = tmp;
      }
  | K_NB_TRIGGER delay1 hierarchy_identifier ';'
      { PNBTrigger*tmp = pform_new_nb_trigger(@3, $2, *$3, @3.lexical_pos);
	delete $3;
	$$ = tmp;
      }
  | K_NB_TRIGGER event_control hierarchy_identifier ';'
      { PNBTrigger*tmp = pform_new_nb_trigger(@3, 0, *$3, @3.lexical_pos);
	delete $3;
	if ($2) {
	      $2->set_statement(tmp);
	      $2->set_source_event_control();
	      $$ = $2;
	} else {
	      delete tmp;
	      $$ = 0;
	}
      }
  | K_NB_TRIGGER K_repeat '(' expression ')' event_control hierarchy_identifier ';'
      { PNBTrigger*tmp = pform_new_nb_trigger(@7, 0, *$7, @7.lexical_pos);
	delete $7;
	if ($6) {
	      $6->set_statement(nullptr);
	      $6->set_source_event_control();
	      PRepeat*rep = new PRepeat($4, $6);
	      FILE_NAME(rep, @1);
	      PBlock*blk = new PBlock(PBlock::BL_SEQ);
	      FILE_NAME(blk, @1);
	      std::vector<Statement*> body;
	      body.push_back(rep);
	      body.push_back(tmp);
	      blk->set_statement(body);
	      $$ = blk;
	} else {
	      delete $4;
	      delete tmp;
	      $$ = 0;
	}
      }

  | procedural_assertion_statement
      { $$ = $1; }

  | loop_statement
      { $$ = coverage_source_statement($1, true); }

  | jump_statement
      { $$ = $1; }

  | unique_priority K_case '(' expression ')' case_items K_endcase
      { PCase*tmp = new PCase($1, NetCase::EQ, $4, $6);
	FILE_NAME(tmp, @2);
	$$ = coverage_source_statement(tmp, true);
      }
  /* SV: `case (x) inside ...` (IEEE 1800-2017 12.5.4) â€” lower to
     membership tests so range items match their whole interval, not
     just the lower bound (see pform_make_case_inside). */
  | unique_priority K_case '(' expression ')' K_inside case_inside_items K_endcase
      { $$ = coverage_source_statement(pform_make_case_inside(@2, $1, $4, $7), true); }
  /* Pattern case items introduce implicit item-local scopes. Keep the
     controlling expression on a stack while those items parse so nested
     pattern cases remain independent. */
  | unique_priority K_case '(' expression ')' K_matches
      <case_match_subject>{ current_case_match_subjects.push($4); $$ = $4; }
    case_matches_items K_endcase
      { pform_requires_sv(@6, "case-matches pattern matching");
	pform_pop_case_match_subject($7);
	PCaseMatches*tmp = new PCaseMatches($1, $4, $8, NetCase::EQ);
	FILE_NAME(tmp, @2);
	$$ = coverage_source_statement(tmp, true);
      }
  | unique_priority K_casex '(' expression ')' case_items K_endcase
      { PCase*tmp = new PCase($1, NetCase::EQX, $4, $6);
	FILE_NAME(tmp, @2);
	$$ = coverage_source_statement(tmp, true);
      }
  | unique_priority K_casez '(' expression ')' case_items K_endcase
      { PCase*tmp = new PCase($1, NetCase::EQZ, $4, $6);
	FILE_NAME(tmp, @1);
	$$ = coverage_source_statement(tmp, true);
      }
  | unique_priority K_casex '(' expression ')' K_matches
      <case_match_subject>{ current_case_match_subjects.push($4); $$ = $4; }
    case_matches_items K_endcase
      { pform_requires_sv(@6, "casex-matches pattern matching");
	pform_pop_case_match_subject($7);
	PCaseMatches*tmp = new PCaseMatches($1, $4, $8, NetCase::EQX);
	FILE_NAME(tmp, @2);
	$$ = coverage_source_statement(tmp, true);
      }
  | unique_priority K_casez '(' expression ')' K_matches
      <case_match_subject>{ current_case_match_subjects.push($4); $$ = $4; }
    case_matches_items K_endcase
      { pform_requires_sv(@6, "casez-matches pattern matching");
	pform_pop_case_match_subject($7);
	PCaseMatches*tmp = new PCaseMatches($1, $4, $8, NetCase::EQZ);
	FILE_NAME(tmp, @2);
	$$ = coverage_source_statement(tmp, true);
      }
  | unique_priority K_case '(' expression ')' error K_endcase
      { yyerrok; }
  | unique_priority K_casex '(' expression ')' error K_endcase
      { yyerrok; }
  | unique_priority K_casez '(' expression ')' error K_endcase
      { yyerrok; }

  /* randcase (IEEE 1800-2017 18.16): weighted random branch select.
     Elaboration lowers it to a $urandom_range draw over the summed
     weights with cumulative-threshold branch selection. */
  | K_randcase case_items K_endcase
      { PRandCase*tmp = new PRandCase($2);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | K_randcase error K_endcase
      { yyerrok;
	PBlock*tmp = new PBlock(PBlock::BL_SEQ);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* M3B-2: randsequence (IEEE 1800-2017 18.17). Expanded to procedural
     code (weighted PRandCase over alternatives + sequential blocks). */
  | K_randsequence '(' ')' rs_production_list K_endsequence
      { $$ = pform_make_randsequence(@1, perm_string(), $4); }
  | K_randsequence '(' IDENTIFIER ')' rs_production_list K_endsequence
      { $$ = pform_make_randsequence(@1, lex_strings.make($3), $5);
	delete[] $3; }
  | K_randsequence '(' error ')' rs_production_list K_endsequence
      { yyerrok;
	$$ = pform_make_randsequence(@1, perm_string(), $5); }

  | K_if '(' expression ')' statement_or_null %prec less_than_K_else
      { PCondit*tmp = new PCondit($3, $5, 0);
	tmp->parsed_if_statement();
	FILE_NAME(tmp, @1);
	$$ = coverage_source_statement(tmp, true);
      }
  | pattern_if_prefix %prec less_than_K_else
      { $$ = $1; }
  | tand_if_prefix %prec less_than_K_else
      { $$ = $1; }
  | tand_if_prefix K_else statement_or_null
      { pform_tand_if_set_else(@1, $1, $3); $$ = $1; }
  | pattern_if_prefix K_else statement_or_null
      { PCondit*tmp = dynamic_cast<PCondit*>($1);
	assert(tmp);
	tmp->set_else_clause($3);
	$$ = tmp;
      }
  | K_if '(' expression ')' statement_or_null K_else statement_or_null
      { PCondit*tmp = new PCondit($3, $5, $7);
	tmp->parsed_if_statement();
	FILE_NAME(tmp, @1);
	$$ = coverage_source_statement(tmp, true);
      }
  | if_qualifier K_if '(' expression ')' statement_or_null %prec less_than_K_else
      { pform_requires_sv(@1, "qualified if statement");
	$$ = pform_make_quality_if(@1, $1, $4, $6, nullptr);
      }
  | if_qualifier K_if '(' expression ')' statement_or_null K_else statement_or_null
      { pform_requires_sv(@1, "qualified if statement");
	$$ = pform_make_quality_if(@1, $1, $4, $6, $8);
      }
  | if_qualifier pattern_if_prefix %prec less_than_K_else
      { pform_requires_sv(@1, "qualified pattern-matching conditional");
	PCondit*prefix = dynamic_cast<PCondit*>($2);
	assert(prefix);
	PExpr*condition = prefix->release_cond_expr();
	Statement*if_true = prefix->release_if_clause();
	delete prefix;
	$$ = pform_make_quality_if(@2, $1, condition, if_true, nullptr);
      }
  | if_qualifier pattern_if_prefix K_else statement_or_null
      { pform_requires_sv(@1, "qualified pattern-matching conditional");
	PCondit*prefix = dynamic_cast<PCondit*>($2);
	assert(prefix);
	PExpr*condition = prefix->release_cond_expr();
	Statement*if_true = prefix->release_if_clause();
	delete prefix;
	$$ = pform_make_quality_if(@2, $1, condition, if_true, $4);
      }
  | K_if '(' error ')' statement_or_null %prec less_than_K_else
      { yyerror(@1, "error: Malformed conditional expression.");
	$$ = $5;
      }
  | K_if '(' error ')' statement_or_null K_else statement_or_null
      { yyerror(@1, "error: Malformed conditional expression.");
	$$ = $5;
      }
  /* SystemVerilog adds the compressed_statement */

  | compressed_statement ';'
      { $$ = $1; }

  /* increment/decrement expressions can also be statements. When used
     as statements, we can rewrite a++ as a += 1, and so on. */

  | inc_or_dec_expression ';'
      { $$ = pform_compressed_assign_from_inc_dec(@1, $1); }

  /* */

  | delay1 statement_or_null
      { PExpr*del = $1->front();
	assert($1->size() == 1);
	delete $1;
	if (checker_initial_context) {
	      yyerror(@1, "error: delay control is not allowed in a checker initial procedure.");
	}
	PDelayStatement*tmp = new PDelayStatement(del, $2);
	FILE_NAME(tmp, @1);
	$$ = coverage_source_statement(tmp, true);
      }

  /* IEEE 1800-2017 14.11 procedural cycle delay: `## cycle_delay_value
     [statement]` waits that many default-clocking events. A.6.11:
     cycle_delay ::= ## integral_number | ## identifier | ## ( expression ) */

  | K_CYCLE_DELAY delay_value_simple statement_or_null
      { PCycleDelay*tmp = new PCycleDelay($2, $3);
	FILE_NAME(tmp, @1);
	$$ = coverage_source_statement(tmp, true);
      }
  | K_CYCLE_DELAY '(' expression ')' statement_or_null
      { PCycleDelay*tmp = new PCycleDelay($3, $5, true);
	FILE_NAME(tmp, @1);
	$$ = coverage_source_statement(tmp, true);
      }

  | event_control statement_or_null
      { PEventStatement*tmp = $1;
	if (tmp == 0) {
	      yyerror(@1, "error: Invalid event control.");
	      $$ = 0;
	} else {
	      tmp->set_statement($2);
	      tmp->set_source_event_control();
	      Statement*sequence_stmt =
		pform_sva_sequence_event(@1, tmp);
	      bool is_sequence_event = sequence_stmt != tmp;
	      /* M9-10: a concurrent assertion inside this statement with
		 no clock of its own inherits this event (16.14.6). */
	      if (!is_sequence_event) pform_sva_infer_procedural_clock(tmp);
	      $$ = coverage_source_statement(sequence_stmt, !is_sequence_event);
	}
      }
  | '@' '*' statement_or_null
      { PEventStatement*tmp = new PEventStatement;
	FILE_NAME(tmp, @1);
	tmp->set_statement($3);
	tmp->set_source_event_control();
	$$ = coverage_source_statement(tmp, true);
      }
  | '@' '(' '*' ')' statement_or_null
      { PEventStatement*tmp = new PEventStatement;
	FILE_NAME(tmp, @1);
	tmp->set_statement($5);
	$$ = coverage_source_statement(tmp, true);
      }

  /* Various assignment statements */

  | TYPE_IDENTIFIER K_SCOPE_RES IDENTIFIER K_SCOPE_RES IDENTIFIER
    '.' IDENTIFIER '=' expression ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1.text)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	hident.push_back(name_component_t(lex_strings.make($5)));
	hident.push_back(name_component_t(lex_strings.make($7)));
	PEIdent*lhs = pform_new_ident(@1, hident);
	FILE_NAME(lhs, @1);
	lhs->set_scoped_type_prefix();
	delete[]$1.text;
	delete[]$3;
	delete[]$5;
	delete[]$7;
	PAssign*tmp = new PAssign(lhs, $9);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* `Class#(...)::property' is already a complete expression primary, so
     routing it through lpvalue introduces an expression/lvalue ambiguity on
     <=.  Consume the shared identifier directly in assignment statement
     position and pass the same PEIdent to ordinary l-value elaboration. */
  | parameterized_scoped_identifier '=' expression ';'
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier K_LE expression ';'
      { PAssignNB*tmp = new PAssignNB($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  | lpvalue '=' expression ';'
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* Streaming-concatenation l-value assignment (IEEE 1800-2017
     11.4.14.4).  Rewrite `{op N {lvals}} = rhs` at parse time into
     `{lvals} = {op N {rhs}}` (lval-context streaming node) so the
     rest of the elaborate path sees a normal assignment; unpack width
     rules are enforced at elaboration.  Three slice variants, each in
     blocking and nonblocking form. */
  | '{' stream_operator '{' stream_expression_list '}' '}' '=' expression ';'
      { pform_requires_sv(@2, "Streaming concatenation l-value");
	$$ = pform_stream_lval_assign(@1, ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT, 0, 0, $4, $8, false);
      }
  | '{' stream_operator simple_type_or_string '{' stream_expression_list '}' '}' '=' expression ';'
      { pform_requires_sv(@2, "Streaming concatenation l-value");
	$$ = pform_stream_lval_assign(@1, ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT, 0, $3, $5, $9, false);
      }
  | '{' stream_operator expression '{' stream_expression_list '}' '}' '=' expression ';'
      { pform_requires_sv(@2, "Streaming concatenation l-value");
	$$ = pform_stream_lval_assign(@1, ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT, $3, 0, $5, $9, false);
      }
  | '{' stream_operator '{' stream_expression_list '}' '}' K_LE expression ';'
      { pform_requires_sv(@2, "Streaming concatenation l-value");
	$$ = pform_stream_lval_assign(@1, ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT, 0, 0, $4, $8, true);
      }
  | '{' stream_operator simple_type_or_string '{' stream_expression_list '}' '}' K_LE expression ';'
      { pform_requires_sv(@2, "Streaming concatenation l-value");
	$$ = pform_stream_lval_assign(@1, ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT, 0, $3, $5, $9, true);
      }
  | '{' stream_operator expression '{' stream_expression_list '}' '}' K_LE expression ';'
      { pform_requires_sv(@2, "Streaming concatenation l-value");
	$$ = pform_stream_lval_assign(@1, ($2 == K_LS) ? PEStreaming::DIR_LSHIFT : PEStreaming::DIR_RSHIFT, $3, 0, $5, $9, true);
      }

  | error '=' expression ';'
      { yyerror(@2, "Syntax in assignment statement l-value.");
	yyerrok;
	$$ = new PNoop;
      }
  | lpvalue K_LE expression ';'
      { PAssignNB*tmp = new PAssignNB($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  /* Concatenation on the left of a non-blocking assignment: {a,b} <= expr;
     This explicit rule lets SHIFT win over the reduce-reduce conflict between
     lpvalueâ†’{...} and expressionâ†’{...} (comparison) when followed by <=. */
  | '{' expression_list_proper '}' K_LE expression ';'
      { PEConcat*lhs = new PEConcat(*$2);
	FILE_NAME(lhs, @1);
	delete $2;
	PAssignNB*tmp = new PAssignNB(lhs, $5);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  /* The delayed/event-controlled intra-assignment forms need the same
     dedicated concat-lvalue treatment -- only the plain form above had
     it, so `{a,b} <= @e v;` died as a syntax error (ivtest
     nb_ec_concat). */
  | '{' expression_list_proper '}' K_LE delay1 expression ';'
      { PEConcat*lhs = new PEConcat(*$2);
	FILE_NAME(lhs, @1);
	delete $2;
	PExpr*del = $5->front(); $5->pop_front();
	assert($5->empty());
	PAssignNB*tmp = new PAssignNB(lhs, del, $6);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | '{' expression_list_proper '}' K_LE event_control expression ';'
      { PEConcat*lhs = new PEConcat(*$2);
	FILE_NAME(lhs, @1);
	delete $2;
	PAssignNB*tmp = new PAssignNB(lhs, 0, $5, $6);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | error K_LE expression ';'
      { yyerror(@2, "Syntax in assignment statement l-value.");
	yyerrok;
	$$ = new PNoop;
      }
  | lpvalue '=' delay1 expression ';'
      { PExpr*del = $3->front(); $3->pop_front();
	assert($3->empty());
	PAssign*tmp = new PAssign($1,del,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '=' delay1 expression ';'
      { PExpr*del = $3->front(); $3->pop_front();
	assert($3->empty());
	PAssign*tmp = new PAssign($1,del,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | lpvalue K_LE delay1 expression ';'
      { PExpr*del = $3->front(); $3->pop_front();
	assert($3->empty());
	PAssignNB*tmp = new PAssignNB($1,del,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier K_LE delay1 expression ';'
      { PExpr*del = $3->front(); $3->pop_front();
	assert($3->empty());
	PAssignNB*tmp = new PAssignNB($1,del,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | lpvalue '=' event_control expression ';'
      { PAssign*tmp = new PAssign($1,0,$3,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '=' event_control expression ';'
      { PAssign*tmp = new PAssign($1,0,$3,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | lpvalue '=' K_repeat '(' expression ')' event_control expression ';'
      { PAssign*tmp = new PAssign($1,$5,$7,$8);
	FILE_NAME(tmp,@1);
	FILE_NAME(&tmp->repeat_location(), @3);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '=' K_repeat '(' expression ')' event_control expression ';'
      { PAssign*tmp = new PAssign($1,$5,$7,$8);
	FILE_NAME(tmp,@1);
	FILE_NAME(&tmp->repeat_location(), @3);
	$$ = tmp;
      }
  | lpvalue K_LE event_control expression ';'
      { PAssignNB*tmp = new PAssignNB($1,0,$3,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier K_LE event_control expression ';'
      { PAssignNB*tmp = new PAssignNB($1,0,$3,$4);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | lpvalue K_LE K_repeat '(' expression ')' event_control expression ';'
      { PAssignNB*tmp = new PAssignNB($1,$5,$7,$8);
	FILE_NAME(tmp, @1);
	FILE_NAME(&tmp->repeat_location(), @3);
	$$ = tmp;
      }
  | parameterized_scoped_identifier K_LE K_repeat '(' expression ')' event_control expression ';'
      { PAssignNB*tmp = new PAssignNB($1,$5,$7,$8);
	FILE_NAME(tmp, @1);
	FILE_NAME(&tmp->repeat_location(), @3);
	$$ = tmp;
      }

  /* IEEE 1800-2017 14.16: cycle-delayed clocking drive
     `cb.out <= ##N v`. Lower to the intra-assignment repeat-event
     form `lval <= repeat (N) @(<clocking block of lval>) v`: the
     value is captured now and the drive lands at the Nth clocking
     event. The @(cb) wait resolves through the same machinery as a
     source-level @(cb), including the sampler-trigger redirect, so
     the landing is ordered after that event's input sampling. Only
     the clockvar-prefix form is supported: the scalar
     `x <= ##N v` (default clocking) is still a sorry. */
  | lpvalue K_LE K_CYCLE_DELAY delay_value_simple expression ';'
      { $$ = pform_make_clocking_drive(@3, $1, $4, $5);
      }
  | lpvalue K_LE K_CYCLE_DELAY '(' expression ')' expression ';'
      { $$ = pform_make_clocking_drive(@3, $1, $5, $7);
      }

  /* The IEEE1800 standard defines dynamic_array_new assignment as a
     different rule from regular assignment. That implies that the
     dynamic_array_new is not an expression in general, which makes
     some sense. Elaboration should make sure the lpvalue is an array name. */

  | lpvalue '=' dynamic_array_new ';'
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '=' dynamic_array_new ';'
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  /* The class new and dynamic array new expressions are special, so
     sit in rules of their own. */

  | lpvalue '=' class_new ';'
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier '=' class_new ';'
      { PAssign*tmp = new PAssign($1,$3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }

  | K_wait '(' expression ')' statement_or_null
      { PEventStatement*tmp;
	PEEvent*etmp = new PEEvent(PEEvent::POSITIVE, $3);
	tmp = new PEventStatement(etmp);
	FILE_NAME(tmp,@1);
	tmp->set_statement($5);
	$$ = coverage_source_statement(tmp, true);
      }
  | K_wait_order '(' wait_order_event_list ')' statement_or_null
    K_else statement_or_null
      { PEventStatement*tmp = new PEventStatement(*$3);
	FILE_NAME(tmp,@1);
	tmp->set_statement($5);
	tmp->set_wait_order_else($7);
	if (generation_flag < GN_VER2023 && dynamic_cast<PNoop*>($7))
	      yyerror(@6, "error: empty wait_order else action requires IEEE 1800-2023.");
	pform_requires_sv(@1, "wait_order statement");
	delete $3;
	$$ = coverage_source_statement(tmp, true);
      }
  | K_wait_order '(' wait_order_event_list ')' statement_or_null
    %prec less_than_K_else
      { PEventStatement*tmp = new PEventStatement(*$3);
	FILE_NAME(tmp,@1);
	tmp->set_statement($5);
	tmp->set_wait_order();
	pform_requires_sv(@1, "wait_order statement");
	delete $3;
	$$ = coverage_source_statement(tmp, true);
      }
  | K_wait K_fork ';'
      { PEventStatement*tmp = new PEventStatement((PEEvent*)0);
	FILE_NAME(tmp,@1);
	$$ = coverage_source_statement(tmp, true);
      }
  | K_void '\'' '(' subroutine_call ')' ';'
      { $4->void_cast();
	$$ = $4;
      }
  | hierarchy_identifier attribute_instance_list argument_list_parens ';'
      { /* Identifier-named hierarchy methods with attributes and explicit
	   iterator parentheses otherwise reduce through the expression call
	   rule before statement context can discard their result. */
	PCallTask*tmp = pform_make_call_task(@1, *$1, *$3);
	delete $1;
	pform_discard_call_attributes($2);
	delete $3;
	$$ = tmp;
      }
  | hierarchy_identifier attribute_instance_list argument_list_parens
    K_with '(' expression ')' ';'
      { pform_requires_sv(@4, "Method with-clause");
	PCallTask*tmp = pform_make_call_task(@1, *$1, *$3);
	if (peek_tail_name(*$1) == "randomize") {
	      yyerror(@4, "error: randomize with-clause identifier list requires a constraint block.");
	      delete $6;
	} else if ($6) {
	      std::vector<PExpr*> wc;
	      wc.push_back($6);
	      tmp->set_with_constraints(std::move(wc));
	}
	delete $1;
	pform_discard_call_attributes($2);
	delete $3;
	$$ = tmp;
      }
  | hierarchy_identifier attribute_instance_list argument_list_parens K_with
    '(' ')' inline_constraint_block ';'
      { pform_requires_sv(@4, "Randomize with empty identifier list");
	PCallTask*ct = pform_make_call_task(@1, *$1, *$3);
	ct->set_randomize_with_identifiers(std::vector<perm_string>());
	if (peek_tail_name(*$1) != "randomize") {
	      yyerror(@4, "error: Empty identifier list can only be applied to randomize method.");
	} else if ($7) {
	      std::vector<PExpr*> wc($7->begin(), $7->end());
	      ct->set_with_constraints(std::move(wc));
	      delete $7;
	      $7 = nullptr;
	}
	if ($7) {
	      while (!$7->empty()) { delete $7->front(); $7->pop_front(); }
	      delete $7;
	}
	ct->void_cast();
	delete $1;
	pform_discard_call_attributes($2);
	delete $3;
	$$ = ct;
      }
  | K_void '\'' '(' hierarchy_identifier argument_list_parens
    '.' IDENTIFIER argument_list_parens K_with
    '(' expression randomize_with_identifier_tail ')'
    randomize_constraint_block_opt ')' ';'
      { PECallFunction*rcv = pform_make_call_function(@4, *$4, *$5, 0);
	PCallTask*ct = new PCallTask(rcv, lex_strings.make($7), *$8);
	FILE_NAME(ct, @6);
	if ($14) {
	      if (strcmp($7, "randomize") != 0)
		    yyerror(@9, "error: Identifier-scoped constraint block can only be applied to randomize method.");
	      std::vector<perm_string> names($12->begin(), $12->end());
	      const PEIdent*first = dynamic_cast<const PEIdent*>($11);
	      if (!first || first->path().package
		  || first->has_scoped_type_prefix()
		  || first->path().size() != 1
		  || first->path().name.front().local_scope
		  || !first->path().name.front().index.empty()) {
		    yyerror(@11, "error: randomize with-clause identifier list requires simple identifiers.");
	      } else {
		    names.insert(names.begin(), first->path().name.front().name);
		    ct->set_randomize_with_identifiers(std::move(names));
	      }
	      std::vector<PExpr*> wc($14->begin(), $14->end());
	      ct->set_with_constraints(std::move(wc));
	      delete $14;
	      delete $11;
	} else if (strcmp($7, "randomize") == 0) {
	      yyerror(@9, "error: randomize with-clause identifier list requires a constraint block.");
	      delete $11;
	} else if (!$12->empty()) {
	      yyerror(@12, "error: Multiple identifiers after `with' require a randomize constraint block.");
	      delete $11;
	} else {
	      std::vector<PExpr*> wc;
	      wc.push_back($11);
	      ct->set_with_constraints(std::move(wc));
	}
	ct->void_cast();
	delete $4;
	delete $5;
	delete[]$7;
	delete $8;
	delete $12;
	$$ = ct;
      }
  | K_void '\'' '(' hierarchy_identifier argument_list_parens
    '.' IDENTIFIER argument_list_parens K_with
    '(' ')' inline_constraint_block ')' ';'
      { PECallFunction*rcv = pform_make_call_function(@4, *$4, *$5, 0);
	PCallTask*ct = new PCallTask(rcv, lex_strings.make($7), *$8);
	FILE_NAME(ct, @6);
	if (strcmp($7, "randomize") != 0)
	      yyerror(@9, "error: Empty identifier list can only be applied to randomize method.");
	ct->set_randomize_with_identifiers(std::vector<perm_string>());
	if ($12) {
	      std::vector<PExpr*> wc($12->begin(), $12->end());
	      ct->set_with_constraints(std::move(wc));
	      delete $12;
	}
	ct->void_cast();
	delete $4;
	delete $5;
	delete[]$7;
	delete $8;
	$$ = ct;
      }
  | K_void '\'' '(' hierarchy_identifier argument_list_parens K_with inline_constraint_block ')' ';'
      { if (peek_tail_name(*$4) != "randomize") {
	      yyerror(@6, "error: Constraint block can only be applied to randomize method.");
	      $$ = new PNoop;
	} else {
	      pform_requires_sv(@6, "void'(randomize with constraint)");
	      PCallTask*ct = pform_make_call_task(@4, *$4, *$5);
	      if ($7) {
		    std::vector<PExpr*> wc($7->begin(), $7->end());
		    ct->set_with_constraints(std::move(wc));
		    delete $7;
		    $7 = nullptr;
	      }
	      ct->void_cast();
	      $4 = nullptr;
	      $5 = nullptr;
	      $$ = ct;
	}
	if ($4) delete $4;
	if ($5) delete $5;
	if ($7) {
	      while (!$7->empty()) { delete $7->front(); $7->pop_front(); }
	      delete $7;
	}
      }
  | K_void '\'' '(' hierarchy_identifier argument_list_parens K_with
    '(' expression randomize_with_identifier_tail ')'
    inline_constraint_block ')' ';'
      { PCallTask*ct = pform_make_call_task(@4, *$4, *$5);
	if (peek_tail_name(*$4) != "randomize") {
	      yyerror(@6, "error: Identifier-scoped constraint block can only be applied to randomize method.");
	}
	std::vector<perm_string> names($9->begin(), $9->end());
	const PEIdent*first = dynamic_cast<const PEIdent*>($8);
	if (!first || first->path().package
	    || first->has_scoped_type_prefix()
	    || first->path().size() != 1
	    || first->path().name.front().local_scope
	    || !first->path().name.front().index.empty()) {
	      yyerror(@8, "error: randomize with-clause identifier list requires simple identifiers.");
	} else {
	      names.insert(names.begin(), first->path().name.front().name);
	      ct->set_randomize_with_identifiers(std::move(names));
	}
	if ($11) {
	      std::vector<PExpr*> wc($11->begin(), $11->end());
	      ct->set_with_constraints(std::move(wc));
	      delete $11;
	}
	ct->void_cast();
	delete $4;
	delete $5;
	delete $8;
	delete $9;
	$$ = ct;
      }
  | K_void '\'' '(' hierarchy_identifier argument_list_parens K_with
    '(' ')' inline_constraint_block ')' ';'
      { PCallTask*ct = pform_make_call_task(@4, *$4, *$5);
	ct->set_randomize_with_identifiers(std::vector<perm_string>());
	if (peek_tail_name(*$4) != "randomize") {
	      yyerror(@6, "error: Empty identifier list can only be applied to randomize method.");
	} else if ($9) {
	      std::vector<PExpr*> wc($9->begin(), $9->end());
	      ct->set_with_constraints(std::move(wc));
	      delete $9;
	      $9 = nullptr;
	}
	if ($9) {
	      while (!$9->empty()) { delete $9->front(); $9->pop_front(); }
	      delete $9;
	}
	ct->void_cast();
	delete $4;
	delete $5;
	$$ = ct;
      }
  /* C6 (Phase 62e): void'(pkg::func(args) with {...}) form. */
  | K_void '\'' '(' IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with inline_constraint_block ')' ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PCallTask*tmp = pform_make_call_task(@1, hident, *$7);
	tmp->set_scoped_type_prefix();
	tmp->void_cast();
	delete[]$4;
	delete[]$6;
	delete $7;
	if ($9) {
	      std::vector<PExpr*> wc;
	      while (!$9->empty()) {
		    wc.push_back($9->front());
		    $9->pop_front();
	      }
	      tmp->set_with_constraints(std::move(wc));
	      delete $9;
	}
	pform_requires_sv(@8, "void'(pkg::func with-clause)");
	$$ = tmp;
      }
  | K_void '\'' '(' IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
    K_with '(' expression randomize_with_identifier_tail ')'
    inline_constraint_block ')' ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PCallTask*tmp = pform_make_call_task(@4, hident, *$7);
	tmp->set_scoped_type_prefix();
	tmp->void_cast();
	std::vector<perm_string> names($11->begin(), $11->end());
	const PEIdent*first = dynamic_cast<const PEIdent*>($10);
	if (!first || first->path().package
	    || first->has_scoped_type_prefix()
	    || first->path().size() != 1
	    || first->path().name.front().local_scope
	    || !first->path().name.front().index.empty()) {
	      yyerror(@10, "error: randomize with-clause identifier list requires simple identifiers.");
	      tmp->set_randomize_with_identifiers(
		    std::vector<perm_string>());
	} else {
	      names.insert(names.begin(), first->path().name.front().name);
	      tmp->set_randomize_with_identifiers(std::move(names));
	}
	if ($13) {
	      std::vector<PExpr*> wc($13->begin(), $13->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $13;
	}
	delete[]$4;
	delete[]$6;
	delete $7;
	delete $10;
	delete $11;
	pform_requires_sv(@8, "void'(scope randomize with lookup restriction)");
	$$ = tmp;
      }
  | K_void '\'' '(' IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens
    K_with '(' ')' inline_constraint_block ')' ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($4)));
	hident.push_back(name_component_t(lex_strings.make($6)));
	PCallTask*tmp = pform_make_call_task(@4, hident, *$7);
	tmp->set_scoped_type_prefix();
	tmp->void_cast();
	tmp->set_randomize_with_identifiers(std::vector<perm_string>());
	if ($11) {
	      std::vector<PExpr*> wc($11->begin(), $11->end());
	      tmp->set_with_constraints(std::move(wc));
	      delete $11;
	}
	delete[]$4;
	delete[]$6;
	delete $7;
	pform_requires_sv(@8, "void'(scope randomize with empty lookup restriction)");
	$$ = tmp;
      }

	| subroutine_call K_with '(' expression randomize_with_identifier_tail ')'
	  randomize_constraint_block_opt ';'
	      { /* Phase 63b/Q-methods (gap close): attach the with-
		   clause to the PCallTask so sort/rsort/unique can use
		   it as a key extractor. For randomize, the same prefix may
		   instead introduce IEEE 18.7's identifier-scoped block. */
		pform_requires_sv(@2, "Method with-clause");
		PCallTask*ct = dynamic_cast<PCallTask*>($1);
		if ($7) {
		      if (!ct || peek_tail_name(ct->path()) != "randomize") {
			    yyerror(@2, "error: Identifier-scoped constraint block can only be applied to randomize method.");
			    while (!$7->empty()) {
			          delete $7->front();
			          $7->pop_front();
			    }
		      } else {
			    std::vector<perm_string> names($5->begin(), $5->end());
			    const PEIdent*first = dynamic_cast<const PEIdent*>($4);
			    if (!first || first->path().package
				|| first->has_scoped_type_prefix()
				|| first->path().size() != 1
				|| first->path().name.front().local_scope
				|| !first->path().name.front().index.empty()) {
			          yyerror(@4, "error: randomize with-clause identifier list requires simple identifiers.");
			    } else {
			          names.insert(names.begin(), first->path().name.front().name);
			          ct->set_randomize_with_identifiers(std::move(names));
			    }
			    std::vector<PExpr*> wc($7->begin(), $7->end());
			    ct->set_with_constraints(std::move(wc));
			    ct->void_cast();
		      }
		      delete $7;
		      delete $4;
		} else if (ct && peek_tail_name(ct->path()) == "randomize") {
		      yyerror(@2, "error: randomize with-clause identifier list requires a constraint block.");
		      delete $4;
		} else if (!$5->empty()) {
		      yyerror(@5, "error: Multiple identifiers after `with' require a randomize constraint block.");
		      delete $4;
		} else if (ct) {
		      std::vector<PExpr*> wc;
		      wc.push_back($4);
		      ct->set_with_constraints(std::move(wc));
		} else {
		      delete $4;
		}
		delete $5;
		$$ = $1;
	      }
	| subroutine_call K_with '(' ')' inline_constraint_block ';'
	      { PCallTask*ct = dynamic_cast<PCallTask*>($1);
		if (!ct || peek_tail_name(ct->path()) != "randomize") {
		      yyerror(@2, "error: Empty identifier list can only be applied to randomize method.");
		      if ($5) {
			    while (!$5->empty()) {
				  delete $5->front();
				  $5->pop_front();
			    }
		      }
		} else {
		      ct->set_randomize_with_identifiers(
			    std::vector<perm_string>());
		      if ($5) {
			    std::vector<PExpr*> wc($5->begin(), $5->end());
			    ct->set_with_constraints(std::move(wc));
			    ct->void_cast();
		      }
		}
		delete $5;
		$$ = $1;
	      }
	| subroutine_call K_with inline_constraint_block ';'
	      { /* IEEE 1800-2017 18.6: randomize() is a function, but
		   its return value may be discarded in statement position.
		   Keep the constraint block on the PCallTask so elaboration
		   can reuse the expression-form Z3 path. */
		PCallTask*ct = dynamic_cast<PCallTask*>($1);
		if (!ct || peek_tail_name(ct->path()) != "randomize") {
		      yyerror(@2, "error: Constraint block can only be applied to randomize method.");
		} else {
		      pform_requires_sv(@2, "Randomize with constraint");
		      if ($3) {
			    std::vector<PExpr*> wc($3->begin(), $3->end());
			    ct->set_with_constraints(std::move(wc));
			    delete $3;
			    $3 = nullptr;
		      }
		}
		if ($3) {
		      while (!$3->empty()) { delete $3->front(); $3->pop_front(); }
		      delete $3;
		}
		$$ = $1;
	      }
	| class_hierarchy_identifier argument_list_parens K_with inline_constraint_block ';'
	      { /* Explicit `this.randomize() with {...};' cannot reduce
		   through subroutine_call because the expression-form rule
		   for the same prefix wins that parser state. */
		if (peek_tail_name(*$1) != "randomize") {
		      yyerror(@3, "error: Constraint block can only be applied to randomize method.");
		}
		pform_requires_sv(@3, "Randomize with constraint");
		PCallTask*ct = pform_make_call_task(@1, *$1, *$2);
		if ($4) {
		      std::vector<PExpr*> wc($4->begin(), $4->end());
		      ct->set_with_constraints(std::move(wc));
		      delete $4;
		}
		delete $1;
		delete $2;
		$$ = ct;
	      }
	| hierarchy_identifier K_with '(' expression ')' ';'
	      { /* No-parens method form: q.sort with (...). */
		pform_requires_sv(@2, "Method with-clause");
		std::list<named_pexpr_t> pt;
	PCallTask*tmp = pform_make_call_task(@1, *$1, pt);
	std::vector<PExpr*> wc;
	wc.push_back($4);
	tmp->set_with_constraints(std::move(wc));
	delete $1;
	$$ = tmp;
      }

  | subroutine_call ';'
      { $$ = $1;
      }
  | package_scoped_lvalue K_SCOPE_RES identifier_name argument_list_parens ';'
      { /* In statement position the common pkg::class::nested prefix first
	   reduces through package_scoped_lvalue.  Continue that established
	   path for UVM's pkg::item::type_id::set_type_override(...) form
	   instead of duplicating the raw package prefix in subroutine_call. */
	PEIdent*prefix = dynamic_cast<PEIdent*>($1);
	assert(prefix);
	pform_scoped_name_t scoped = prefix->path();
	pform_name_t hident = scoped.name;
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*tmp = new PCallTask(scoped.package, hident, *$4);
	tmp->set_scoped_type_prefix();
	tmp->set_leading_type_args(prefix->take_leading_type_args());
	FILE_NAME(tmp, @1);
	delete[]$3;
	delete $4;
	delete prefix;
	$$ = tmp;
      }
  /* IEEE 1800-2017 18.12: preserve the constraint AST on the ordinary
     PCallTask. Elaboration routes std::randomize through the shared Z3
     expression/task lowering; other package-function with-clauses retain
     their compile-progress diagnostic. */
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with inline_constraint_block ';'
      { Statement*stmt = nullptr;
	bool is_std_rand = ($1 && $3
			    && strcmp($1, "std")==0
			    && strcmp($3, "randomize")==0
			    && $4);
	pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*call = pform_make_call_task(@1, hident, *$4);
	call->set_scoped_type_prefix();
	stmt = call;
	if (is_std_rand && $6) {
	      std::vector<PExpr*> wc;
	      while (!$6->empty()) {
		    wc.push_back($6->front());
		    $6->pop_front();
	      }
	      call->set_with_constraints(std::move(wc));
	      delete $6;
	      $6 = nullptr;
	} else {
	      static bool warned = false;
	      if (!warned) {
		    std::cerr << @5
			      << ": warning: pkg::func(...) with-clause is "
			      << "parsed but not enforced (compile-progress; "
			      << "constraints are silently dropped; further "
			      << "similar warnings suppressed)." << std::endl;
		    warned = true;
	      }
	}
	delete[]$1;
	delete[]$3;
	delete $4;
	if ($6) {
	      while (!$6->empty()) { delete $6->front(); $6->pop_front(); }
	      delete $6;
	}
	pform_requires_sv(@5, "Statement-form pkg::func(args) with-clause");
	$$ = stmt;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with
    '(' expression randomize_with_identifier_tail ')'
    inline_constraint_block ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*call = pform_make_call_task(@1, hident, *$4);
	call->set_scoped_type_prefix();
	std::vector<perm_string> names($8->begin(), $8->end());
	const PEIdent*first = dynamic_cast<const PEIdent*>($7);
	if (!first || first->path().package
	    || first->has_scoped_type_prefix()
	    || first->path().size() != 1
	    || first->path().name.front().local_scope
	    || !first->path().name.front().index.empty()) {
	      yyerror(@7, "error: randomize with-clause identifier list requires simple identifiers.");
	      call->set_randomize_with_identifiers(
		    std::vector<perm_string>());
	} else {
	      names.insert(names.begin(), first->path().name.front().name);
	      call->set_randomize_with_identifiers(std::move(names));
	}
	if ($10) {
	      std::vector<PExpr*> wc($10->begin(), $10->end());
	      call->set_with_constraints(std::move(wc));
	      delete $10;
	}
	delete[]$1;
	delete[]$3;
	delete $4;
	delete $7;
	delete $8;
	pform_requires_sv(@5, "Statement-form scope randomize lookup restriction");
	$$ = call;
      }
  | IDENTIFIER K_SCOPE_RES IDENTIFIER argument_list_parens K_with
    '(' ')' inline_constraint_block ';'
      { pform_name_t hident;
	hident.push_back(name_component_t(lex_strings.make($1)));
	hident.push_back(name_component_t(lex_strings.make($3)));
	PCallTask*call = pform_make_call_task(@1, hident, *$4);
	call->set_scoped_type_prefix();
	call->set_randomize_with_identifiers(std::vector<perm_string>());
	if ($8) {
	      std::vector<PExpr*> wc($8->begin(), $8->end());
	      call->set_with_constraints(std::move(wc));
	      delete $8;
	}
	delete[]$1;
	delete[]$3;
	delete $4;
	pform_requires_sv(@5, "Statement-form scope randomize empty lookup restriction");
	$$ = call;
      }

	| hierarchy_identifier K_with inline_constraint_block ';'
	      { /* randomize with { <constraints> } â€” the empty-
		   parentheses form is handled through subroutine_call
		   above; this is the legal no-parentheses sibling. */
		if (peek_tail_name(*$1) == "randomize") {
		      pform_requires_sv(@2, "Randomize with constraint");
		} else {
		      yyerror(@2, "error: Constraint block can only be applied to randomize method.");
		}
		list<named_pexpr_t> pt;
		PCallTask*tmp = new PCallTask(*$1, pt);
		FILE_NAME(tmp, @1);
		if ($3) {
		      std::vector<PExpr*> wc($3->begin(), $3->end());
		      tmp->set_with_constraints(std::move(wc));
		      delete $3;
		}
		delete $1;
		$$ = tmp;
	      }

    /* IEEE1800 A.1.8: class_constructor_declaration with a call to
       parent constructor. Note that the implicit_class_handle must
       be K_super ("this.new" makes little sense) but that would
       cause a conflict. Anyhow, this statement must be in the
       beginning of a constructor, but let the elaborator figure that
       out. */

  | implicit_class_handle K_new argument_list_parens_opt ';'
      { PChainConstructor*tmp = new PChainConstructor(*$3);
	FILE_NAME(tmp, @3);
	if (peek_head_name(*$1) == THIS_TOKEN) {
	      yyerror(@1, "error: this.new is invalid syntax. Did you mean super.new?");
	}
	delete $1;
	$$ = tmp;
      }
  | implicit_class_handle K_new '(' K_default ')' ';'
      { vector<named_pexpr_t> args =
	    pform_class_constructor_default_args(current_function);
	PChainConstructor*tmp = new PChainConstructor(args);
	FILE_NAME(tmp, @3);
	if (peek_head_name(*$1) == THIS_TOKEN) {
	      yyerror(@1, "error: this.new is invalid syntax. Did you mean super.new?");
	}
	delete $1;
	$$ = tmp;
      }
  | error ';'
      { yyerror(@2, "error: Malformed statement");
	yyerrok;
	$$ = new PNoop;
      }

  ;

  /* Randsequence production grammar (IEEE 1800-2017 A.5.2).  The parse
     representation retains production control forms so `break' and
     production `return' can be lowered in their own flow domains. */
rs_production_list
  : rs_production
      { $$ = new std::vector<rs_production_t>; $$->push_back(*$1); delete $1; }
  | rs_production_list rs_production
      { $1->push_back(*$2); delete $2; $$ = $1; }
  ;

rs_production
  : IDENTIFIER rs_formal_list_opt ':' rs_rule_list ';'
      { rs_production_t*p = new rs_production_t;
	p->name = lex_strings.make($1); p->formals = $2; p->rules = $4;
	delete[] $1; $$ = p; }
  | K_void IDENTIFIER rs_formal_list_opt ':' rs_rule_list ';'
      { rs_production_t*p = new rs_production_t;
	p->name = lex_strings.make($2); p->explicit_void = true;
	p->formals = $3; p->rules = $5;
	delete[] $2; $$ = p; }
  | data_type IDENTIFIER rs_formal_list_opt ':' rs_rule_list ';'
      { rs_production_t*p = new rs_production_t;
	p->name = lex_strings.make($2); p->return_type = $1;
	p->formals = $3; p->rules = $5;
	delete[] $2; $$ = p; }
  ;

rs_formal_list_opt
  : '(' rs_formal_list ')' { $$ = $2; }
  | '(' ')'                { $$ = new std::vector<rs_formal_t>; }
  |                        { $$ = nullptr; }
  ;

rs_formal_list
  : rs_formal
      { $$ = new std::vector<rs_formal_t>; $$->push_back(*$1); delete $1; }
  | rs_formal_list ',' rs_formal
      { $1->push_back(*$3); delete $3; $$ = $1; }
  ;

rs_formal
  : data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($2); f->type = $1; f->default_expr = $3;
	FILE_NAME(f, @2); delete[] $2; $$ = f; }
  | K_input data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($3); f->type = $2;
	f->direction = NetNet::PINPUT; f->default_expr = $4;
	FILE_NAME(f, @3); delete[] $3; $$ = f; }
  | K_output data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($3); f->type = $2;
	f->direction = NetNet::POUTPUT; f->default_expr = $4;
	FILE_NAME(f, @3); delete[] $3; $$ = f; }
  | K_inout data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($3); f->type = $2;
	f->direction = NetNet::PINOUT; f->default_expr = $4;
	FILE_NAME(f, @3); delete[] $3; $$ = f; }
  | K_ref data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($3); f->type = $2;
	f->direction = NetNet::PREF; f->default_expr = $4;
	FILE_NAME(f, @3); delete[] $3; $$ = f; }
  | K_const K_ref data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($4); f->type = $3;
	f->direction = NetNet::PREF; f->is_const = true; f->default_expr = $5;
	FILE_NAME(f, @4); delete[] $4; $$ = f; }
  | K_ref K_const data_type IDENTIFIER initializer_opt
      { rs_formal_t*f = new rs_formal_t;
	f->name = lex_strings.make($4); f->type = $3;
	f->direction = NetNet::PREF; f->is_const = true; f->default_expr = $5;
	FILE_NAME(f, @4); delete[] $4; $$ = f; }
  ;

rs_rule_list
  : rs_rule
      { $$ = new std::vector<rs_rule_t>; $$->push_back(*$1); delete $1; }
  | rs_rule_list '|' rs_rule
      { $1->push_back(*$3); delete $3; $$ = $1; }
  ;

rs_rule
  : rs_prod_item_list
      { rs_rule_t*r = new rs_rule_t; r->items = $1; r->weight = nullptr; $$ = r; }
  /* Weight `:= <expr>' (IEEE 1800-2017 18.17.2). A restricted primary
     (number/identifier/parenthesized) avoids swallowing the `|'
     alternative separator as a bitwise-or operator. */
  | rs_prod_item_list ':' '=' expr_primary
      { rs_rule_t*r = new rs_rule_t; r->items = $1; r->weight = $4; $$ = r; }
  | rs_rand_join
      { rs_rule_t*r = new rs_rule_t;
	r->items = new std::vector<rs_item_t>; r->items->push_back(*$1);
	delete $1; r->weight = nullptr; $$ = r; }
  ;

rs_prod_item_list
  : rs_prod_item
      { $$ = new std::vector<rs_item_t>; $$->push_back(*$1); delete $1; }
  | rs_prod_item_list rs_prod_item
      { $1->push_back(*$2); delete $2; $$ = $1; }
  ;

rs_prod_item
  : rs_call_item { $$ = $1; }
  | rs_code_block
      { rs_item_t*i = new rs_item_t; i->kind = rs_item_t::CODE;
	i->code = $1; FILE_NAME(i, @1); $$ = i; }
  | K_if '(' expression ')' rs_call_item %prec less_than_K_else
      { rs_item_t*i = new rs_item_t; i->kind = rs_item_t::IF_ELSE;
	i->expr = $3; i->first = $5; FILE_NAME(i, @1); $$ = i; }
  | K_if '(' expression ')' rs_call_item K_else rs_call_item
      { rs_item_t*i = new rs_item_t; i->kind = rs_item_t::IF_ELSE;
	i->expr = $3; i->first = $5; i->second = $7;
	FILE_NAME(i, @1); $$ = i; }
  | K_repeat '(' expression ')' rs_call_item
      { rs_item_t*i = new rs_item_t; i->kind = rs_item_t::REPEAT;
	i->expr = $3; i->first = $5; FILE_NAME(i, @1); $$ = i; }
  | K_case '(' expression ')' rs_case_items K_endcase
      { rs_item_t*i = new rs_item_t; i->kind = rs_item_t::CASE;
	i->expr = $3; i->cases = $5; FILE_NAME(i, @1); $$ = i; }
  ;

rs_rand_join
  : K_rand K_join rs_rand_join_weight_opt rs_call_item_list_two
      { rs_item_t*i = new rs_item_t; i->kind = rs_item_t::RAND_JOIN;
	i->expr = $3; i->join_items = $4; FILE_NAME(i, @1); $$ = i; }
  ;

rs_call_item
  : IDENTIFIER
      { rs_item_t*i = new rs_item_t;
	i->kind = rs_item_t::CALL; i->name = lex_strings.make($1);
	FILE_NAME(i, @1); delete[] $1; $$ = i; }
  | IDENTIFIER argument_list_parens
      { rs_item_t*i = new rs_item_t;
	i->kind = rs_item_t::CALL; i->name = lex_strings.make($1);
	i->actuals = $2; FILE_NAME(i, @1); delete[] $1; $$ = i; }
  ;

rs_call_item_list_two
  : rs_call_item rs_call_item
      { $$ = new std::vector<rs_item_t>; $$->push_back(*$1);
	$$->push_back(*$2); delete $1; delete $2; }
  | rs_call_item_list_two rs_call_item
      { $1->push_back(*$2); delete $2; $$ = $1; }
  ;

rs_rand_join_weight_opt
  : '(' expression ')' { $$ = $2; }
  |                    { $$ = nullptr; }
  ;

rs_case_items
  : rs_case_item
      { $$ = new std::vector<rs_case_item_t>; $$->push_back(*$1); delete $1; }
  | rs_case_items rs_case_item
      { if (!$2->expressions) {
	    for (const rs_case_item_t&item : *$1) {
		  if (!item.expressions) {
			yyerror(@2, "error: Multiple default items in one randsequence case production.");
			break;
		  }
	    }
	}
	$1->push_back(*$2); delete $2; $$ = $1; }
  ;

rs_case_item
  : expression_list_proper ':' rs_call_item ';'
      { rs_case_item_t*i = new rs_case_item_t;
	i->expressions = $1; i->item = $3; FILE_NAME(i, @2); $$ = i; }
  | K_default ':' rs_call_item ';'
      { rs_case_item_t*i = new rs_case_item_t;
	i->item = $3; FILE_NAME(i, @1); $$ = i; }
  | K_default rs_call_item ';'
      { rs_case_item_t*i = new rs_case_item_t;
	i->item = $2; FILE_NAME(i, @1); $$ = i; }
  ;

rs_code_block
  : '{' statement_or_null_list_opt '}'
      { PBlock*tmp = new PBlock(PBlock::BL_SEQ); FILE_NAME(tmp, @1);
	if ($2) tmp->set_statement(*$2);
	delete $2; $$ = tmp; }
  ;

compressed_operator
  : K_PLUS_EQ  { $$ = '+'; }
  | K_MINUS_EQ { $$ = '-'; }
  | K_MUL_EQ   { $$ = '*'; }
  | K_DIV_EQ   { $$ = '/'; }
  | K_MOD_EQ   { $$ = '%'; }
  | K_AND_EQ   { $$ = '&'; }
  | K_OR_EQ    { $$ = '|'; }
  | K_XOR_EQ   { $$ = '^'; }
  | K_LS_EQ    { $$ = 'l'; }
  | K_RS_EQ    { $$ = 'r'; }
  | K_RSS_EQ   { $$ = 'R'; }
  ;

compressed_statement
  : lpvalue compressed_operator expression
      { PAssign*tmp = new PAssign($1, $2, $3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
  | parameterized_scoped_identifier compressed_operator expression
      { PAssign*tmp = new PAssign($1, $2, $3);
	FILE_NAME(tmp, @1);
	$$ = tmp;
      }
   ;

/* Direct parallel null statements must remain child processes (IEEE
   1800-2017/2023 9.3.2, Table 9-1). Keep this distinct from the ordinary
   null representation used by assertion actions and sequential lists. */
parallel_statement_or_null_list_opt
  : parallel_statement_or_null_list { $$ = $1; }
  | { $$ = nullptr; }
  ;

parallel_statement_or_null_list
  : parallel_statement_or_null_list parallel_statement_or_null
	{ if ($2) {
	      $1->push_back($2);
	      pform_note_procedural_statement();
	}
	$$ = $1;
      }
  | parallel_statement_or_null
      { $$ = new std::vector<Statement*>;
	if ($1) {
	      $$->push_back($1);
	      pform_note_procedural_statement();
	}
      }
  ;

parallel_statement_or_null
  : statement { $$ = $1; }
  | attribute_list_opt ';'
      { PBlock*tmp = new PBlock(PBlock::BL_SEQ);
	FILE_NAME(tmp, @2);
	$$ = tmp;
      }
  ;

statement_or_null_list_opt
  : statement_or_null_list
      { $$ = $1; }
  |
      { $$ = 0; }
  ;

statement_or_null_list
  : statement_or_null_list statement_or_null
      { std::vector<Statement*>*tmp = $1;
	if ($2) {
	      tmp->push_back($2);
	      pform_note_procedural_statement();
	}
	$$ = tmp;
      }
  /* Imports update lexical lookup while parsing and emit no statement.
     Keep them on the top-level block/routine list so they cannot appear as
     conditional or loop substatements. The empty executable list identifies
     the declaration prefix, including declarations routed through the
     statement grammar by its existing conflict resolution. */
  | statement_or_null_list package_import_declaration
      { if (!$1->empty())
	      yyerror(@2, "error: Package imports must precede statements in a procedural block.");
	$$ = $1;
      }
  | statement_or_null_list attribute_instance_list package_import_declaration
      { if (!$1->empty())
	      yyerror(@3, "error: Package imports must precede statements in a procedural block.");
	pform_discard_call_attributes($2);
	$$ = $1;
      }
  | statement_or_null
      { std::vector<Statement*>*tmp = new std::vector<Statement*>(0);
	if ($1) {
	      tmp->push_back($1);
	      pform_note_procedural_statement();
	}
	$$ = tmp;
      }
  | package_import_declaration
      { $$ = new std::vector<Statement*>; }
  | attribute_instance_list package_import_declaration
      { pform_discard_call_attributes($1);
	$$ = new std::vector<Statement*>;
      }
  ;

analog_statement
  : branch_probe_expression K_CONTRIBUTE expression ';'
      { $$ = pform_contribution_statement(@2, $1, $3); }
  ;

tf_port_list_opt
  : tf_port_list { $$ = $1; }
  | %empty       { start_tf_port_list(); $$ = 0; }
  ;

  /* A task or function prototype can be declared with the task/function name
   * followed by a port list in parenthesis or or just the task/function name by
   * itself. When a port list is used it might be empty. */
tf_port_list_parens_opt
  : '(' tf_port_list_opt ')' { $$ = $2; }
  |                          { $$ = 0; }

  /* Note that the lexor notices the "table" keyword and starts
     the UDPTABLE state. It needs to happen there so that all the
     characters in the table are interpreted in that mode. It is still
     up to this rule to take us out of the UDPTABLE state. */
udp_body
  : K_table udp_entry_list K_endtable
      { lex_end_table();
	$$ = $2;
      }
  | K_table K_endtable
      { lex_end_table();
	yyerror(@1, "error: Empty UDP table.");
	$$ = 0;
      }
  | K_table error K_endtable
      { lex_end_table();
	yyerror(@2, "errors in UDP table");
	yyerrok;
	$$ = 0;
      }
  ;

udp_entry_list
  : udp_comb_entry_list
  | udp_sequ_entry_list
  ;

udp_comb_entry
  : udp_input_list ':' udp_output_sym ';'
      { char*tmp = new char[strlen($1)+3];
	strcpy(tmp, $1);
	char*tp = tmp+strlen(tmp);
	*tp++ = ':';
	*tp++ = $3;
	*tp++ = 0;
	delete[]$1;
	$$ = tmp;
      }
  ;

udp_comb_entry_list
  : udp_comb_entry
      { std::list<string>*tmp = new std::list<string>;
	tmp->push_back($1);
	delete[]$1;
	$$ = tmp;
      }
  | udp_comb_entry_list udp_comb_entry
      { std::list<string>*tmp = $1;
	tmp->push_back($2);
	delete[]$2;
	$$ = tmp;
      }
  ;

udp_sequ_entry_list
  : udp_sequ_entry
      { std::list<string>*tmp = new std::list<string>;
	tmp->push_back($1);
	delete[]$1;
	$$ = tmp;
      }
  | udp_sequ_entry_list udp_sequ_entry
      { std::list<string>*tmp = $1;
	tmp->push_back($2);
	delete[]$2;
	$$ = tmp;
      }
  ;

udp_sequ_entry
  : udp_input_list ':' udp_input_sym ':' udp_output_sym ';'
      { unsigned transitions = 0;
	for (const char*cp = $1; *cp; ++cp)
	      if (!strchr("01x?blh", *cp)) transitions += 1;
	if (transitions > 1)
	      yyerror(@1, "error: A sequential UDP table row may have at most one input transition (IEEE 1800 29.3.4, 29.6).");
	char*tmp = new char[strlen($1)+5];
	strcpy(tmp, $1);
	char*tp = tmp+strlen(tmp);
	*tp++ = ':';
	*tp++ = $3;
	*tp++ = ':';
	*tp++ = $5;
	*tp++ = 0;
	delete[]$1;
	$$ = tmp;
      }
  ;

udp_initial
  : K_initial IDENTIFIER '=' number ';'
      { if ($4->has_len() && $4->len() != 1) {
	    cerr << @4 << ": error: UDP initial value must be a single-bit literal." << endl;
	    error_count += 1;
	}
	PExpr*etmp = new PENumber($4);
	PEIdent*itmp = new PEIdent(lex_strings.make($2), @2.lexical_pos);
	PAssign*atmp = new PAssign(itmp, etmp);
	FILE_NAME(atmp, @2);
	delete[]$2;
	$$ = atmp;
      }
  ;

udp_init_opt
  : udp_initial { $$ = $1; }
  |             { $$ = 0; }
  ;

udp_input_list
  : udp_input_sym
      { char*tmp = new char[2];
	tmp[0] = $1;
	tmp[1] = 0;
	$$ = tmp;
      }
  | udp_input_list udp_input_sym
      { char*tmp = new char[strlen($1)+2];
	strcpy(tmp, $1);
	char*tp = tmp+strlen(tmp);
	*tp++ = $2;
	*tp++ = 0;
	delete[]$1;
	$$ = tmp;
      }
  ;

udp_input_sym
  : '0' { $$ = '0'; }
  | '1' { $$ = '1'; }
  | 'x' { $$ = 'x'; }
  | '?' { $$ = '?'; }
  | 'b' { $$ = 'b'; }
  | '*' { $$ = '*'; }
  | '%' { $$ = '%'; }
  | 'f' { $$ = 'f'; }
  | 'F' { $$ = 'F'; }
  | 'l' { $$ = 'l'; }
  | 'h' { $$ = 'h'; }
  | 'B' { $$ = 'B'; }
  | 'r' { $$ = 'r'; }
  | 'R' { $$ = 'R'; }
  | 'M' { $$ = 'M'; }
  | 'n' { $$ = 'n'; }
  | 'N' { $$ = 'N'; }
  | 'p' { $$ = 'p'; }
  | 'P' { $$ = 'P'; }
  | 'Q' { $$ = 'Q'; }
  | 'q' { $$ = 'q'; }
  | '_' { $$ = '_'; }
  | '+' { $$ = '+'; }
  | DEC_NUMBER
        { yyerror(@1, "internal error: Input digits parse as decimal number!");
          $$ = '0';
        }
  ;

udp_output_sym
  : '0' { $$ = '0'; }
  | '1' { $$ = '1'; }
  | 'x' { $$ = 'x'; }
  | '-' { $$ = '-'; }
  | DEC_NUMBER
        { yyerror(@1, "internal error: Output digits parse as decimal number!");
          $$ = '0';
        }
  ;

  /* Port declarations create wires for the inputs and the output. The
     makes for these ports are scoped within the UDP, so there is no
     hierarchy involved. */
udp_port_decl
  : K_input list_of_identifiers ';'
      { $$ = pform_make_udp_input_ports($2); }
  | K_output IDENTIFIER ';'
      { perm_string pname = lex_strings.make($2);
	PWire*pp = new PWire(pname, @2.lexical_pos, NetNet::IMPLICIT, NetNet::POUTPUT);
	vector<PWire*>*tmp = new std::vector<PWire*>(1);
	(*tmp)[0] = pp;
	$$ = tmp;
	delete[]$2;
      }
  | K_reg IDENTIFIER ';'
      { perm_string pname = lex_strings.make($2);
	PWire*pp = new PWire(pname, @2.lexical_pos, NetNet::REG, NetNet::PIMPLICIT);
	vector<PWire*>*tmp = new std::vector<PWire*>(1);
	(*tmp)[0] = pp;
	$$ = tmp;
	delete[]$2;
      }
  | K_output K_reg IDENTIFIER ';'
      { perm_string pname = lex_strings.make($3);
	PWire*pp = new PWire(pname, @3.lexical_pos, NetNet::REG, NetNet::POUTPUT);
	vector<PWire*>*tmp = new std::vector<PWire*>(1);
	(*tmp)[0] = pp;
	$$ = tmp;
	delete[]$3;
      }
    ;

udp_port_decls
  : udp_port_decl
      { $$ = $1; }
  | udp_port_decls udp_port_decl
      { std::vector<PWire*>*tmp = $1;
	size_t s1 = $1->size();
	tmp->resize(s1+$2->size());
	for (size_t idx = 0 ; idx < $2->size() ; idx += 1)
	      tmp->at(s1+idx) = $2->at(idx);
	$$ = tmp;
	delete $2;
      }
  ;

udp_port_list
  : IDENTIFIER
      { $$ = list_from_identifier($1, @1.lexical_pos); }
  | udp_port_list ',' IDENTIFIER
      { $$ = list_from_identifier($1, $3, @3.lexical_pos); }
  ;

udp_reg_opt
  : K_reg  { $$ = true; }
  |        { $$ = false; };

  /* IEEE 1364-2005 29.3: one `input' may name several ports
     (`input a, b, s'); every port after the output is an input. */
udp_input_declaration_list
  : K_input IDENTIFIER
      { $$ = list_from_identifier($2, @2.lexical_pos); }
  | udp_input_declaration_list ',' K_input IDENTIFIER
      { $$ = list_from_identifier($1, $4, @4.lexical_pos); }
  | udp_input_declaration_list ',' IDENTIFIER
      { $$ = list_from_identifier($1, $3, @3.lexical_pos); }
  ;

udp_primitive
        /* This is the syntax for primitives that uses the IEEE1364-1995
	   format. The ports are simply names in the port list, and the
	   declarations are in the body. */

  : K_primitive IDENTIFIER '(' udp_port_list ')' ';'
    udp_port_decls
    udp_init_opt
    udp_body
    K_endprimitive label_opt
      { perm_string tmp2 = lex_strings.make($2);
	pform_make_udp(@2, tmp2, $4, $7, $9, $8);
	check_end_label(@11, "primitive", $2, $11);
	delete[]$2;
      }

        /* This is the syntax for IEEE1364-2001 format definitions. The port
	   names and declarations are all in the parameter list. */

  | K_primitive IDENTIFIER
    '(' K_output udp_reg_opt IDENTIFIER initializer_opt ','
    udp_input_declaration_list ')' ';'
    udp_body
    K_endprimitive label_opt
      { perm_string tmp2 = lex_strings.make($2);
	pform_ident_t tmp6 = { lex_strings.make($6) , @6.lexical_pos };
	pform_make_udp(@2, tmp2, $5, tmp6, $7, $9, $12);
	check_end_label(@14, "primitive", $2, $14);
	delete[]$2;
	delete[]$6;
      }

        /* IEEE 1800 29.3: a (.*) definition takes the port list of an
	   earlier extern primitive declaration. */
  | K_primitive IDENTIFIER '(' K_DOTSTAR ')' ';'
    udp_port_decls
    udp_init_opt
    udp_body
    K_endprimitive label_opt
      { perm_string tmp2 = lex_strings.make($2);
	std::list<pform_ident_t>*ports = pform_extern_udp_ports(@2, tmp2);
	if (ports)
	      pform_make_udp(@2, tmp2, ports, $7, $9, $8);
	check_end_label(@11, "primitive", $2, $11);
	delete[]$2;
      }

        /* IEEE 1800 29.3: extern UDP declarations, in both port styles. */
  | K_extern K_primitive IDENTIFIER '(' udp_port_list ')' ';'
      { pform_extern_udp(@3, lex_strings.make($3), $5);
	delete[]$3;
      }
  | K_extern K_primitive IDENTIFIER
    '(' K_output udp_reg_opt IDENTIFIER initializer_opt ','
    udp_input_declaration_list ')' ';'
      { std::list<pform_ident_t>*ports = $10;
	ports->push_front(pform_ident_t{ lex_strings.make($7), @7.lexical_pos });
	pform_extern_udp(@3, lex_strings.make($3), ports);
	delete $8;
	delete[]$3;
	delete[]$7;
      }
  ;

unique_priority
  :             { $$ = IVL_CASE_QUALITY_BASIC; }
  | K_unique    { $$ = IVL_CASE_QUALITY_UNIQUE; }
  | K_unique0   { $$ = IVL_CASE_QUALITY_UNIQUE0; }
  | K_priority  { $$ = IVL_CASE_QUALITY_PRIORITY; }
  ;

if_qualifier
  : K_unique    { $$ = IVL_CASE_QUALITY_UNIQUE; }
  | K_unique0   { $$ = IVL_CASE_QUALITY_UNIQUE0; }
  | K_priority  { $$ = IVL_CASE_QUALITY_PRIORITY; }
  ;

  /* Many keywords can be optional in the syntax, although their
     presence is significant. This is a fairly common pattern so
     collect those rules here. */

K_const_opt
 : K_const { $$ = true; }
 |         { $$ = false; }
 ;

K_genvar_opt
 : K_genvar { $$ = true; }
 |          { $$ = false; }
 ;

K_static_opt
 : K_static { $$ = true; }
 |          { $$ = false; }
 ;

K_virtual_opt
  : K_virtual { $$ = true; }
  |           { $$ = false; }
  ;

K_var_opt
  : K_var
  |
  ;
