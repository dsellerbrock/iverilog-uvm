/*
 * Copyright (c) 2000-2025 Stephen Williams (steve@icarus.com)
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

# include  <iostream>

# include  <cstring>
# include  <string>
# include  "t-dll.h"
# include  "netlist.h"
# include  "netclass.h"
# include  "netscalar.h"
# include  <cassert>
# include  <cstdlib>
# include  "ivl_alloc.h"
# include  "ivl_assert.h"

using namespace std;

static int expr_const_trace_enabled_(void)
{
      static int enabled = -1;
      if (enabled < 0) {
            const char*env = getenv("IVL_EXPR_CONST_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      return enabled;
}

/* Target expressions live only for the synchronous target callback and are
 * never freed individually. Avoid a separate allocator block for the very
 * common one-bit literals while preserving a distinct expression object for
 * its source location, signedness, and sizing metadata. */
static char* one_bit_storage_(verinum::V value)
{
      static char bit_0 = '0';
      static char bit_1 = '1';
      static char bit_x = 'x';
      static char bit_z = 'z';

      switch (value) {
          case verinum::V0: return &bit_0;
          case verinum::V1: return &bit_1;
          case verinum::Vx: return &bit_x;
          case verinum::Vz: return &bit_z;
          default: assert(0); return 0;
      }
}

/*
 * This is a little convenience function for converting a NetExpr
 * expression type to the expression type used by ivl_expr_t objects.
 */
static ivl_variable_type_t get_expr_type(const NetExpr*net)
{
      return net->expr_type();
}

/*
 * These methods implement the expression scan that generates the
 * ivl_expr_t representing the expression. Each method leaves the
 * expr_ member filled with the ivl_expr_t that represents it. Each
 * method expects that the expr_ member empty (0) when it starts.
 */

/*
 * This function takes an expression in the expr_ member that is
 * already built up, and adds a subtraction of the given constant.
 */
void dll_target::sub_off_from_expr_(long off)
{
      assert(expr_ != 0);

      char*bits;
      ivl_expr_t tmpc = new struct ivl_expr_s();
      tmpc->type_   = IVL_EX_NUMBER;
      tmpc->value_  = IVL_VT_VECTOR;
      tmpc->net_type= 0;
      tmpc->width_  = expr_->width_;
      tmpc->signed_ = expr_->signed_;
      tmpc->sized_  = 1;
      tmpc->u_.number_.bits_ = bits =
	    static_cast<char*>(dll_procedure_malloc(tmpc->width_));
      for (unsigned idx = 0 ;  idx < tmpc->width_ ;  idx += 1) {
	    bits[idx] = (off & 1)? '1' : '0';
	    off >>= 1;
      }

	/* Now make the subtracter (x-4 in the above example)
	   that has as input A the index expression and input B
	   the constant to subtract. */
      ivl_expr_t tmps = new struct ivl_expr_s();
      tmps->type_  = IVL_EX_BINARY;
      tmps->value_ = IVL_VT_VECTOR;
      tmps->net_type= 0;
      tmps->width_ = tmpc->width_;
      tmps->signed_ = tmpc->signed_;
      tmps->sized_ = 1;
      tmps->u_.binary_.op_  = '-';
      tmps->u_.binary_.lef_ = expr_;
      tmps->u_.binary_.rig_ = tmpc;

	/* Replace (x) with (x-off) */
      expr_ = tmps;
}

void dll_target::mul_expr_by_const_(long val)
{
      assert(expr_ != 0);

      char*bits;
      ivl_expr_t tmpc = new struct ivl_expr_s();
      tmpc->type_   = IVL_EX_NUMBER;
      tmpc->value_  = IVL_VT_VECTOR;
      tmpc->net_type= 0;
      tmpc->width_  = expr_->width_;
      tmpc->signed_ = expr_->signed_;
      tmpc->sized_  = 1;
      tmpc->u_.number_.bits_ = bits =
	    static_cast<char*>(dll_procedure_malloc(tmpc->width_));
      for (unsigned idx = 0 ;  idx < tmpc->width_ ;  idx += 1) {
	    bits[idx] = (val & 1)? '1' : '0';
	    val >>= 1;
      }

	/* Now make the subtracter (x-4 in the above example)
	   that has as input A the index expression and input B
	   the constant to subtract. */
      ivl_expr_t tmps = new struct ivl_expr_s();
      tmps->type_  = IVL_EX_BINARY;
      tmps->value_ = IVL_VT_VECTOR;
      tmpc->net_type= 0;
      tmps->width_ = tmpc->width_;
      tmps->signed_ = tmpc->signed_;
      tmps->sized_ = 1;
      tmps->u_.binary_.op_  = '*';
      tmps->u_.binary_.lef_ = expr_;
      tmps->u_.binary_.rig_ = tmpc;

	/* Replace (x) with (x*valf) */
      expr_ = tmps;
}

ivl_expr_t dll_target::expr_from_value_(const verinum&val)
{
      ivl_expr_t expr = new struct ivl_expr_s();

      unsigned idx;
      char*bits;
      expr->type_ = IVL_EX_NUMBER;
      expr->value_= IVL_VT_VECTOR;
      expr->net_type=0;
      expr->width_= val.len();
      expr->signed_ = val.has_sign()? 1 : 0;
      expr->sized_= 1;
      expr->u_.number_.bits_ = bits =
	    static_cast<char*>(dll_procedure_malloc(expr->width_ + 1));
      for (idx = 0 ;  idx < expr->width_ ;  idx += 1)
	    switch (val.get(idx)) {
		case verinum::V0:
		  bits[idx] = '0';
		  break;
		case verinum::V1:
		  bits[idx] = '1';
		  break;
		case verinum::Vx:
		  bits[idx] = 'x';
		  break;
		case verinum::Vz:
		  bits[idx] = 'z';
		  break;
		default:
		  assert(0);
	    }

      bits[expr->width_] = 0;

      return expr;
}

void dll_target::expr_access_func(const NetEAccess*net)
{
      assert(expr_ == 0);
	// Make a stub Branch Access Function expression node.
      expr_ = new struct ivl_expr_s();
      expr_->type_  = IVL_EX_BACCESS;
      expr_->value_ = IVL_VT_REAL;
      expr_->net_type=0;
      expr_->width_ = 1;
      expr_->signed_= 1;
      expr_->sized_ = 1;
      FILE_NAME(expr_, net);

      expr_->u_.branch_.branch = net->get_branch()->target_obj();
      expr_->u_.branch_.nature = net->get_nature();
}

void dll_target::expr_array_pattern(const NetEArrayPattern*net)
{
      assert(expr_ == 0);
      ivl_expr_t expr_tmp = new struct ivl_expr_s();
      expr_tmp->type_ = IVL_EX_ARRAY_PATTERN;
      expr_tmp->value_= net->expr_type();
      expr_tmp->net_type = net->net_type();
      long packed_width = net->net_type() ? net->net_type()->packed_width() : 0;
      expr_tmp->width_   = packed_width > 0 ? (unsigned)packed_width : 1;
      expr_tmp->signed_  = net->has_sign() ? 1 : 0;
      expr_tmp->sized_   = 0;
      FILE_NAME(expr_tmp, net);

      expr_tmp->u_.array_pattern_.parms = net->item_size();
      expr_tmp->u_.array_pattern_.parm =
	    dll_procedure_new_array<ivl_expr_t>(net->item_size());
      expr_tmp->u_.array_pattern_.order = nullptr;
      if (net->has_vpi_source_order()
	  && net->vpi_source_order_size() == net->item_size()) {
	    expr_tmp->u_.array_pattern_.order =
		  dll_procedure_new_array<unsigned>(net->item_size());
	    for (size_t idx = 0; idx < net->item_size(); idx += 1)
		  expr_tmp->u_.array_pattern_.order[idx] =
			net->vpi_source_order(idx);
      }
      expr_tmp->u_.array_pattern_.union_active_member =
	    net->union_active_member();
      expr_tmp->u_.array_pattern_.condition = nullptr;
      expr_tmp->u_.array_pattern_.true_pattern = nullptr;
      expr_tmp->u_.array_pattern_.false_pattern = nullptr;

      for (size_t idx = 0 ; idx < net->item_size() ; idx += 1) {
	    const NetExpr*tmp = net->item(idx);
	    tmp->expr_scan(this);
	    expr_tmp->u_.array_pattern_.parm[idx] = expr_;
	    expr_ = 0;
      }

      if (net->condition()) {
	    net->condition()->expr_scan(this);
	    expr_tmp->u_.array_pattern_.condition = expr_;
	    expr_ = 0;
	    net->true_pattern()->expr_scan(this);
	    expr_tmp->u_.array_pattern_.true_pattern = expr_;
	    expr_ = 0;
	    net->false_pattern()->expr_scan(this);
	    expr_tmp->u_.array_pattern_.false_pattern = expr_;
	    expr_ = 0;
      }

      expr_ = expr_tmp;
}

void dll_target::expr_array_slice(const NetEArraySlice*net)
{
      ivl_signal_t sig = find_signal(net->signal());

      assert(expr_ == 0);
      expr_ = new struct ivl_expr_s();
      expr_->type_ = IVL_EX_ARRAY_SLICE;
      expr_->value_ = net->expr_type();
      expr_->net_type = net->net_type();
      expr_->width_ = 0;
      expr_->signed_ = 0;
      expr_->sized_ = 1;
      FILE_NAME(expr_, net);

      expr_->u_.array_slice_.sig = sig;
      expr_->u_.array_slice_.canonical_base = net->canonical_base();
      expr_->u_.array_slice_.count = net->count();
      expr_->u_.array_slice_.left = net->selected_left();
      expr_->u_.array_slice_.right = net->selected_right();
      sample_signal_read_(net->signal(), *net);
}

void dll_target::expr_binary(const NetEBinary*net)
{
      assert(expr_ == 0);

      net->left()->expr_scan(this);
      ivl_expr_t left = expr_;

      expr_ = 0;
      net->right()->expr_scan(this);
      ivl_expr_t rght = expr_;

      expr_ = new struct ivl_expr_s();

      expr_->type_ = IVL_EX_BINARY;
      expr_->value_= get_expr_type(net);
      expr_->net_type = (net->net_type() == &netreal_t::type_shortreal)
	    ? net->net_type() : 0;
      expr_->width_= net->expr_width();
      expr_->signed_ = net->has_sign()? 1 : 0;
      expr_->sized_= 1;
      FILE_NAME(expr_, net);

      expr_->u_.binary_.op_ = net->op();
      expr_->u_.binary_.lef_ = left;
      expr_->u_.binary_.rig_ = rght;
}

void dll_target::expr_concat(const NetEConcat*net)
{
      assert(expr_ == 0);

      ivl_expr_t cur = new struct ivl_expr_s();
      assert(cur);

      cur->type_  = IVL_EX_CONCAT;
      cur->value_ = net->expr_type();
      cur->net_type=0;
      cur->width_ = net->expr_width();
      cur->signed_ = net->has_sign() ? 1 : 0;
      cur->sized_ = 1;
      FILE_NAME(cur, net);

      cur->u_.concat_.rept  = net->repeat();
      cur->u_.concat_.parms = net->nparms();
      cur->u_.concat_.parm =
	    dll_procedure_new_array<ivl_expr_t>(net->nparms());

      for (unsigned idx = 0 ;  idx < net->nparms() ;  idx += 1) {
	    expr_ = 0;
	    net->parm(idx)->expr_scan(this);
	    assert(expr_);
	    cur->u_.concat_.parm[idx] = expr_;
      }

      expr_ = cur;
}

void dll_target::expr_const(const NetEConst*net)
{
      assert(expr_ == 0);

      expr_ = new struct ivl_expr_s();
      expr_->value_= net->expr_type();
      expr_->net_type=net->net_type();
      FILE_NAME(expr_, net);

      if (net->value().is_string()) {
	    expr_->type_ = IVL_EX_STRING;
	    expr_->width_= net->expr_width();
	    std::string text = net->value().as_string();
	      /* IEEE 1800-2023 6.16: a string literal converted to the string
		 type drops every "\0" character, and "" is the empty string.
		 A string-typed constant (a string parameter, say) still holds
		 the 8'h00 the literal "" has as a vector, which as_string()
		 escapes as \000 (a real backslash is \134, so the sequence is
		 unambiguous). Vector string literals keep their NUL bytes. */
	    if (net->expr_type() == IVL_VT_STRING) {
		  for (size_t pos ; (pos = text.find("\\000")) != std::string::npos ; ) {
			text.erase(pos, 4);
			if (expr_->width_ >= 8) expr_->width_ -= 8;
		  }
	    }
	    expr_->u_.string_.value_ = dll_procedure_strdup(text.c_str());

      } else {
	    verinum val = net->value();
	    unsigned idx;
	    char*bits;
	    expr_->type_ = IVL_EX_NUMBER;
	    expr_->width_= net->expr_width();
	    expr_->signed_ = net->has_sign()? 1 : 0;
	    expr_->sized_= net->has_width()? 1 : 0;
	    if (expr_->width_ == 1) {
		  expr_->u_.number_.bits_ = bits = one_bit_storage_(val.get(0));
	    } else {
		  expr_->u_.number_.bits_ = bits =
			static_cast<char*>(dll_procedure_malloc(expr_->width_));
		  for (idx = 0 ; idx < expr_->width_ ; idx += 1)
			switch (val.get(idx)) {
			    case verinum::V0:
			      bits[idx] = '0';
			      break;
			    case verinum::V1:
			      bits[idx] = '1';
			      break;
			    case verinum::Vx:
			      bits[idx] = 'x';
			      break;
			    case verinum::Vz:
			      bits[idx] = 'z';
			      break;
			    default:
			      assert(0);
			}
	    }

            if (expr_const_trace_enabled_()) {
                  fprintf(stderr,
                          "trace expr_const: file=%s line=%u expr_value=%d width=%u signed=%d as_ulong=%llu bits=",
                          net->get_file().str(), net->get_lineno(),
                          net->expr_type(), expr_->width_, expr_->signed_,
                          (unsigned long long)val.as_ulong64());
                  if (bits && expr_->width_)
                        fwrite(bits, 1, expr_->width_, stderr);
                  fprintf(stderr, "\n");
            }

      }
}

void dll_target::expr_param(const NetEConstParam*net)
{
      ivl_scope_t scop = find_scope(des_, net->scope());
      ivl_parameter_t par = scope_find_param(scop, net->name());

      if (par == 0) {
	    cerr << net->get_fileline() << ": internal error: "
		 << "Parameter " << net->name() << " missing from "
		 << ivl_scope_name(scop) << endl;
      }
      assert(par);
      expr_const(net);
      expr_->u_.string_.parameter = par;
}

void dll_target::expr_rparam(const NetECRealParam*net)
{
      ivl_scope_t scop = find_scope(des_, net->scope());
      ivl_parameter_t par = scope_find_param(scop, net->name());

      if (par == 0) {
	    cerr << net->get_fileline() << ": internal error: "
		 << "Parameter " << net->name() << " missing from "
		 << ivl_scope_name(scop) << endl;
      }
      assert(par);
      assert(par->value);
      expr_ = par->value;
}

void dll_target::expr_creal(const NetECReal*net)
{
      assert(expr_ == 0);
      expr_ = new struct ivl_expr_s();
      expr_->width_  = net->expr_width();
      expr_->signed_ = 1;
      expr_->sized_  = 1;
      expr_->type_ = IVL_EX_REALNUM;
      FILE_NAME(expr_, net);
      expr_->value_= IVL_VT_REAL;
      expr_->net_type=net->net_type();
      expr_->u_.real_.value = net->value().as_double();
}

void dll_target::expr_last(const NetELast*net)
{
      assert(expr_ == 0);
      ivl_expr_t expr = new struct ivl_expr_s();
      expr->type_   = IVL_EX_SFUNC;
      expr->value_  = IVL_VT_LOGIC;
      expr->width_  = 32;
      expr->signed_ = 1;
      expr->sized_  = 1;
      expr->net_type  = 0;
      FILE_NAME(expr, net);

      expr->u_.sfunc_.name_ = "$high";
	/* Synthetic calls have no NetESFunc source id. Give each one a
	   unique high-half id so VPI call-site sharing cannot merge two
	   different queue/select expressions. */
      static uint64_t synthetic_last_id = 0;
      expr->u_.sfunc_.source_id_ =
	    (uint64_t(1) << 63) | (++synthetic_last_id);

      ivl_signal_t sig = find_signal(net->sig());

      ivl_expr_t esig = new struct ivl_expr_s();
      esig->type_   = IVL_EX_SIGNAL;
      esig->value_  = IVL_VT_DARRAY;
      esig->net_type= sig->net_->net_type();
      esig->width_  = 1;
      esig->signed_ = sig->net_->net_type()->get_signed()? 1 : 0;
      FILE_NAME(esig, net);
      esig->u_.signal_.word = 0;
      esig->u_.signal_.sig = sig;

      expr->u_.sfunc_.parms = 1;
      expr->u_.sfunc_.parm = dll_procedure_new_array<ivl_expr_t>(1);
      expr->u_.sfunc_.parm[0] = esig;
      expr->u_.sfunc_.vif_methods = 0;
      expr->u_.sfunc_.vif_method = 0;
      expr->u_.sfunc_.vif_parm_default = 0;

      expr_ = expr;
}

void dll_target::expr_new(const NetENew*net)
{
      ivl_expr_t size = 0;
      ivl_expr_t init_val = 0;

      if (net->size_expr()) {
	    net->size_expr()->expr_scan(this);
	    size = expr_;
	    expr_ = 0;
      }

      if (net->init_expr()) {
	    net->init_expr()->expr_scan(this);
	    init_val = expr_;
	    expr_ = 0;
      }

      assert(expr_ == 0);
      expr_ = new struct ivl_expr_s();
      expr_->width_  = net->expr_width();
      expr_->signed_ = 0;
      expr_->sized_  = 1;
      expr_->type_   = IVL_EX_NEW;
      FILE_NAME(expr_, net);
      expr_->value_  = net->expr_type(); // May be IVL_VT_DARRAY or _CLASS
      expr_->net_type= net->net_type();
      expr_->u_.new_.size = size;
      expr_->u_.new_.init_val = init_val;
}

void dll_target::expr_null(const NetENull*net)
{
      assert(expr_ == 0);
      expr_ = new struct ivl_expr_s();
      expr_->width_  = net->expr_width();
      expr_->signed_ = 0;
      expr_->sized_  = 1;
      expr_->type_   = IVL_EX_NULL;
      FILE_NAME(expr_, net);
      expr_->value_  = IVL_VT_CLASS;
      expr_->net_type= 0;
}

void dll_target::unsupported_sampled_storage_(const LineInfo&loc)
{
      cerr << loc.get_fileline()
	   << ": sorry: $sampled does not support Preponed reads of this operand storage."
	   << endl;
      ++errors;
}

void dll_target::sample_signal_read_(const NetNet*signal, const LineInfo&loc)
{
      if (!sampled_operand_)
	    return;

      const verinum&clockvar = signal->attribute(
	    perm_string::literal("_ivl_clockvar_input"));
      if (clockvar.is_string()) {
	    if (clockvar.as_string() != "1step") {
		  cerr << loc.get_fileline() << ": error: Clocking-block input in "
		       << "$sampled must use #1step input skew (IEEE 1800-2017/2023 "
		       << "16.5.1)." << endl;
		  ++errors;
	    }
	    return;
      }

      ivl_lifetime_t lifetime = signal->lifetime_override();
      if (signal->port_type() == NetNet::PREF) {
	    unsupported_sampled_storage_(loc);
	    return;
      }
      if (lifetime == IVL_VLT_AUTOMATIC
	  || (lifetime == IVL_VLT_INHERITED && signal->scope()->is_auto())
	  || signal->attribute(perm_string::literal("_ivl_active_free_checker_var"))
	     != verinum())
	    return;

      if (expr_->type_ != IVL_EX_SIGNAL
	  || (expr_->value_ != IVL_VT_LOGIC && expr_->value_ != IVL_VT_BOOL
	      && (expr_->value_ != IVL_VT_REAL || signal->unpacked_dimensions()))) {
	    unsupported_sampled_storage_(loc);
	    return;
      }

      /* Keep sampled reads out of ordinary signal fast paths in the target,
	 including direct VPI argument handles and select/index opcodes. */
      ivl_expr_t operand = expr_;
      expr_ = new struct ivl_expr_s();
      expr_->type_ = IVL_EX_SFUNC;
      expr_->value_ = operand->value_;
      expr_->net_type = signal->net_type();
      expr_->width_ = operand->width_;
      expr_->signed_ = operand->signed_;
      expr_->sized_ = operand->sized_;
      FILE_NAME(expr_, &loc);
      expr_->u_.sfunc_.name_ = "$ivl_sampled_read";
      expr_->u_.sfunc_.parms = 1;
      expr_->u_.sfunc_.parm = dll_procedure_new_array<ivl_expr_t>(1);
      expr_->u_.sfunc_.parm[0] = operand;
}

void dll_target::expr_property(const NetEProperty*net)
{
	/* A statically bound interface/modport member is represented as a
	   property while processes elaborate, before the containing module's
	   interface ports are connected. By target export the binding is known,
	   so expose the concrete member as an ordinary signal expression. This
	   lets all signal-only backends, including %hist/on and
	   %load/preponed, use the exact interface-instance storage. Runtime
	   selections and ordinary class properties remain IVL_EX_PROPERTY. */
      const NetExpr*word_index = net->get_index();
      if (!word_index || sampled_operand_) {
	    NetNet*member = net->resolve_interface_member_signal();
	    if (member && (!word_index || member->unpacked_dimensions())) {
		  ivl_signal_t sig = find_signal(member);
		  assert(expr_ == 0);
		  ivl_expr_t word = nullptr;
		  if (word_index) {
			word_index->expr_scan(this);
			word = expr_;
		  }
		  expr_ = new struct ivl_expr_s();
		  expr_->type_ = IVL_EX_SIGNAL;
		  expr_->value_ = net->expr_type();
		  expr_->net_type = 0;
		  expr_->width_ = net->expr_width();
		  expr_->signed_ = net->has_sign() ? 1 : 0;
		  expr_->sized_ = 1;
		  FILE_NAME(expr_, net);
		  expr_->u_.signal_.word = word;
		  expr_->u_.signal_.sig = sig;
		  if (!word && sig->net_->unpacked_dimensions() > 0) {
			expr_->type_ = IVL_EX_ARRAY;
			expr_->width_ = 0;
		  }
		  sample_signal_read_(member, *net);
		  return;
	    }
      }

      if (sampled_operand_)
	    unsupported_sampled_storage_(*net);

      ivl_expr_t base_expr = 0;
      ivl_expr_t index = 0;

      if (!net->get_sig()) {
	      /* Nested property: the base is an expression, not a signal.
		 Recursively export the base expression. */
	    const NetExpr*base = net->get_base();
	    assert(base);
	    base->expr_scan(this);
	    base_expr = expr_;
	    expr_ = 0;
      }

      if (const NetExpr*index_expr = net->get_index()) {
	    index_expr->expr_scan(this);
	    index = expr_;
	    expr_ = 0;
      }
      assert(expr_ == 0);
      expr_ = new struct ivl_expr_s();
      expr_->width_  = net->expr_width();
      expr_->signed_ = net->has_sign();
      expr_->sized_  = 1;
      expr_->type_   = IVL_EX_PROPERTY;
      FILE_NAME(expr_, net);
      expr_->value_  = net->expr_type();
      expr_->net_type= net->net_type();
      if (net->get_sig()) {
	    expr_->property_signal_ = 1;
	    expr_->u_.property_.source.sig = find_signal(net->get_sig());
      } else {
	    expr_->property_signal_ = 0;
	    expr_->u_.property_.source.base = base_expr;
      }
      expr_->u_.property_.prop_idx = net->property_idx();
      expr_->u_.property_.index = index;
}

void dll_target::expr_union_tag(const NetEUnionTag*net)
{
      net->value()->expr_scan(this);
      ivl_expr_t value = expr_;
      expr_ = 0;

      expr_ = new struct ivl_expr_s();
      expr_->width_ = net->expr_width();
      expr_->signed_ = 0;
      expr_->sized_ = 1;
      expr_->type_ = IVL_EX_UNION_TAG;
      expr_->value_ = IVL_VT_LOGIC;
      expr_->net_type = net->net_type();
      FILE_NAME(expr_, net);
      expr_->u_.union_tag_.value = value;
}

void dll_target::expr_event(const NetEEvent*net)
{
      assert(expr_ == 0);

      // An observer recipe is exported during the event pass and can
      // reference a named event whose declaring scope has not been visited.
      const NetEvent*ev = net->event();
      scope(ev->scope());
      event(ev);

      expr_ = new struct ivl_expr_s();

      expr_->type_ = IVL_EX_EVENT;
      FILE_NAME(expr_, net);
      expr_->value_= IVL_VT_VOID;
      expr_->net_type=0;

        /* Locate the event by name. Save the ivl_event_t in the
           expression so that the generator can find it easily. */
      ivl_scope_t ev_scope = lookup_scope_(ev->scope());
      ivl_scope_objects_s*objects = ev_scope->objects_();
      assert(objects);

      for (unsigned idx = 0 ; idx < objects->nevent_; idx += 1) {
            const char*ename = ivl_event_basename(objects->event_[idx]);
            if (strcmp(ev->name(), ename) == 0) {
                  expr_->u_.event_.event = objects->event_[idx];
                  break;
            }
      }
}

void dll_target::expr_sequence_ref(const NetESequenceRef*net)
{
      assert(expr_ == 0);

      expr_ = new struct ivl_expr_s();
      expr_->type_ = IVL_EX_SEQUENCE;
      FILE_NAME(expr_, net);
      expr_->value_ = IVL_VT_VOID;
      expr_->net_type = 0;
      expr_->u_.sequence_.scope = lookup_scope_(net->scope());
      expr_->u_.sequence_.index = net->index();
}

void dll_target::expr_property_ref(const NetEPropertyRef*net)
{
      assert(expr_ == 0);

      expr_ = new struct ivl_expr_s();
      expr_->type_ = IVL_EX_PROPERTY_REF;
      FILE_NAME(expr_, net);
      expr_->value_ = IVL_VT_VOID;
      expr_->net_type = 0;
      expr_->u_.property_ref_.scope = lookup_scope_(net->scope());
      expr_->u_.property_ref_.index = net->index();
}

void dll_target::expr_scope(const NetEScope*net)
{
      assert(expr_ == 0);

      expr_ = new struct ivl_expr_s();

      expr_->type_ = IVL_EX_SCOPE;
      FILE_NAME(expr_, net);
      expr_->value_= net->net_type() ? net->expr_type() : IVL_VT_VOID;
      expr_->net_type= net->net_type();
      expr_->u_.scope_.scope = lookup_scope_(net->scope());
      const auto&binds = net->vif_binds();
      expr_->u_.scope_.nbinds = binds.size();
      if (!binds.empty()) {
	    expr_->u_.scope_.bind_pid = new unsigned[binds.size()];
	    expr_->u_.scope_.bind_sig = new ivl_signal_t[binds.size()];
	    for (size_t idx = 0 ; idx < binds.size() ; idx += 1) {
		  expr_->u_.scope_.bind_pid[idx] = binds[idx].first;
		  expr_->u_.scope_.bind_sig[idx] = find_signal(binds[idx].second);
	    }
      }
}

void dll_target::expr_scopy(const NetEShallowCopy*net)
{
      assert(expr_ == 0);

      net->expr_scan_oper1(this);
      ivl_expr_t expr1 = expr_;
      expr_ = 0;

      net->expr_scan_oper2(this);
      ivl_expr_t expr2 = expr_;
      expr_ = 0;

      expr_ = new struct ivl_expr_s();
      expr_->type_ = IVL_EX_SHALLOWCOPY;
      FILE_NAME(expr_, net);
      expr_->value_ = net->expr_type();
      expr_->net_type = net->net_type();

      expr_->u_.shallow_.dest = expr1;
      expr_->u_.shallow_.src  = expr2;
}

void dll_target::expr_netenum(const NetENetenum*net)
{
      assert(expr_ == 0);

      expr_ = new struct ivl_expr_s();

      expr_->type_ = IVL_EX_ENUMTYPE;
      FILE_NAME(expr_, net);
      expr_->value_= IVL_VT_VOID;
      expr_->net_type=0;
      expr_->u_.enumtype_.type = net->netenum();
}

void dll_target::expr_select(const NetESelect*net)
{
      assert(expr_ == 0);

      net->sub_expr()->expr_scan(this);
      ivl_expr_t expr = expr_;

      expr_ = 0;
      if (net->select())
	    net->select()->expr_scan(this);

      ivl_expr_t base = expr_;

      ivl_expr_t src = 0;
      if (net->source_select()) {
	    expr_ = 0;
	    net->source_select()->expr_scan(this);
	    src = expr_;
      }

      expr_ = new struct ivl_expr_s();

      expr_->type_ = IVL_EX_SELECT;
      expr_->value_= net->expr_type();
      expr_->net_type=net->net_type();
      expr_->width_= net->expr_width();
      expr_->signed_ = net->has_sign()? 1 : 0;
      expr_->sized_= 1;
      FILE_NAME(expr_, net);

      expr_->u_.select_.sel_type_ = net->select_type();
      expr_->u_.select_.expr_ = expr;
      expr_->u_.select_.base_ = base;
      expr_->u_.select_.src_ = src;
      expr_->u_.select_.src_kind_ = src ? (net->source_select_is_bit() ? 1 : 2) : 0;
      expr_->u_.select_.explicit_cast_ = net->explicit_cast() ? 1 : 0;
      expr_->u_.select_.sign_cast_ = net->sign_cast() ? 1 : 0;
}

void dll_target::expr_sfunc(const NetESFunc*net)
{
      assert(expr_ == 0);

      const char*name = net->name();
      const bool sample = strcmp(name, "$ivl_sampled") == 0;
      const bool current = strcmp(name, "$ivl_sampled_current") == 0;
      const bool outer_sample = sampled_operand_;
      if (sample || current) {
	    sampled_operand_ = sample;
	    net->parm(0)->expr_scan(this);
	    sampled_operand_ = outer_sample;
	    expr_->signed_ = net->has_sign();
	    if (net->net_type())
		  expr_->net_type = net->net_type();
	    return;
      }

      ivl_expr_t expr = new struct ivl_expr_s();

      expr->type_ = IVL_EX_SFUNC;
      expr->value_= net->expr_type();
      expr->net_type=net->net_type();
      expr->width_= net->expr_width();
      expr->signed_ = net->has_sign()? 1 : 0;
      expr->sized_= 1;
      FILE_NAME(expr, net);
	/* system function names are lex_strings strings. */
      expr->u_.sfunc_.name_ = net->name();
      expr->u_.sfunc_.source_id_ = net->vpi_source_id();

      unsigned cnt = net->nparms();
      expr->u_.sfunc_.parms = cnt;
      expr->u_.sfunc_.parm = dll_procedure_new_array<ivl_expr_t>(cnt);

	/* Preserve the exact concrete interface-function candidates selected by
	 * the frontend. The scope records are Design-owned and already exist by
	 * expression export time; the procedure arena owns only this pointer
	 * array. */
      unsigned vif_methods = net->vif_method_count();
      expr->u_.sfunc_.vif_methods = vif_methods;
      expr->u_.sfunc_.vif_method = vif_methods
	    ? dll_procedure_new_array<ivl_scope_t>(vif_methods) : 0;
      expr->u_.sfunc_.vif_parm_default = vif_methods && cnt
	    ? dll_procedure_new_array<unsigned char>(cnt) : 0;
      expr->u_.sfunc_.ref_lval = 0;
      expr->u_.sfunc_.ref_lval2 = 0;
      expr->u_.sfunc_.ref_lvals = 0;
      expr->u_.sfunc_.ref_lval_count = 0;
      for (unsigned idx = 0 ; idx < cnt ; idx += 1)
	    if (expr->u_.sfunc_.vif_parm_default)
	          expr->u_.sfunc_.vif_parm_default[idx] =
		        net->vif_parm_is_default(idx) ? 1 : 0;
      for (unsigned idx = 0 ; idx < vif_methods ; idx += 1) {
	    const NetScope*method = net->vif_method(idx);
	    assert(method);
	    assert(method->type() == NetScope::FUNC);
	    expr->u_.sfunc_.vif_method[idx] = lookup_scope_(method);
	    assert(expr->u_.sfunc_.vif_method[idx]);
      }

      /* make up the parameter expressions. */
      if (strcmp(name, "$ivl_clocking_sample") == 0
	  || strncmp(name, "$ivl_event_method$triggered", 27) == 0
	  || strcmp(name, "$ivl_class_event_method$triggered") == 0)
	    sampled_operand_ = false;
      for (unsigned idx = 0 ;  idx < cnt ;  idx += 1) {
	    if (net->parm(idx))
		  net->parm(idx)->expr_scan(this);
	    expr->u_.sfunc_.parm[idx] = expr_;
	    expr_ = 0;
      }
      sampled_operand_ = outer_sample;

      if (net->ref_output()) {
	    unsigned count = 0;
	    for (const NetAssign_*cur = net->ref_output(); cur; cur = cur->more)
	          count += 1;
	    expr->u_.sfunc_.ref_lvals =
	          dll_procedure_new_array<ivl_lval_t>(count);
	    expr->u_.sfunc_.ref_lval_count = count;
	    unsigned idx = 0;
	    for (const NetAssign_*cur = net->ref_output(); cur;
	         cur = cur->more, idx += 1) {
	          expr->u_.sfunc_.ref_lvals[idx] =
	                dll_procedure_new<struct ivl_lval_s>();
	          make_single_lval_(net, expr->u_.sfunc_.ref_lvals[idx], cur);
	    }
	    expr->u_.sfunc_.ref_lval =
		  dll_procedure_new<struct ivl_lval_s>();
	    make_single_lval_(net, expr->u_.sfunc_.ref_lval,
			      net->ref_output());
      }
      if (net->ref_output2()) {
	    expr->u_.sfunc_.ref_lval2 =
		  dll_procedure_new<struct ivl_lval_s>();
	    make_single_lval_(net, expr->u_.sfunc_.ref_lval2,
			      net->ref_output2());
      }

      expr_ = expr;
}

void dll_target::expr_ternary(const NetETernary*net)
{
      assert(expr_ == 0);

      ivl_expr_t expr = new struct ivl_expr_s();

      expr->type_  = IVL_EX_TERNARY;
      expr->value_= net->expr_type();
      expr->net_type = (net->net_type() == &netreal_t::type_shortreal)
	    ? net->net_type() : 0;
      expr->width_ = net->expr_width();
      expr->signed_ = net->has_sign()? 1 : 0;
      expr->sized_ = 1;
      FILE_NAME(expr, net);

      net->cond_expr()->expr_scan(this);
      assert(expr_);
      expr->u_.ternary_.cond = expr_;
      expr_ = 0;

      net->true_expr()->expr_scan(this);
      assert(expr_);
      expr->u_.ternary_.true_e = expr_;
      expr_ = 0;

      net->false_expr()->expr_scan(this);
      assert(expr_);
      expr->u_.ternary_.false_e = expr_;

      expr_ = expr;
}

void dll_target::expr_signal(const NetESignal*net)
{
      ivl_signal_t sig = find_signal(net->sig());

      assert(expr_ == 0);

	/* If there is a word expression, generate it. */
      ivl_expr_t word_expr = 0;
      if (const NetExpr*word = net->word_index()) {
	    word->expr_scan(this);
	    assert(expr_);
	    word_expr = expr_;
	    expr_ = 0;
      }

      expr_ = new struct ivl_expr_s();

      expr_->type_ = IVL_EX_SIGNAL;
      expr_->value_= net->expr_type();
      expr_->net_type=0;
      expr_->width_= net->expr_width();
      expr_->signed_ = net->has_sign()? 1 : 0;
      expr_->sized_= 1;
      FILE_NAME(expr_, net);
      expr_->u_.signal_.word = word_expr;
      expr_->u_.signal_.sig = sig;

	/* Make account for the special case that this is a reference
	   to an array as a whole. We detect this case by noting that
	   this is an array (more than 0 array dimensions) and that
	   there is no word select expression. For this case, we have
	   an IVL_EX_ARRAY expression instead of a SIGNAL expression. */
      if (sig->net_->unpacked_dimensions() > 0 && word_expr == 0) {
	    expr_->type_ = IVL_EX_ARRAY;
	    expr_->width_ = 0; // Doesn't make much sense for arrays.
      }
      sample_signal_read_(net->sig(), *net);
}


void dll_target::expr_ufunc(const NetEUFunc*net)
{
      assert(expr_ == 0);

      ivl_expr_t expr = new struct ivl_expr_s();

      expr->type_ = IVL_EX_UFUNC;
      expr->value_= net->expr_type();
      expr->net_type=net->net_type();
      expr->width_= net->expr_width();
      expr->signed_ = net->has_sign()? 1 : 0;
      expr->sized_= 1;
      expr->super_call_ = net->super_call() ? 1 : 0;
      FILE_NAME(expr, net);

      // Observer expressions are exported during the scope/event pass.
      // Materialize the callee record before storing its target reference.
      scope(net->func());
      expr->u_.ufunc_.def = lookup_scope_(net->func());
      if (expr->u_.ufunc_.def == 0) {
	    cerr << net->get_fileline() << ": internal error: "
		 << "dll_target::expr_ufunc: "
		 << "Unable to match scope " << scope_path(net->func()) << endl;
      }
      ivl_assert(*net, expr->u_.ufunc_.def);
      ivl_assert(*net, expr->u_.ufunc_.def->type_ == IVL_SCT_FUNCTION);

      unsigned cnt = net->parm_count();
      expr->u_.ufunc_.parms = cnt;
      expr->u_.ufunc_.parm = dll_procedure_new_array<ivl_expr_t>(cnt);

      /* A writable alias or inout argument needs both a sampled value
	 and an l-value for writeback. This lowering only supports input
	 sampling, so diagnose calls requiring both. */
      const bool outer_sample = sampled_operand_;
      const NetFuncDef*def = net->func()->func_def();
      for (unsigned idx = 0 ;  idx < cnt ;  idx += 1) {
	    const NetExpr*parm = net->parm(idx);
	    if (parm == 0) {
		  expr->u_.ufunc_.parm[idx] = expr_from_value_(verinum(uint64_t(0), 1));
		  continue;
	    }
	    if (outer_sample && def && idx < def->port_count()) {
		  const NetNet*formal = def->port(idx);
		  if (formal->port_type() == NetNet::PINOUT
		      || (formal->port_type() == NetNet::PREF && !formal->get_const())) {
			unsupported_sampled_storage_(*parm);
			sampled_operand_ = false;
		  } else if (formal->port_type() == NetNet::POUTPUT) {
			sampled_operand_ = false;
		  }
	    }
	    parm->expr_scan(this);
	    sampled_operand_ = outer_sample;
	    assert(expr_);
	    expr->u_.ufunc_.parm[idx] = expr_;
	    expr_ = 0;
      }

      expr_ = expr;
}

void dll_target::expr_unary(const NetEUnary*net)
{
      assert(expr_ == 0);

      net->expr()->expr_scan(this);
      assert(expr_);

      ivl_expr_t sub = expr_;

      expr_ = new struct ivl_expr_s();
      expr_->type_ = IVL_EX_UNARY;
      expr_->value_= net->expr_type();
      expr_->net_type= net->net_type();
      expr_->width_ = net->expr_width();
      expr_->signed_ = net->has_sign()? 1 : 0;
      expr_->sized_ = 1;
      FILE_NAME(expr_, net);
      expr_->u_.unary_.op_ = net->op();
      expr_->u_.unary_.two_state_part_incdec_ = net->two_state_part_incdec();
      expr_->u_.unary_.sub_ = sub;
}
