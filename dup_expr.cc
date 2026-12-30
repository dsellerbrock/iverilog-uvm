/*
 * Copyright (c) 1999-2021 Stephen Williams (steve@icarus.com)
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

# include  "netlist.h"
# include  <cassert>
# include  <cstdlib>
# include  "ivl_assert.h"

using namespace std;

NetEAccess* NetEAccess::dup_expr() const
{
      NetEAccess*tmp = new NetEAccess(branch_, nature_);
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEArrayPattern*NetEArrayPattern::dup_expr() const
{
      vector<NetExpr*>tmp (items_.size());
      for (size_t idx = 0 ; idx < tmp.size() ; idx += 1)
	    tmp[idx] = items_[idx]->dup_expr();

      NetEArrayPattern*res = new NetEArrayPattern(net_type(), tmp);
      res->union_active_member(union_active_member());
      if (condition_) {
	    NetExpr*cond = condition_->dup_expr();
	    NetEArrayPattern*true_pattern = true_pattern_->dup_expr();
	    NetEArrayPattern*false_pattern = false_pattern_->dup_expr();
	    res->set_conditional(cond, true_pattern, false_pattern);
      }
      res->set_line(*this);
      return res;
}

NetEArraySlice*NetEArraySlice::dup_expr() const
{
      NetEArraySlice*res = new NetEArraySlice(signal_, slice_type_,
					      canonical_base_, count_,
					      selected_range_);
      res->set_line(*this);
      return res;
}

NetEBinary* NetEBinary::dup_expr() const
{
      ivl_assert(*this, 0);
      return 0;
}

NetEBAdd* NetEBAdd::dup_expr() const
{
      NetEBAdd*tmp = new NetEBAdd(op_, left_->dup_expr(), right_->dup_expr(),
                                  expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_net_type(net_type());
      tmp->set_line(*this);
      return tmp;
}

NetEBBits* NetEBBits::dup_expr() const
{
      NetEBBits*tmp = new NetEBBits(op_, left_->dup_expr(), right_->dup_expr(),
                                    expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEBComp* NetEBComp::dup_expr() const
{
      NetEBComp*tmp = new NetEBComp(op_, left_->dup_expr(), right_->dup_expr());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEBDiv* NetEBDiv::dup_expr() const
{
      NetEBDiv*tmp = new NetEBDiv(op_, left_->dup_expr(), right_->dup_expr(),
                                  expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_net_type(net_type());
      tmp->set_line(*this);
      return tmp;
}

NetEBLogic* NetEBLogic::dup_expr() const
{
      NetEBLogic*tmp = new NetEBLogic(op_, left_->dup_expr(), right_->dup_expr());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEBMult* NetEBMult::dup_expr() const
{
      NetEBMult*tmp = new NetEBMult(op_, left_->dup_expr(), right_->dup_expr(),
                                    expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_net_type(net_type());
      tmp->set_line(*this);
      return tmp;
}

NetEBPow* NetEBPow::dup_expr() const
{
      NetEBPow*tmp = new NetEBPow(op_, left_->dup_expr(), right_->dup_expr(),
                                  expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_net_type(net_type());
      tmp->set_line(*this);
      return tmp;
}

NetEBShift* NetEBShift::dup_expr() const
{
      NetEBShift*tmp = new NetEBShift(op_, left_->dup_expr(), right_->dup_expr(),
                                      expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEConcat* NetEConcat::dup_expr() const
{
      NetEConcat*dup = new NetEConcat(parms_.size(), repeat_, expr_type_);
      ivl_assert(*this, dup);
      dup->set_line(*this);
      for (unsigned idx = 0 ;  idx < parms_.size() ;  idx += 1)
	    if (parms_[idx]) {
		  NetExpr*tmp = parms_[idx]->dup_expr();
                  ivl_assert(*this, tmp);
		  dup->parms_[idx] = tmp;
	    }

      dup->expr_width(expr_width());

      return dup;
}

NetEConst* NetEConst::dup_expr() const
{
      NetEConst*tmp = new NetEConst(value_);
      ivl_assert(*this, tmp);
      tmp->mark_unbounded(is_unbounded());
      tmp->set_line(*this);
      tmp->inherit_deferred_type_parameter_stub(*this);
      return tmp;
}

NetEConstEnum* NetEConstEnum::dup_expr() const
{
      NetEConstEnum*tmp = new NetEConstEnum(name_, enumeration(), value());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      tmp->inherit_deferred_type_parameter_stub(*this);
      return tmp;
}

NetEConstParam* NetEConstParam::dup_expr() const
{
      NetEConstParam*tmp = new NetEConstParam(scope_, name_, value(),
                                              is_unbounded());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetECReal* NetECReal::dup_expr() const
{
      NetECReal*tmp = new NetECReal(value_);
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      tmp->set_result_net_type(net_type());
      return tmp;
}

NetECString* NetECString::dup_expr() const
{
      NetECString*tmp = new NetECString(value());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetECRealParam* NetECRealParam::dup_expr() const
{
      NetECRealParam*tmp = new NetECRealParam(scope_, name_, value());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      tmp->set_result_net_type(net_type());
      return tmp;
}

NetEEvent* NetEEvent::dup_expr() const
{
      NetEEvent*tmp = new NetEEvent(event_);
      tmp->set_line(*this);
      return tmp;
}

NetESequenceRef* NetESequenceRef::dup_expr() const
{
      NetESequenceRef*tmp = new NetESequenceRef(scope_, index_);
      tmp->set_line(*this);
      return tmp;
}

NetELast* NetELast::dup_expr() const
{
      NetELast*tmp = new NetELast(sig_);
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetENetenum* NetENetenum::dup_expr() const
{
      NetENetenum*tmp = new NetENetenum(netenum_);
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetENew* NetENew::dup_expr() const
{
      NetExpr*size = size_ ? size_->dup_expr() : 0;
      NetExpr*init_val = init_val_ ? init_val_->dup_expr() : 0;
      NetENew*tmp = new NetENew(net_type(), size, init_val);
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetENull* NetENull::dup_expr() const
{
      NetENull*tmp = new NetENull(net_type());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEPropertyRef* NetEPropertyRef::dup_expr() const
{
      NetEPropertyRef*tmp = new NetEPropertyRef(scope_, index_);
      tmp->set_line(*this);
      return tmp;
}

NetEProperty* NetEProperty::dup_expr() const
{
      NetEProperty*tmp = 0;
      if (get_base()) {
	    tmp = new NetEProperty(get_base()->dup_expr(), property_idx(),
				   get_index()? get_index()->dup_expr() : 0);
      } else {
	    tmp = new NetEProperty(const_cast<NetNet*>(get_sig()), property_idx(),
				   get_index()? get_index()->dup_expr() : 0);
      }
      ivl_assert(*this, tmp);
      tmp->cast_signed(has_sign());
      tmp->set_line(*this);
      return tmp;
}

NetEUnionTag* NetEUnionTag::dup_expr() const
{
      NetEUnionTag*res = new NetEUnionTag(value_->dup_expr());
      res->set_line(*this);
      return res;
}

NetEScope* NetEScope::dup_expr() const
{
      NetEScope*tmp = new NetEScope(const_cast<NetScope*>(scope()), net_type());
      tmp->set_line(*this);
      for (const auto&bind : vif_binds_)
	    tmp->add_vif_bind(bind.first, bind.second);
      return tmp;
}

NetESelect* NetESelect::dup_expr() const
{
	/* A select built with a net_type -- an element of a container,
	   as opposed to a bit/part select of a vector -- has to keep it.
	   Duplicating through the sel_type_ constructor silently dropped
	   it, so the COPY reported no type at all, and anything that
	   asked the copy what it was got nothing: foreach over a
	   three-deep container elaborated its first two levels and then
	   quietly produced no loop at all for the third, because the
	   element-expression builder could not see a container type on
	   the duplicate. Zero iterations, no diagnostic. */
      NetESelect*tmp = net_type()
	    ? new NetESelect(expr_->dup_expr(),
			     base_? base_->dup_expr() : 0,
			     expr_width(), net_type(), sel_type_)
	    : new NetESelect(expr_->dup_expr(),
			     base_? base_->dup_expr() : 0,
			     expr_width(), sel_type_);
      ivl_assert(*this, tmp);
      if (source_select_)
	    tmp->set_source_select(source_select_->dup_expr(),
				   source_select_is_bit_);
      if (sign_cast_)
	    tmp->set_explicit_sign_cast(net_type());
      else if (explicit_cast_)
	    tmp->set_explicit_cast();
      tmp->cast_signed(has_sign());
      tmp->set_line(*this);
      tmp->inherit_deferred_type_parameter_stub(*this);
      return tmp;
}

NetESFunc* NetESFunc::dup_expr() const
{
      NetESFunc*tmp = new NetESFunc(name_, type_, expr_width(), nparms(),
				   is_overridden_);
      ivl_assert(*this, tmp);
      tmp->vpi_source_id_ = vpi_source_id_;
	/* The scalar constructor preserves override metadata. Restore the
	 * separately carried aggregate/container result type as well. */
      if (net_type())
	    tmp->set_net_type(net_type());

      tmp->cast_signed(has_sign());
      for (unsigned idx = 0 ; idx < vif_method_count() ; idx += 1)
	    tmp->add_vif_method(
		  const_cast<NetScope*>(vif_method(idx)));
      for (unsigned idx = 0 ;  idx < nparms() ;  idx += 1) {
	    if (parm(idx))
		  tmp->parm(idx, parm(idx)->dup_expr());
	    if (vif_parm_is_default(idx))
	          tmp->mark_vif_parm_default(idx);
      }
      if (ref_output())
	    tmp->set_ref_output(ref_output()->dup_lval());
      if (ref_output2())
	    tmp->set_ref_output2(ref_output2()->dup_lval());

      tmp->set_line(*this);
      return tmp;
}

NetEAssignExpr* NetEAssignExpr::dup_expr() const
{
      NetEAssignExpr*tmp = new NetEAssignExpr(name(), expr_type(),
                                               expr_width(), reads_left_);
      tmp->cast_signed(has_sign());
      for (unsigned idx = 0 ; idx < nparms() ; idx += 1) {
            ivl_assert(*this, parm(idx));
            tmp->parm(idx, parm(idx)->dup_expr());
      }
      if (ref_output())
	tmp->set_ref_output(ref_output()->dup_lval());
      tmp->set_line(*this);
      return tmp;
}

NetEShallowCopy* NetEShallowCopy::dup_expr() const
{
      NetEShallowCopy*tmp = new NetEShallowCopy(arg1_->dup_expr(),
						arg2_->dup_expr());
      ivl_assert(*this, tmp);
      tmp->set_net_type(net_type());
      tmp->set_line(*this);
      return tmp;
}

NetESignal* NetESignal::dup_expr() const
{
	// A caller can replace the word index in the copy.
      NetESignal*tmp = new NetESignal(net_, word_ ? word_->dup_expr() : 0);
      ivl_assert(*this, tmp);
	/* The two-argument constructor interprets a null word index as a
	   whole-array reference and therefore takes its type from
	   net_->array_type(). That is correct when the original expression was
	   a whole array, but a scalar class handle also has word_ == nullptr and
	   no array_type(). In that case duplication silently erased the class
	   type; duplicating `this.property' subsequently erased the property's
	   container type as well. Preserve the exact elaborated expression type,
	   just as the other expression duplicators do. */
      if (net_type() != tmp->net_type())
	    tmp->set_net_type(net_type());
      tmp->expr_width(expr_width());
      tmp->cast_signed(has_sign());
      tmp->set_line(*this);
      return tmp;
}

NetETernary* NetETernary::dup_expr() const
{
      NetETernary*tmp = new NetETernary(cond_->dup_expr(),
					true_val_->dup_expr(),
					false_val_->dup_expr(),
                                        expr_width(),
                                        has_sign(), net_type());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEUFunc* NetEUFunc::dup_expr() const
{
      NetEUFunc*tmp;
      vector<NetExpr*> tmp_parms (parms_.size());

      for (unsigned idx = 0 ;  idx < tmp_parms.size() ;  idx += 1) {
	    ivl_assert(*this, parms_[idx]);
	    tmp_parms[idx] = parms_[idx]->dup_expr();
      }

      tmp = new NetEUFunc(scope_, func_, result_sig_->dup_expr(), tmp_parms,
                          need_const_, super_call_);

      ivl_assert(*this, tmp);
	// The constructor derives the type from the result signal, but
	// elaboration may have upgraded the original expression's type
	// (e.g. string-returning functions). Copy the CURRENT type so
	// lowerings that duplicate calls (inside, dist, range compares)
	// keep the same typing as the original — otherwise a string
	// call in `f() inside {"a","b"}` compiles to a vec4 compare
	// against a string-stack result and reads garbage.
      if (net_type() && net_type() != tmp->net_type())
	    tmp->set_net_type(net_type());
      tmp->set_line(*this);
      return tmp;
}

NetEUBits* NetEUBits::dup_expr() const
{
      NetEUBits*tmp = new NetEUBits(op_, expr_->dup_expr(), expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetEUnary* NetEUnary::dup_expr() const
{
      NetEUnary*tmp = new NetEUnary(op_, expr_->dup_expr(), expr_width(), has_sign());
      ivl_assert(*this, tmp);
      tmp->set_net_type(net_type());
      tmp->two_state_part_incdec(two_state_part_incdec());
      if (incdec_lval_)
	    tmp->set_incdec_lval(incdec_lval_->dup_lval());
      tmp->set_line(*this);
      return tmp;
}

NetEUReduce* NetEUReduce::dup_expr() const
{
      NetEUReduce*tmp = new NetEUReduce(op_, expr_->dup_expr(),
                                       explicit_reduction_);
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}

NetECast* NetECast::dup_expr() const
{
      NetECast*tmp = new NetECast(op_, expr_->dup_expr(), expr_width(),
				     has_sign(), net_type());
      ivl_assert(*this, tmp);
      tmp->set_line(*this);
      return tmp;
}
