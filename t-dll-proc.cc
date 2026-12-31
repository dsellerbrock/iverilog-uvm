/*
 * Copyright (c) 2000-2026 Stephen Williams (steve@icarus.com)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version.will need a Picture Elements Binary Software
 *    License.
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
# include  "target.h"
# include  "ivl_target.h"
# include  "compiler.h"
# include  "t-dll.h"
# include  "netclass.h"
# include  "netdarray.h"
# include  "netparray.h"
# include  "netqueue.h"
# include  <cstdlib>
# include  "ivl_alloc.h"
# include  "ivl_assert.h"

static ivl_statement_t find_stmt_by_origin_(ivl_statement_t stmt,
					    const void*origin)
{
      if (!stmt || !origin)
	return 0;
      if (stmt->origin_ == origin)
	return stmt;
      ivl_statement_t found = 0;
      switch (stmt->type_) {
	  case IVL_ST_BLOCK:
	  case IVL_ST_FORK:
	  case IVL_ST_FORK_JOIN_ANY:
	  case IVL_ST_FORK_JOIN_NONE:
	    for (unsigned idx = 0 ; idx < stmt->u_.block_.nstmt_ ; idx += 1)
		  if ((found = find_stmt_by_origin_(
				 stmt->u_.block_.stmt_ + idx, origin))) return found;
	    break;
	  case IVL_ST_CONDIT:
	    for (unsigned idx = 0 ; idx < 2 ; idx += 1)
		  if ((found = find_stmt_by_origin_(
				 stmt->u_.condit_.stmt_ + idx, origin))) return found;
	    break;
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    for (unsigned idx = 0 ; idx < stmt->u_.case_.ncase ; idx += 1)
		  if ((found = find_stmt_by_origin_(
				 stmt->u_.case_.case_st + idx, origin))) return found;
	    break;
	  case IVL_ST_DELAY:
	    return find_stmt_by_origin_(stmt->u_.delay_.stmt_, origin);
	  case IVL_ST_DELAYX:
	    return find_stmt_by_origin_(stmt->u_.delayx_.stmt_, origin);
	  case IVL_ST_FOREVER:
	    return find_stmt_by_origin_(stmt->u_.forever_.stmt_, origin);
	  case IVL_ST_FORLOOP:
	    if ((found = find_stmt_by_origin_(stmt->u_.forloop_.init_stmt,
					      origin))) return found;
	    if ((found = find_stmt_by_origin_(stmt->u_.forloop_.stmt,
					      origin))) return found;
	    return find_stmt_by_origin_(stmt->u_.forloop_.step, origin);
	  case IVL_ST_WHILE:
	  case IVL_ST_REPEAT:
	  case IVL_ST_DO_WHILE:
	    return find_stmt_by_origin_(stmt->u_.while_.stmt_, origin);
	  case IVL_ST_WAIT:
	    if (stmt->u_.wait_.source_wait || stmt->u_.wait_.source_event_control) {
		  if ((found = find_stmt_by_origin_(stmt->u_.wait_.stmt_,
						 origin))) return found;
		  return find_stmt_by_origin_(stmt->u_.wait_.failure_stmt_,
					      origin);
	    }
	    if ((found = find_stmt_by_origin_(stmt->u_.wait_.stmt_, origin)))
		  return found;
	    return find_stmt_by_origin_(stmt->u_.wait_.failure_stmt_, origin);
	  case IVL_ST_TRIGGER_OBJ:
	  case IVL_ST_NB_TRIGGER_OBJ:
	  case IVL_ST_WAIT_OBJ:
	    return find_stmt_by_origin_(stmt->u_.evobj_.stmt_, origin);
	  case IVL_ST_TRIGGER_ARR:
	  case IVL_ST_NB_TRIGGER_ARR:
	  case IVL_ST_WAIT_ARR:
	    return find_stmt_by_origin_(stmt->u_.evarr_.stmt_, origin);
	  default:
	    break;
      }
      return 0;
}

bool dll_target::process(const NetProcTop*net)
{
      bool rc_flag = true;
      const bool streaming = streaming_processes();
      if (streaming)
	    dll_procedure_begin();

      ivl_process_t obj = new struct ivl_process_s();

      obj->type_ = net->type();
      obj->source_type_ = net->source_type();
      obj->analog_flag = 0;

      FILE_NAME(obj, net);

	/* Save the scope of the process. */
      obj->scope_ = lookup_scope_(net->scope());

      obj->nattr = net->attr_cnt();
      obj->attr = fill_in_attributes(net);

	/* This little bit causes the process to be completely
	   generated so that it can be passed to the DLL. The
	   stmt_cur_ member is used to hold a pointer to the current
	   statement in progress, and the emit_proc() method fills in
	   that object.

	   We know a few things about the current statement: we are
	   not in the middle of one, and when we are done, we have our
	   statement back. The asserts check these conditions. */

      assert(stmt_cur_ == 0);
      stmt_cur_ = new struct ivl_statement_s();
      rc_flag = net->statement()->emit_proc(this) && rc_flag;

      assert(stmt_cur_);
      obj->stmt_ = stmt_cur_;
      if (const NetProc*source = net->vpi_source_root()) {
	    const void*origin = dynamic_cast<const LineInfo*>(source);
	    ivl_statement_t root = find_stmt_by_origin_(obj->stmt_, origin);
	    if (root) {
		  obj->vpi_source_stmt_ = root;
		  root->vpi_source_begin_wrappers_ =
			source->vpi_source_begin_wrappers();
	    }
      }
      stmt_cur_ = 0;

	/* Incremental targets consume the graph synchronously while its arena is
	 * active. Historical targets retain it on the design list. */
      if (streaming) {
	    if (rc_flag)
		  rc_flag = stream_process(obj) && rc_flag;
	    dll_procedure_reset();
      } else {
	    obj->next_ = des_.threads_;
	    des_.threads_ = obj;
      }

      return rc_flag;
}

void dll_target::task_def(const NetScope*net)
{
      ivl_scope_t scop = lookup_scope_(net);
      const NetTaskDef*def = net->task_def();

	ivl_scope_proc_s*proc = scop->proc_();
      if (proc && proc->def)
	    return;

      if (def == 0 || def->proc() == 0)
	    return;
      assert(stmt_cur_ == 0);
      stmt_cur_ = new struct ivl_statement_s();
      def->proc()->emit_proc(this);

      assert(stmt_cur_);
	proc = scop->ensure_proc_();
      proc->def = stmt_cur_;
      stmt_cur_ = 0;

      proc->ports = def->port_count();
      if (proc->ports > 0) {
	    proc->u_.port =
		  dll_procedure_new_array<ivl_signal_t>(proc->ports);
	    for (unsigned idx = 0 ;  idx < proc->ports ;  idx += 1)
		  proc->u_.port[idx] = find_signal(def->port(idx));
      }

}

bool dll_target::func_def(const NetScope*net)
{
      ivl_scope_t scop = lookup_scope_(net);
      const NetFuncDef*def = net->func_def();

	ivl_scope_proc_s*proc = scop->proc_();
      if (proc && proc->def)
	    return true;

      if (def == 0 || def->proc() == 0)
	    return true;
      assert(stmt_cur_ == 0);
      stmt_cur_ = new struct ivl_statement_s();
      def->proc()->emit_proc(this);

      assert(stmt_cur_);
	proc = scop->ensure_proc_();
      proc->def = stmt_cur_;
      stmt_cur_ = 0;

      proc->ports = def->port_count() + 1;
      proc->u_.port = dll_procedure_new_array<ivl_signal_t>(proc->ports);
      for (unsigned idx = 1 ;  idx < proc->ports ;  idx += 1)
	    proc->u_.port[idx] = find_signal(def->port(idx-1));

	/* FIXME: the ivl_target API expects port-0 to be the output
	   port. This assumes that the return value is a signal, which
	   is *not* correct. Someday, I'm going to have to change
	   this, but that will break code generators that use this
	   result. */
      if (const NetNet*ret_sig = def->return_sig())
	    proc->u_.port[0] = find_signal(ret_sig);
      else
	    proc->u_.port[0] = 0;

	/* If there is no return value, then this is a void function. */

      return true;

}

/*
 * This private function makes the assignment lvals for the various
 * kinds of assignment statements.
 */
static ivl_statement_assign_aux_s*ensure_assign_aux_(ivl_statement_t stmt)
{
      if (!stmt->u_.assign_.aux_)
	    stmt->u_.assign_.aux_ =
		  dll_procedure_new<ivl_statement_assign_aux_s>();
      return stmt->u_.assign_.aux_;
}

static ivl_type_t lval_property_type_(ivl_type_t owner, unsigned pidx)
{
      if (!owner)
            return 0;
      if (const netclass_t*class_type =
                dynamic_cast<const netclass_t*>(owner))
            return class_type->get_prop_type(pidx);
      if (const netstruct_t*struct_type =
                dynamic_cast<const netstruct_t*>(owner)) {
            const auto&members = struct_type->members();
            if (pidx < members.size())
                  return members[pidx].net_type;
      }
      return 0;
}

static ivl_type_t lval_element_type_(ivl_type_t type)
{
      if (const netdarray_t*darray = dynamic_cast<const netdarray_t*>(type))
            return darray->element_type();
      if (const netuarray_t*uarray = dynamic_cast<const netuarray_t*>(type))
            return uarray->element_type();
      return 0;
}

NetExpr* dll_target::make_lval_source_expr_(const NetAssign_*asn)
{
      if (!asn || asn->is_array_slice())
            return 0;

      NetExpr*base = 0;
      ivl_type_t owner_type = 0;
      bool word_used = false;
      bool root_direct = false;
      NetNet*root_sig = 0;

      if (asn->nest()) {
            base = make_lval_source_expr_(asn->nest());
            if (!base)
                  return 0;
            owner_type = asn->nest()->net_type();
      } else {
            NetNet*sig = asn->sig();
            if (!sig)
                  return 0;

            bool container = sig->darray_type() || sig->queue_type();
            bool fixed_array = sig->unpacked_dimensions() > 0
                  && sig->array_type() != 0;
            if (container) {
                  base = new NetESignal(sig);
                  owner_type = sig->net_type();
                  if (asn->get_property_idx() >= 0 && asn->word()) {
                        ivl_type_t elem_type = lval_element_type_(owner_type);
                        if (!elem_type) {
                              delete base;
                              return 0;
                        }
                        unsigned elem_width = elem_type->packed_width();
                        if (!elem_width) elem_width = 1;
                        base = new NetESelect(base, asn->word()->dup_expr(),
                                              elem_width, elem_type);
                        owner_type = elem_type;
                        word_used = true;
                  }
            } else if (fixed_array) {
                  if (asn->get_property_idx() >= 0 && asn->word()) {
                        base = new NetESignal(sig, asn->word()->dup_expr());
                        owner_type = sig->net_type();
                        word_used = true;
                  } else if (asn->get_property_idx() < 0 && asn->word()) {
                        base = new NetESignal(sig, asn->word()->dup_expr());
                        owner_type = sig->net_type();
                        word_used = true;
                  } else {
                        base = new NetESignal(sig);
                        owner_type = sig->array_type();
                  }
            } else {
                  base = new NetESignal(sig);
                  owner_type = sig->net_type();
                  root_direct = true;
                  root_sig = sig;
            }
      }

      if (asn->get_property_idx() >= 0) {
            unsigned pidx = static_cast<unsigned>(asn->get_property_idx());
            ivl_type_t prop_type = lval_property_type_(owner_type, pidx);
            if (!prop_type) {
                  delete base;
                  return 0;
            }
            NetExpr*index = 0;
            if (asn->word() && !word_used
                && dynamic_cast<const netuarray_t*>(prop_type)) {
                  index = asn->word()->dup_expr();
                  word_used = true;
            }
            NetEProperty*prop;
            if (root_direct && root_sig) {
                  delete base;
                  prop = new NetEProperty(root_sig, pidx, index);
            } else {
                  prop = new NetEProperty(base, pidx, index);
            }
            root_direct = false;
            base = prop;
            owner_type = prop->net_type();
      }

      if (asn->word() && !word_used) {
            ivl_type_t elem_type = lval_element_type_(owner_type);
            if (!elem_type) {
                  delete base;
                  return 0;
            }
            unsigned elem_width = elem_type->packed_width();
            if (!elem_width) elem_width = 1;
            base = new NetESelect(base, asn->word()->dup_expr(),
                                  elem_width, elem_type);
            owner_type = elem_type;
      }

      if (const NetExpr*canon = asn->get_base()) {
            ivl_select_type_t st = asn->source_select()
                  ? asn->source_select_type() : asn->select_type();
            NetESelect*sel = new NetESelect(base, canon->dup_expr(),
                                            asn->lwidth(), st);
            if (asn->source_select())
                  sel->set_source_select(asn->source_select()->dup_expr(),
                                         asn->source_select_is_bit());
            base = sel;
      }
      return base;
}

ivl_expr_t dll_target::make_lval_list_expr_(const NetAssign_*lval)
{
      unsigned count = 0;
      for (const NetAssign_*cur = lval; cur; cur = cur->more)
            count += 1;
      if (count == 0)
            return 0;

      if (count == 1) {
            NetExpr*expr = make_lval_source_expr_(lval);
            if (!expr)
                  return 0;
            expr->expr_scan(this);
            ivl_expr_t res = expr_;
            expr_ = 0;
            delete expr;
            return res;
      }

      NetEConcat*concat = new NetEConcat(count, 1, IVL_VT_LOGIC);
      std::vector<NetExpr*> parts;
      for (const NetAssign_*cur = lval; cur; cur = cur->more) {
            NetExpr*part = make_lval_source_expr_(cur);
            if (!part) {
                  for (NetExpr*e : parts) delete e;
                  delete concat;
                  return 0;
            }
            parts.push_back(part);
      }
      for (unsigned idx = 0; idx < count; idx += 1)
            concat->set(idx, parts[count - 1 - idx]);
      concat->expr_scan(this);
      ivl_expr_t res = expr_;
      expr_ = 0;
      delete concat;
      return res;
}

bool dll_target::make_assign_lvals_(const NetAssignBase*net)
{
      bool flag = true;
      assert(stmt_cur_);

      unsigned cnt = net->l_val_count();

      stmt_cur_->u_.assign_.lvals_ = cnt;
      stmt_cur_->u_.assign_.lval_ =
	    dll_procedure_new_array<struct ivl_lval_s>(cnt);
      stmt_cur_->u_.assign_.rval_  = 0;
      stmt_cur_->u_.assign_.force_link_rval_ = 0;
      stmt_cur_->u_.assign_.force_vpi_rhs_ = 0;
      const NetNet*previous = net->proc_cont_previous();
      stmt_cur_->u_.assign_.proc_cont_previous_ = previous ? find_signal(previous) : 0;
      stmt_cur_->u_.assign_.aux_   = 0;
      stmt_cur_->u_.assign_.force_lhs_ = 0;
      stmt_cur_->u_.assign_.oper   = 0;

      for (unsigned idx = 0 ;  idx < cnt ;  idx += 1) {
	    struct ivl_lval_s*cur = stmt_cur_->u_.assign_.lval_ + idx;
	    const NetAssign_*asn = net->l_val(idx);
	    flag &= make_single_lval_(net, cur, asn);
      }
      stmt_cur_->vpi_lhs_expr_ = cnt ? make_lval_list_expr_(net->l_val(0)) : 0;

      return flag;
}

bool dll_target::make_single_lval_(const LineInfo*li, struct ivl_lval_s*cur, const NetAssign_*asn)
{
      bool flag = true;

      const NetExpr*loff = asn->get_base();

      cur->sig = 0;
      cur->nest = 0;
      cur->source_expr_ = 0;
      cur->array_slice_ = asn->is_array_slice();
      cur->queue_slice_ = asn->is_array_slice()
	    && asn->expr_type() == IVL_VT_QUEUE;

      if (loff == 0) {
	    cur->loff = 0;
	    cur->sel_type = IVL_SEL_OTHER;
      } else {
	    loff->expr_scan(this);
	    cur->loff = expr_;
	    cur->sel_type = asn->select_type();
	    expr_ = 0;
      }

      cur->width_ = asn->lwidth();
      cur->part_carrier_off_ = asn->part_carrier_off();
      cur->part_carrier_wid_ = asn->part_carrier_width();
      cur->dynamic_part_carrier_ = 0;
      if (asn->dynamic_part_carrier()) {
	    asn->dynamic_part_carrier()->expr_scan(this);
	    cur->dynamic_part_carrier_ = expr_;
	    expr_ = 0;
      }
      cur->net_type_ = asn->lval_type();
      cur->stream_range_ = asn->stream_range();
      cur->stream_range_first_ = 0;
      cur->stream_range_second_ = 0;
      if (asn->stream_range_first()) {
	    asn->stream_range_first()->expr_scan(this);
	    cur->stream_range_first_ = expr_;
	    expr_ = 0;
      }
      if (asn->stream_range_second()) {
	    asn->stream_range_second()->expr_scan(this);
	    cur->stream_range_second_ = expr_;
	    expr_ = 0;
      }

      if (asn->sig()) {
	    cur->type_ = IVL_LVAL_REG;
	    cur->sig = find_signal(asn->sig());

      } else {
	    const NetAssign_*asn_nest = asn->nest();
	    ivl_assert(*li, asn_nest);
	    struct ivl_lval_s*cur_nest =
		  dll_procedure_new<struct ivl_lval_s>();
	    flag &= make_single_lval_(li, cur_nest, asn_nest);

	    cur->type_ = IVL_LVAL_LVAL;
	    cur->nest = cur_nest;
      }

      cur->idx = 0;
	// If there is a word select expression, it is
	// really an array index. Note that the word index
	// expression is already converted to canonical
	// form by elaboration.
      if (asn->word()) {
	    assert(expr_ == 0);
	    asn->word()->expr_scan(this);
	    cur->type_ = IVL_LVAL_ARR;
	    cur->idx = expr_;
	    expr_ = 0;
      }

      cur->property_idx = asn->get_property_idx();

      if (asn->sig() || asn->nest()) {
	    NetExpr*source = make_lval_source_expr_(asn);
	    if (source) {
		  assert(expr_ == 0);
		  source->expr_scan(this);
		  cur->source_expr_ = expr_;
		  expr_ = 0;
		  delete source;
	    }
      }

      return flag;
}

void dll_target::proc_alloc(const NetAlloc*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_ALLOC;
      stmt_cur_->u_.alloc_.scope = lookup_scope_(net->scope());
      stmt_cur_->u_.alloc_.lane_slot = net->lane_slot();
}

/*
 */
bool dll_target::attach_vpi_source_assign_(const NetProc*net)
{
      const NetAssign_*lval = net ? net->vpi_source_assign_lval() : 0;
      const NetExpr*rval = net ? net->vpi_source_assign_rval() : 0;
      if (!lval || !rval) return true;

      stmt_cur_->vpi_source_assign_ = true;
      unsigned count = 0;
      for (const NetAssign_*cur = lval; cur; cur = cur->more)
	    count += 1;
      stmt_cur_->vpi_source_lvals_ = count;
      stmt_cur_->vpi_source_lval_ =
	    dll_procedure_new_array<struct ivl_lval_s>(count);
      struct ivl_lval_s*out = stmt_cur_->vpi_source_lval_;
      bool flag = true;
      for (const NetAssign_*cur = lval; cur; cur = cur->more)
	    flag &= make_single_lval_(net, out++, cur);
      stmt_cur_->vpi_source_lhs_expr_ = make_lval_list_expr_(lval);
      assert(expr_ == 0);
      rval->expr_scan(this);
      stmt_cur_->vpi_source_rval_ = expr_;
      expr_ = 0;
      return flag;
}

bool dll_target::attach_vpi_source_wait_(const NetProc*net)
{
      const NetExpr*condition = net ? net->vpi_source_wait_condition() : 0;
      if (!condition) return true;
      assert(expr_ == 0);
      condition->expr_scan(this);
      stmt_cur_->vpi_source_wait_condition_ = expr_;
      expr_ = 0;
      return true;
}

bool dll_target::proc_assign(const NetAssign*net)
{
      bool flag = true;

      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);

      stmt_cur_->type_ = IVL_ST_ASSIGN;
      FILE_NAME(stmt_cur_, net);

	/* Make the lval fields. */
      flag &= make_assign_lvals_(net);

      stmt_cur_->u_.assign_.oper = net->assign_operator();
      stmt_cur_->u_.assign_.assoc_rmw = net->assoc_rmw();
      assert(expr_ == 0);
      const NetExpr*rval = net->rval();
      if (rval == 0) {
            stmt_cur_->type_ = IVL_ST_NOOP;
            return false;
      }
      rval->expr_scan(this);
      stmt_cur_->u_.assign_.rval_ = expr_;
      expr_ = 0;

      const NetExpr*del = net->get_delay();
      if (del) {
	    del->expr_scan(this);
	    ensure_assign_aux_(stmt_cur_)->delay = expr_;
	    expr_ = 0;
      }
      flag &= attach_vpi_source_assign_(net);

      return flag;
}


void dll_target::proc_assign_nb(const NetAssignNB*net)
{
      const NetExpr* delay_exp = net->get_delay();
      const NetExpr* cnt_exp = net->get_count();
      const NetExpr* rval = net->rval();
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);

      stmt_cur_->type_ = IVL_ST_ASSIGN_NB;
      FILE_NAME(stmt_cur_, net);

	/* Make the lval fields. */
      make_assign_lvals_(net);
	if (net->is_clocking_drive())
	      ensure_assign_aux_(stmt_cur_)->clocking_drive = true;

	/* Make the rval field. */
      assert(expr_ == 0);
      if (rval == 0) {
            stmt_cur_->type_ = IVL_ST_NOOP;
            return;
      }
      rval->expr_scan(this);
      stmt_cur_->u_.assign_.rval_ = expr_;
      expr_ = 0;

	/* Process a delay if it exists. */
      if (const NetEConst*delay_num = dynamic_cast<const NetEConst*>(delay_exp)) {
	    verinum val = delay_num->value();
	    ivl_expr_t de = new struct ivl_expr_s();
	    de->type_ = IVL_EX_DELAY;
	    de->width_  = 8 * sizeof(uint64_t);
	    de->signed_ = 0;
	    de->u_.delay_.value = val.as_ulong64();
	    ensure_assign_aux_(stmt_cur_)->delay = de;

      } else if (delay_exp != 0) {
	    delay_exp->expr_scan(this);
	    ensure_assign_aux_(stmt_cur_)->delay = expr_;
	    expr_ = 0;
      }

	/* Process a count if it exists. */
      if (const NetEConst*cnt_num = dynamic_cast<const NetEConst*>(cnt_exp)) {
	    verinum val = cnt_num->value();
	    ivl_expr_t cnt = new struct ivl_expr_s();
	    cnt->type_ = IVL_EX_ULONG;
	    cnt->width_  = 8 * sizeof(unsigned long);
	    cnt->signed_ = 0;
	    cnt->u_.ulong_.value = val.as_ulong();
	    ensure_assign_aux_(stmt_cur_)->count = cnt;

      } else if (cnt_exp != 0) {
	    cnt_exp->expr_scan(this);
	    ensure_assign_aux_(stmt_cur_)->count = expr_;
	    expr_ = 0;
      }

	/* Preserve the source repeat control and locations of an NBA. */
      if (const auto*control = net->repeat_control()) {
	    auto*src = dll_procedure_new<ivl_statement_repeat_s>();
	    const NetExpr*source_count = net->source_repeat_count();
	    if (source_count == cnt_exp && !dynamic_cast<const NetEConst*>(cnt_exp)) {
		  src->count = ensure_assign_aux_(stmt_cur_)->count;
	    } else {
		  source_count->expr_scan(this);
		  src->count = expr_;
		  expr_ = 0;
	    }
	      /* A folded cast of a parameter can still carry its name.
		 Reuse the parameter handle only when it has the count's type. */
	    if (src->count->type_ == IVL_EX_NUMBER) {
		  ivl_parameter_t param = src->count->u_.number_.parameter;
		  if (param && param->value
		      && (param->value->width_ != src->count->width_
			  || param->value->signed_ != src->count->signed_
			  || param->value->value_ != src->count->value_))
			src->count->u_.number_.parameter = nullptr;
	    }
	    src->repeat_file = control->repeat_loc.get_file().str();
	    src->repeat_line = control->repeat_loc.get_lineno();
	    src->event_file = control->event_loc.get_file().str();
	    src->event_line = control->event_loc.get_lineno();
	    ensure_assign_aux_(stmt_cur_)->source_repeat = src;
      }

	/* Process the events if they exist. This is a copy of code
	 * from NetEvWait below. */
      if (net->nevents() > 0) {
	    ivl_statement_assign_aux_s*aux = ensure_assign_aux_(stmt_cur_);
	    aux->nevent = net->nevents();
	    if (net->nevents() > 1) {
		  aux->events = static_cast<ivl_event_t*>(
			dll_procedure_calloc(net->nevents(),
					     sizeof(ivl_event_t*)));
	    }

	    for (unsigned edx = 0 ;  edx < net->nevents() ;  edx += 1) {

		    /* Locate the event by name. Save the ivl_event_t in the
		       statement so that the generator can find it easily. */
		  const NetEvent*ev = net->event(edx);
		  ivl_scope_t ev_scope = lookup_scope_(ev->scope());
		  ivl_event_t ev_tmp=0;

		  assert(ev_scope);
		  ivl_scope_objects_s*objects = ev_scope->objects_();
		  assert(objects && objects->nevent_ > 0);
		  for (unsigned idx = 0; idx < objects->nevent_; idx += 1) {
			const char*ename =
			      ivl_event_basename(objects->event_[idx]);
			if (strcmp(ev->name(), ename) == 0) {
			      ev_tmp = objects->event_[idx];
			      break;
			}
		  }
		  // XXX should we assert(ev_tmp)?

		  if (net->nevents() == 1)
			aux->event = ev_tmp;
		  else
			aux->events[edx] = ev_tmp;

		    /* If this is an event with a probe, then connect up the
		       pins. This wasn't done during the ::event method because
		       the signals weren't scanned yet. */

		  if (ev->nprobe() >= 1) {
			unsigned iany = 0;
			unsigned ineg = ev_tmp->nany;
			unsigned ipos = ineg + ev_tmp->nneg;
			unsigned iedg = ipos + ev_tmp->npos;

			for (unsigned idx = 0;  idx < ev->nprobe();  idx += 1) {
			      const NetEvProbe*pr = ev->probe(idx);
			      unsigned base = 0;

			      switch (pr->edge()) {
				  case NetEvProbe::ANYEDGE:
				    base = iany;
				    iany += pr->pin_count();
				    break;
				  case NetEvProbe::NEGEDGE:
				    base = ineg;
				    ineg += pr->pin_count();
				    break;
				  case NetEvProbe::POSEDGE:
				    base = ipos;
				    ipos += pr->pin_count();
				    break;
				  case NetEvProbe::EDGE:
				    base = iedg;
				    iedg += pr->pin_count();
				    break;
			      }

			      for (unsigned bit = 0; bit < pr->pin_count(); bit += 1) {
				    ivl_nexus_t nex = static_cast<ivl_nexus_t>
				                      (pr->pin(bit).nexus()->t_cookie());
				    assert(nex);
				    ev_tmp->pins[base+bit] = nex;
			      }
			}
		  }
	    }
      }
      (void)attach_vpi_source_assign_(net);
}

/* The dispatch and its optional control guards already own the emitted
   action statements. Keep references to those same execution nodes. */
static ivl_statement_t expect_action_(ivl_statement_t action, bool guarded)
{
      return guarded ? ivl_stmt_cond_true(action) : action;
}

bool dll_target::proc_block(const NetBlock*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

	/* First, count the statements in the block. */
      unsigned count = 0;
      for (const NetProc*cur = net->proc_first()
		 ;  cur ;  cur = net->proc_next(cur))
	    count += 1;

	/* If the block has no statements, then turn it into a no-op. A block
	   carrying source assignment provenance or expect action identity
	   keeps its identity. */
      if (count == 0 && !net->has_vpi_source_assign()
	  && !net->has_vpi_source_repeat_control()
	  && net->expect_action() != NetBlock::ExpectAction::Block) {
	    stmt_cur_->type_ = IVL_ST_NOOP;
	    return true;
      }

	/* Only singleton sequential blocks can lose their wrapper. A fork
	   child remains an independent process (IEEE 1800-2017/2023 9.3.2). */
      if ((count == 1) && (net->subscope() == 0) &&
	  (net->block_event_scope() == 0) &&
	  !net->statement_coverage_ordinal &&
	  (net->randsequence_block() == IVL_RANDSEQ_BLOCK_NONE) &&
	  net->expect_action() != NetBlock::ExpectAction::Block &&
	  !net->expect_dispatch() && !net->vpi_source_stmt() &&
	  !net->is_expect_stmt() && !net->is_source_event_control() &&
	  !net->has_vpi_source_assign() && !net->has_vpi_source_wait() &&
	  !net->has_vpi_source_repeat_control() &&
	  (net->type() == NetBlock::SEQU)) {
	    return net->proc_first()->emit_proc(this);
      }


	/* Handle the general case. The block has some statements in
	   it, so fill in the block fields of the existing statement,
	   and generate the contents for the statement array. */

      switch (net->type()) {
	  case NetBlock::SEQU:
	    stmt_cur_->type_ = IVL_ST_BLOCK;
	    break;
	  case NetBlock::PARA:
	    stmt_cur_->type_ = IVL_ST_FORK;
	    break;
	  case NetBlock::PARA_JOIN_ANY:
	    stmt_cur_->type_ = IVL_ST_FORK_JOIN_ANY;
	    break;
	  case NetBlock::PARA_JOIN_NONE:
	    stmt_cur_->type_ = IVL_ST_FORK_JOIN_NONE;
	    break;
      }
      stmt_cur_->u_.block_.nstmt_ = count;
      stmt_cur_->u_.block_.stmt_ =
	    dll_procedure_new_array<struct ivl_statement_s>(count);

      if (net->subscope())
	    stmt_cur_->u_.block_.scope = lookup_scope_(net->subscope());
      else
	    stmt_cur_->u_.block_.scope = 0;
      if (net->block_event_scope())
	    stmt_cur_->u_.block_.block_event_scope =
		  lookup_scope_(net->block_event_scope());
      else
	    stmt_cur_->u_.block_.block_event_scope = 0;
      stmt_cur_->u_.block_.randsequence = net->randsequence_block();
      stmt_cur_->u_.block_.expect = net->is_expect_stmt();
      stmt_cur_->u_.block_.expect_info = nullptr;
      stmt_cur_->u_.block_.vpi_source = nullptr;
      stmt_cur_->u_.block_.source_event_control =
	    net->is_source_event_control();
      stmt_cur_->u_.block_.source_event_body = 0;
      stmt_cur_->u_.block_.source_wait_body = 0;

      struct ivl_statement_s*save_cur_ = stmt_cur_;
      const NetProc* source_body = net->source_event_body();
      const NetProc* source_wait_body = net->vpi_source_wait_body();
      unsigned idx = 0;
      bool flag = true;

      for (const NetProc*cur = net->proc_first()
		 ;  cur ;  cur = net->proc_next(cur), idx += 1) {
	    assert(idx < count);
	    struct ivl_statement_s*child_stmt =
		  save_cur_->u_.block_.stmt_ + idx;
	    stmt_cur_ = child_stmt;
	        bool rc = cur->emit_proc(this);
    if (cur == source_body)
		  save_cur_->u_.block_.source_event_body = child_stmt;
    if (cur == source_wait_body)
		  save_cur_->u_.block_.source_wait_body = child_stmt;
    if (cur == net->vpi_source_stmt())
		  save_cur_->u_.block_.vpi_source = child_stmt;
    if (rc && cur == net->expect_dispatch()) {
		  auto*expect = dll_procedure_new<ivl_expect_stmt_s>();
		  expect->label = net->expect_label().str();
		  expect->pass = expect_action_(ivl_stmt_cond_true(child_stmt),
					       net->expect_pass_guard());
		  expect->fail = expect_action_(ivl_stmt_cond_false(child_stmt),
					       net->expect_else_guard());
		  save_cur_->u_.block_.expect_info = expect;
    }
    flag = flag && rc;
      }
      assert(idx == count);

	stmt_cur_ = save_cur_;
      if (save_cur_->u_.block_.expect_info
	  && net->expect_spec_expr()) {
	    auto*expect = save_cur_->u_.block_.expect_info;
	    assert(expr_ == 0);
	    net->expect_spec_expr()->expr_scan(this);
	    expect->spec_expr = expr_;
	    expr_ = 0;
	    expect->spec_clock_count = net->expect_spec_clock_count();
	    expect->spec_clock = expect->spec_clock_count
		  ? dll_procedure_new_array<struct ivl_expect_event_s>(
			expect->spec_clock_count)
		  : nullptr;
	    for (unsigned idx = 0 ; idx < expect->spec_clock_count ; idx += 1) {
		  auto&event = expect->spec_clock[idx];
		  event.edge = net->expect_spec_clock_edge(idx);
		  event.expr = nullptr;
		  event.guard = nullptr;
		  if (const NetExpr*ce = net->expect_spec_clock_expr(idx)) {
			assert(expr_ == 0);
			ce->expr_scan(this);
			event.expr = expr_;
			expr_ = 0;
		  }
		  if (const NetExpr*cg = net->expect_spec_clock_guard(idx)) {
			assert(expr_ == 0);
			cg->expr_scan(this);
			event.guard = expr_;
			expr_ = 0;
		  }
	    }
      }
      flag &= attach_vpi_source_assign_(net);
      flag &= attach_vpi_source_wait_(net);
      if (net->has_vpi_source_repeat_control()) {
	    auto*src = dll_procedure_new<ivl_statement_repeat_s>();
	    const NetExpr*source_count = net->vpi_source_repeat_count();
	    if (source_count) {
		  assert(expr_ == 0);
		  source_count->expr_scan(this);
		  src->count = expr_;
		  expr_ = 0;
		    /* A folded cast of a parameter can still carry its name.
		       Reuse the parameter handle only when it has the count's type. */
		  if (src->count->type_ == IVL_EX_NUMBER) {
			ivl_parameter_t param = src->count->u_.number_.parameter;
			if (param && param->value
			    && (param->value->width_ != src->count->width_
				|| param->value->signed_ != src->count->signed_
				|| param->value->value_ != src->count->value_))
			      src->count->u_.number_.parameter = nullptr;
		  }
	    }
	    const LineInfo&repeat_loc = net->vpi_source_repeat_location();
	    const LineInfo&event_loc = net->vpi_source_event_location();
	    src->repeat_file = repeat_loc.get_file().str();
	    src->repeat_line = repeat_loc.get_lineno();
	    src->event_file = event_loc.get_file().str();
	    src->event_line = event_loc.get_lineno();
	    stmt_cur_->source_repeat_ = src;
      }

      return flag;
}

bool dll_target::proc_break(const NetBreak*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);
      stmt_cur_->type_ = IVL_ST_BREAK;
      stmt_cur_->u_.flow_.kind = net->flow_control();
      return true;
}

/*
 * A. case statement is in turn an array of statements with gate
 * expressions. This builds arrays of the right size and builds the
 * ivl_expr_t and ivl_statement_s arrays for the substatements.
 */
void dll_target::proc_case(const NetCase*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      switch (net->type()) {
	  case NetCase::EQ:
	    stmt_cur_->type_ = IVL_ST_CASE;
	    break;
	  case NetCase::EQX:
	    stmt_cur_->type_ = IVL_ST_CASEX;
	    break;
	  case NetCase::EQZ:
	    stmt_cur_->type_ = IVL_ST_CASEZ;
	    break;
      }
      assert(stmt_cur_->type_ != IVL_ST_NONE);

      stmt_cur_->u_.case_.quality =
	    static_cast<unsigned char>(net->case_quality());
      stmt_cur_->u_.case_.quality_if = net->is_quality_if();
      assert(expr_ == 0);
      assert(net->expr());
      net->expr()->expr_scan(this);
      stmt_cur_->u_.case_.cond = expr_;
      expr_ = 0;

	/* If the condition expression is a real valued expression,
	   then change the case statement to a CASER statement. */
      if (stmt_cur_->u_.case_.cond->value_ == IVL_VT_REAL)
	    stmt_cur_->type_ = IVL_ST_CASER;

      unsigned ncase = net->nitems();
      stmt_cur_->u_.case_.ncase = ncase;

      stmt_cur_->u_.case_.case_ex =
	    dll_procedure_new_array<ivl_expr_t>(ncase);
      stmt_cur_->u_.case_.case_st =
	    dll_procedure_new_array<struct ivl_statement_s>(ncase);
      stmt_cur_->u_.case_.case_group =
	    dll_procedure_new_array<unsigned>(ncase);

      ivl_statement_t save_cur = stmt_cur_;

      for (unsigned idx = 0 ;  idx < ncase ;  idx += 1) {
	    save_cur->u_.case_.case_group[idx] = net->group(idx);
	    const NetExpr*ex = net->expr(idx);
	    if (ex) {
		  ex->expr_scan(this);
		  save_cur->u_.case_.case_ex[idx] = expr_;
		  expr_ = 0;
	    } else {
		  save_cur->u_.case_.case_ex[idx] = 0;
	    }

	    stmt_cur_ = save_cur->u_.case_.case_st + idx;
	    stmt_cur_->type_ = IVL_ST_NONE;
	    if (net->stat(idx) == 0) {
		  stmt_cur_->type_ = IVL_ST_NOOP;
	    } else {
		  net->stat(idx)->emit_proc(this);
	    }
      }

      stmt_cur_ = save_cur;
}

bool dll_target::proc_cassign(const NetCAssign*net)
{

      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_CASSIGN;

	/* Make the l-value fields. */
      make_assign_lvals_(net);

      assert(expr_ == 0);
      const NetExpr*rval = net->rval();
      if (rval == 0) {
            stmt_cur_->type_ = IVL_ST_NOOP;
            return false;
      }
      rval->expr_scan(this);
      stmt_cur_->u_.assign_.rval_ = expr_;
      expr_ = 0;

      const NetExpr*link_rval = net->cassign_link_rval();
      assert(link_rval);
      if (link_rval == rval) {
	    stmt_cur_->u_.assign_.force_link_rval_ = stmt_cur_->u_.assign_.rval_;
      } else {
	    link_rval->expr_scan(this);
	    stmt_cur_->u_.assign_.force_link_rval_ = expr_;
	    expr_ = 0;
      }

      return true;
}

bool dll_target::proc_condit(const NetCondit*net)
{
      bool rc_flag = true;

      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_CONDIT;
      stmt_cur_->u_.condit_.stmt_ =
	    dll_procedure_new_array<struct ivl_statement_s>(2);
      stmt_cur_->u_.condit_.immediate_assertion =
	    net->is_immediate_assertion();
      stmt_cur_->u_.condit_.source_if_kind = net->source_if_kind();
      stmt_cur_->u_.condit_.folded = net->is_folded();

      assert(expr_ == 0);
      net->expr()->expr_scan(this);
      stmt_cur_->u_.condit_.cond_ = expr_;
      if (expr_ == 0)
	    rc_flag = false;
      stmt_cur_->u_.condit_.source_expr = nullptr;
      if (const NetExpr*source = net->source_expr()) {
	    if (source != net->expr()) {
		  expr_ = nullptr;
		  source->expr_scan(this);
	    }
	    stmt_cur_->u_.condit_.source_expr = expr_;
      }
      expr_ = 0;

      ivl_statement_t save_cur_ = stmt_cur_;

      stmt_cur_ = save_cur_->u_.condit_.stmt_+0;
      rc_flag = net->emit_recurse_if(this) && rc_flag;

      stmt_cur_ = save_cur_->u_.condit_.stmt_+1;
      rc_flag = net->emit_recurse_else(this) && rc_flag;

      stmt_cur_ = save_cur_;
      return rc_flag;
}

bool dll_target::proc_continue(const NetContinue*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);
      stmt_cur_->type_ = IVL_ST_CONTINUE;
      return true;
}

bool dll_target::proc_deassign(const NetDeassign*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_DEASSIGN;

	/* Make the l-value fields. */
      make_assign_lvals_(net);

      return true;
}

bool dll_target::proc_delay(const NetPDelay*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      ivl_statement_t tmp = new struct ivl_statement_s();

      if (const NetExpr*expr = net->expr()) {

	    stmt_cur_->type_ = IVL_ST_DELAYX;
	    assert(expr_ == 0);
	    expr->expr_scan(this);
	    stmt_cur_->u_.delayx_.expr = expr_;
	    expr_ = 0;

	    stmt_cur_->u_.delayx_.stmt_ = tmp;
	    stmt_cur_->u_.delayx_.source_delay = net->is_source_delay();

      } else {
	    stmt_cur_->type_ = IVL_ST_DELAY;
	    stmt_cur_->u_.delay_.stmt_  = tmp;
	    stmt_cur_->u_.delay_.value = net->delay();
	    stmt_cur_->u_.delay_.source_delay = net->is_source_delay();
      }

      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = tmp;
      bool flag = net->emit_proc_recurse(this);

	/* If the recurse doesn't turn this new item into something,
	   then either it failed or there is no statement
	   there. Either way, draw a no-op into the statement. */
      if (stmt_cur_->type_ == IVL_ST_NONE) {
	    stmt_cur_->type_ = IVL_ST_NOOP;
      }

      stmt_cur_ = save_cur_;

      return flag;
}

bool dll_target::proc_disable(const NetDisable*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_DISABLE;
      stmt_cur_->u_.disable_.flow_control = net->flow_control();
      const NetScope* dis_scope = net->target();
	/* A normal disable. */
      if (dis_scope) stmt_cur_->u_.disable_.scope = lookup_scope_(dis_scope);
	/* A SystemVerilog disable fork. */
      else stmt_cur_->u_.disable_.scope = 0;
      return true;
}

void dll_target::proc_do_while(const NetDoWhile*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_DO_WHILE;
      stmt_cur_->u_.while_.stmt_ = new struct ivl_statement_s();

      assert(expr_ == 0);
      net->expr()->expr_scan(this);
      stmt_cur_->u_.while_.cond_ = expr_;
      expr_ = 0;

	/* Now generate the statement of the do/while loop. We know it is
	   a single statement, and we know that the
	   emit_proc_recurse() will call emit_proc() for it. */

      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = save_cur_->u_.while_.stmt_;
      net->emit_proc_recurse(this);
      stmt_cur_ = save_cur_;
}

static ivl_force_lhs_t make_force_lhs_(const NetForce::LhsNode*node,
				       const NetAssignBase*net,
				       struct ivl_lval_s*lvals,
				       unsigned nlvals)
{
      if (!node) return 0;
      ivl_force_lhs_t res = dll_procedure_new<struct ivl_force_lhs_s>();
      res->lval = 0;
      res->children = 0;
      res->nchildren = node->children.size();
      if (!node->children.empty()) {
	    res->children = dll_procedure_new_array<ivl_force_lhs_t>(
		  res->nchildren);
	    for (unsigned idx = 0 ; idx < res->nchildren ; idx += 1) {
	      res->children[idx] = make_force_lhs_(node->children[idx], net,
						   lvals, nlvals);
	      if (!res->children[idx]) return 0;
	    }
	    return res;
      }
      for (unsigned idx = 0 ; idx < nlvals ; idx += 1)
	    if (net->l_val(idx) == node->lval) {
	      res->lval = lvals + idx;
	      return res;
	    }
      return 0;
}

bool dll_target::proc_force(const NetForce*net)
{

      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_FORCE;

	/* Make the l-value fields. */
      make_assign_lvals_(net);
      if (net->lhs_tree())
	    stmt_cur_->u_.assign_.force_lhs_ =
		  make_force_lhs_(net->lhs_tree(), net,
				  stmt_cur_->u_.assign_.lval_,
				  stmt_cur_->u_.assign_.lvals_);

      assert(expr_ == 0);
      const NetExpr*rval = net->rval();
      if (rval == 0) {
            std::cerr << net->get_fileline() << ": warning: "
                 << "force with missing r-value ignored (compile-progress fallback)." << std::endl;
            stmt_cur_->type_ = IVL_ST_NOOP;
            return false;
      }
      rval->expr_scan(this);
      stmt_cur_->u_.assign_.rval_ = expr_;
      expr_ = 0;

      const NetExpr*link_rval = net->force_link_rval();
      assert(link_rval);
      if (link_rval == rval) {
	    stmt_cur_->u_.assign_.force_link_rval_ =
		  stmt_cur_->u_.assign_.rval_;
      } else {
	    link_rval->expr_scan(this);
	    stmt_cur_->u_.assign_.force_link_rval_ = expr_;
	    expr_ = 0;
      }

      if (const NetExpr*vpi_rval = net->force_vpi_rhs()) {
	    assert(expr_ == 0);
	    vpi_rval->expr_scan(this);
	    stmt_cur_->u_.assign_.force_vpi_rhs_ = expr_;
	    expr_ = 0;
      }

      return true;
}

void dll_target::proc_forever(const NetForever*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_FOREVER;

      ivl_statement_t tmp = new struct ivl_statement_s();

      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = tmp;

      net->emit_recurse(this);

      save_cur_->u_.forever_.stmt_ = stmt_cur_;
      stmt_cur_ = save_cur_;
}

bool dll_target::proc_forloop(const NetForLoop*net)
{
      ivl_statement_t tmp;
      bool rc, res=true;

      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);
      stmt_cur_->type_ = IVL_ST_FORLOOP;
      stmt_cur_->u_.forloop_.source_for = net->is_source_for();
      stmt_cur_->u_.forloop_.for_scope = net->for_scope()
	    ? lookup_scope_(net->for_scope()) : nullptr;

      ivl_statement_t save_cur_ = stmt_cur_;

      // Note that the init statement is optional. If it is not present,
      // then the emit_recurse_init will not generate a statement.
      bool init_in_arena = dll_procedure_active();
      tmp = static_cast<struct ivl_statement_s*>(
	    dll_procedure_calloc(1, sizeof(struct ivl_statement_s)));
      stmt_cur_ = tmp;
      rc = net->emit_recurse_init(this);
      if (stmt_cur_->type_ != IVL_ST_NONE)
	    save_cur_->u_.forloop_.init_stmt = stmt_cur_;
      else {
	    if (!init_in_arena)
		  free(tmp);
	    save_cur_->u_.forloop_.init_stmt = nullptr;
      }
      res = res && rc;

      tmp = new struct ivl_statement_s();
      stmt_cur_ = tmp;
      rc = net->emit_recurse_stmt(this);
      save_cur_->u_.forloop_.stmt = stmt_cur_;
      res = res && rc;

      bool step_in_arena = dll_procedure_active();
      tmp = static_cast<struct ivl_statement_s*>(
	    dll_procedure_calloc(1, sizeof(struct ivl_statement_s)));
      stmt_cur_ = tmp;
      rc = net->emit_recurse_step(this);
      if (stmt_cur_->type_ != IVL_ST_NONE)
	    save_cur_->u_.forloop_.step = stmt_cur_;
      else {
	    if (!step_in_arena)
		  free(tmp);
	    save_cur_->u_.forloop_.step = nullptr;
      }
      res = res && rc;

      assert(expr_ == nullptr);
      rc = net->emit_recurse_condition(this);
      save_cur_->u_.forloop_.condition = expr_;
      expr_ = nullptr;
      res = res && rc;

      stmt_cur_ = save_cur_;
      return res;
}

void dll_target::proc_free(const NetFree*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_FREE;
      stmt_cur_->u_.free_.scope = lookup_scope_(net->scope());
      stmt_cur_->u_.free_.lane_slot = net->lane_slot();
}

bool dll_target::proc_release(const NetRelease*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_RELEASE;

	/* Make the l-value fields. */
      make_assign_lvals_(net);
      extern const NetForce::LhsNode*net_release_lhs_tree(const NetRelease*);
      if (const NetForce::LhsNode*tree = net_release_lhs_tree(net))
	    stmt_cur_->u_.assign_.force_lhs_ =
		  make_force_lhs_(tree, net,
				  stmt_cur_->u_.assign_.lval_,
				  stmt_cur_->u_.assign_.lvals_);

      return true;
}

void dll_target::proc_repeat(const NetRepeat*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_REPEAT;

      assert(expr_ == 0);
      net->expr()->expr_scan(this);
      stmt_cur_->u_.while_.cond_ = expr_;
      expr_ = 0;

      ivl_statement_t tmp = new struct ivl_statement_s();

      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = tmp;

      net->emit_recurse(this);

      save_cur_->u_.while_.stmt_ = stmt_cur_;
      stmt_cur_ = save_cur_;
}

void dll_target::proc_stask(const NetSTask*net)
{
      unsigned nparms = net->nparms();
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_STASK;
	/* System task names are lex_strings strings. */
      stmt_cur_->u_.stask_.name_ = net->name();
      stmt_cur_->u_.stask_.display_roles_ = dll_procedure_strdup(net->display_roles().c_str());
      stmt_cur_->u_.stask_.sfunc_as_task_ = net->sfunc_as_task();
      stmt_cur_->u_.stask_.nparm_= nparms;
      stmt_cur_->u_.stask_.parms_ = static_cast<ivl_expr_t*>(
	    dll_procedure_calloc(nparms, sizeof(ivl_expr_t)));
      stmt_cur_->u_.stask_.ref_lval_ = 0;
      stmt_cur_->u_.stask_.ref_lval_count_ = 0;
      stmt_cur_->u_.stask_.ref_lval_arg_ = net->ref_output_arg();
      for (unsigned arg = 0; arg < 2; arg += 1) {
	    const NetEEvent*probe = net->pla_probe(arg);
	    stmt_cur_->u_.stask_.pla_probe_[arg] = probe
		  ? find_event_(probe->event()) : nullptr;
	    assert(!probe || stmt_cur_->u_.stask_.pla_probe_[arg]);
      }

	/* Preserve the exact concrete interface task/function candidates
	 * selected by the frontend. The scope records are Design-owned; the
	 * procedure arena owns only this pointer array. */
      unsigned vif_methods = net->vif_method_count();
      stmt_cur_->u_.stask_.vif_methods_ = vif_methods;
      stmt_cur_->u_.stask_.vif_method_ = vif_methods
	    ? dll_procedure_new_array<ivl_scope_t>(vif_methods) : 0;
      for (unsigned idx = 0 ; idx < vif_methods ; idx += 1) {
	    const NetScope*method = net->vif_method(idx);
	    assert(method);
	    assert(method->type() == NetScope::TASK
		   || method->type() == NetScope::FUNC);
	    stmt_cur_->u_.stask_.vif_method_[idx] = lookup_scope_(method);
	    assert(stmt_cur_->u_.stask_.vif_method_[idx]);
      }

      for (unsigned idx = 0 ;  idx < nparms ;  idx += 1) {
	    if (net->parm(idx))
		  net->parm(idx)->expr_scan(this);
	    stmt_cur_->u_.stask_.parms_[idx] = expr_;
	    expr_ = 0;
      }

      if (net->ref_output()) {
	    unsigned count = 0;
	    for (const NetAssign_*part = net->ref_output(); part; part = part->more)
		  count += 1;
	    ivl_lval_t lvals = dll_procedure_new_array<struct ivl_lval_s>(count);
	    stmt_cur_->u_.stask_.ref_lval_ = lvals;
	    stmt_cur_->u_.stask_.ref_lval_count_ = count;
	    for (const NetAssign_*part = net->ref_output(); part; part = part->more)
		  make_single_lval_(net, lvals++, part);
      }

}

bool dll_target::proc_trigger(const NetEvTrig*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_TRIGGER;
      stmt_cur_->u_.wait_.nevent = 1;

	/* Locate the event by name. Save the ivl_event_t in the
	   statement so that the generator can find it easily. */
      const NetEvent*ev = net->event();
      ivl_scope_t ev_scope = lookup_scope_(ev->scope());
      ivl_scope_objects_s*objects = ev_scope->objects_();
      assert(objects);

      for (unsigned idx = 0 ;  idx < objects->nevent_ ;  idx += 1) {
	    const char*ename = ivl_event_basename(objects->event_[idx]);
	    if (strcmp(ev->name(), ename) == 0) {
		  stmt_cur_->u_.wait_.event = objects->event_[idx];
		  break;
	    }
      }

      return true;
}

bool dll_target::proc_nb_trigger(const NetEvNBTrig*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_NB_TRIGGER;
      stmt_cur_->u_.wait_.nevent = 1;
      stmt_cur_->u_.wait_.delay = 0;

      if (const NetExpr*expr = net->delay()) {
	    assert(expr_ == 0);
	    expr->expr_scan(this);
	    stmt_cur_->u_.wait_.delay = expr_;
	    expr_ = 0;
      }

	/* Locate the event by name. Save the ivl_event_t in the
	   statement so that the generator can find it easily. */
      const NetEvent*ev = net->event();
      ivl_scope_t ev_scope = lookup_scope_(ev->scope());
      ivl_scope_objects_s*objects = ev_scope->objects_();
      assert(objects);

      for (unsigned idx = 0 ;  idx < objects->nevent_ ;  idx += 1) {
	    const char*ename = ivl_event_basename(objects->event_[idx]);
	    if (strcmp(ev->name(), ename) == 0) {
		  stmt_cur_->u_.wait_.event = objects->event_[idx];
		  break;
	    }
      }

      return true;
}

bool dll_target::proc_trigger_obj(const NetEvTrigObj*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = net->is_nb() ? IVL_ST_NB_TRIGGER_OBJ
	                              : IVL_ST_TRIGGER_OBJ;
      stmt_cur_->u_.evobj_.ev_slot = net->slot();
      stmt_cur_->u_.evobj_.event_handle = net->is_event_handle();
      stmt_cur_->u_.evobj_.delay = 0;
      stmt_cur_->u_.evobj_.stmt_ = 0;

      assert(expr_ == 0);
      net->obj()->expr_scan(this);
      stmt_cur_->u_.evobj_.obj = expr_;
      expr_ = 0;

      if (const NetExpr*dly = net->delay()) {
	    dly->expr_scan(this);
	    stmt_cur_->u_.evobj_.delay = expr_;
	    expr_ = 0;
      }

      return true;
}

bool dll_target::proc_wait_obj(const NetEvWaitObj*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_WAIT_OBJ;
      stmt_cur_->u_.evobj_.ev_slot = net->slot();
      stmt_cur_->u_.evobj_.event_handle = net->is_event_handle();
      stmt_cur_->u_.evobj_.source_event_control = net->is_source_event_control();
      stmt_cur_->u_.evobj_.delay = 0;
      stmt_cur_->u_.evobj_.stmt_ = new struct ivl_statement_s();

      assert(expr_ == 0);
      net->obj()->expr_scan(this);
      stmt_cur_->u_.evobj_.obj = expr_;
      expr_ = 0;

	/* Generate the sub-statement guarded by the wait. */
      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = stmt_cur_->u_.evobj_.stmt_;
      bool flag = net->emit_recurse(this);
      if (flag && (stmt_cur_->type_ == IVL_ST_NONE))
	    stmt_cur_->type_ = IVL_ST_NOOP;
      stmt_cur_ = save_cur_;

      return flag;
}

bool dll_target::proc_trigger_arr(const NetEvTrigArr*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = net->is_nb() ? IVL_ST_NB_TRIGGER_ARR
	                              : IVL_ST_TRIGGER_ARR;
      stmt_cur_->u_.evarr_.base_slot = net->event()->array_base_slot();
      stmt_cur_->u_.evarr_.count = net->event()->array_count();
      stmt_cur_->u_.evarr_.delay = 0;
      stmt_cur_->u_.evarr_.stmt_ = 0;

      assert(expr_ == 0);
      net->index()->expr_scan(this);
      stmt_cur_->u_.evarr_.index = expr_;
      expr_ = 0;

      if (const NetExpr*dly = net->delay()) {
	    dly->expr_scan(this);
	    stmt_cur_->u_.evarr_.delay = expr_;
	    expr_ = 0;
      }

      return true;
}

bool dll_target::proc_wait_arr(const NetEvWaitArr*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_WAIT_ARR;
      stmt_cur_->u_.evarr_.base_slot = net->event()->array_base_slot();
      stmt_cur_->u_.evarr_.count = net->event()->array_count();
      stmt_cur_->u_.evarr_.source_event_control = net->is_source_event_control();
      stmt_cur_->u_.evarr_.delay = 0;
      stmt_cur_->u_.evarr_.stmt_ = new struct ivl_statement_s();

      assert(expr_ == 0);
      net->index()->expr_scan(this);
      stmt_cur_->u_.evarr_.index = expr_;
      expr_ = 0;

	/* Generate the sub-statement guarded by the wait. */
      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = stmt_cur_->u_.evarr_.stmt_;
      bool flag = net->emit_recurse(this);
      if (flag && (stmt_cur_->type_ == IVL_ST_NONE))
	    stmt_cur_->type_ = IVL_ST_NOOP;
      stmt_cur_ = save_cur_;

      return flag;
}

void dll_target::proc_utask(const NetUTask*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_UTASK;
      stmt_cur_->u_.utask_.def = lookup_scope_(net->task());
      stmt_cur_->u_.utask_.super_call = net->super_call() ? 1 : 0;
}

bool dll_target::proc_wait(const NetEvWait*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = net->is_wait_order() ? IVL_ST_WAIT_ORDER : IVL_ST_WAIT;
      stmt_cur_->u_.wait_.stmt_ = new struct ivl_statement_s();
      if (net->is_wait_order())
	    stmt_cur_->u_.wait_.failure_stmt_ = new struct ivl_statement_s();

      stmt_cur_->u_.wait_.nevent = net->nevents();
      stmt_cur_->u_.wait_.source_wait = net->is_source_wait() ? 1 : 0;
      stmt_cur_->u_.wait_.source_event_control =
	    net->is_source_event_control();

	/* This is a wait fork statement. */
      if ((net->nevents() == 1) && (net->event(0) == 0)) {
	    stmt_cur_->u_.wait_.needs_t0_trigger = 0;
	    stmt_cur_->u_.wait_.event = 0;
	    stmt_cur_->type_ = IVL_ST_WAIT;
	    stmt_cur_->u_.wait_.stmt_->type_ = IVL_ST_NOOP;
	    return true;
      }

      stmt_cur_->u_.wait_.needs_t0_trigger = net->has_t0_trigger();

	// This event processing code is also in the NB assign above.
      if (net->nevents() > 1) {
	    stmt_cur_->u_.wait_.events = static_cast<ivl_event_t*>(
		  dll_procedure_calloc(net->nevents(),
					   sizeof(ivl_event_t*)));
      }

      for (unsigned edx = 0 ;  edx < net->nevents() ;  edx += 1) {

	      /* Locate the event by name. Save the ivl_event_t in the
		 statement so that the generator can find it easily. */
	    const NetEvent*ev = net->event(edx);
	    ivl_scope_t ev_scope = lookup_scope_(ev->scope());
	    ivl_event_t ev_tmp=0;

	    assert(ev_scope);
	    ivl_scope_objects_s*objects = ev_scope->objects_();
	    assert(objects && objects->nevent_ > 0);
	    for (unsigned idx = 0 ; idx < objects->nevent_; idx += 1) {
		  const char*ename = ivl_event_basename(objects->event_[idx]);
		  if (strcmp(ev->name(), ename) == 0) {
			ev_tmp = objects->event_[idx];
			break;
		  }
	    }
	    // XXX should we assert(ev_tmp)?

	    if (net->nevents() == 1)
		  stmt_cur_->u_.wait_.event = ev_tmp;
	    else
		  stmt_cur_->u_.wait_.events[edx] = ev_tmp;

	      /* If this is an event with a probe, then connect up the
		 pins. This wasn't done during the ::event method because
		 the signals weren't scanned yet. */

	    if (ev->nprobe() >= 1) {
		  unsigned iany = 0;
		  unsigned ineg = ev_tmp->nany;
		  unsigned ipos = ineg + ev_tmp->nneg;
		  unsigned iedg = ipos + ev_tmp->npos;

		  for (unsigned idx = 0 ;  idx < ev->nprobe() ;  idx += 1) {
			const NetEvProbe*pr = ev->probe(idx);
			unsigned base = 0;

			switch (pr->edge()) {
			    case NetEvProbe::ANYEDGE:
			      base = iany;
			      iany += pr->pin_count();
			      break;
			    case NetEvProbe::NEGEDGE:
			      base = ineg;
			      ineg += pr->pin_count();
			      break;
			    case NetEvProbe::POSEDGE:
			      base = ipos;
			      ipos += pr->pin_count();
			      break;
			    case NetEvProbe::EDGE:
			      base = iedg;
			      iedg += pr->pin_count();
			      break;
			}

			for (unsigned bit = 0; bit < pr->pin_count(); bit += 1) {
			      ivl_nexus_t nex = static_cast<ivl_nexus_t>
			                        (pr->pin(bit).nexus()->t_cookie());
			      ivl_assert(*ev, nex);
			      ev_tmp->pins[base+bit] = nex;
			}
		  }
	    }
      }

	/* Preserve the ordered wait_order operand list, including dynamic
	   event-formal handle expressions. */
      if (net->is_wait_order()) {
	    unsigned order_count = net->wait_order_item_count();
	    stmt_cur_->u_.wait_.order_count = order_count;
	    if (order_count > 0) {
		  stmt_cur_->u_.wait_.order_is_expr = static_cast<unsigned char*>(
			    dll_procedure_calloc(order_count, sizeof(unsigned char)));
		  stmt_cur_->u_.wait_.order_is_array = static_cast<unsigned char*>(
			    dll_procedure_calloc(order_count, sizeof(unsigned char)));
		  stmt_cur_->u_.wait_.order_is_class_obj = static_cast<unsigned char*>(
			    dll_procedure_calloc(order_count, sizeof(unsigned char)));
		  stmt_cur_->u_.wait_.order_events = static_cast<ivl_event_t*>(
			    dll_procedure_calloc(order_count, sizeof(ivl_event_t)));
		  stmt_cur_->u_.wait_.order_exprs = static_cast<ivl_expr_t*>(
			    dll_procedure_calloc(order_count, sizeof(ivl_expr_t)));
		  stmt_cur_->u_.wait_.order_array_events = static_cast<ivl_event_t*>(
			    dll_procedure_calloc(order_count, sizeof(ivl_event_t)));
		  stmt_cur_->u_.wait_.order_array_indices = static_cast<ivl_expr_t*>(
			    dll_procedure_calloc(order_count, sizeof(ivl_expr_t)));
		  stmt_cur_->u_.wait_.order_class_objects = static_cast<ivl_expr_t*>(
			    dll_procedure_calloc(order_count, sizeof(ivl_expr_t)));
		  stmt_cur_->u_.wait_.order_class_slots = static_cast<unsigned*>(
			    dll_procedure_calloc(order_count, sizeof(unsigned)));
		  unsigned static_idx = 0;
		  for (unsigned idx = 0; idx < order_count; idx += 1) {
			if (net->wait_order_item_is_expr(idx)) {
			      stmt_cur_->u_.wait_.order_is_expr[idx] = 1;
			      const NetExpr*item = net->wait_order_item_expr(idx);
			      assert(expr_ == 0);
			      item->expr_scan(this);
			      stmt_cur_->u_.wait_.order_exprs[idx] = expr_;
			      expr_ = 0;
			} else if (net->wait_order_item_is_class_obj(idx)) {
			      stmt_cur_->u_.wait_.order_is_class_obj[idx] = 1;
			      const NetExpr*item =
				    net->wait_order_item_class_object(idx);
			      assert(expr_ == 0);
			      item->expr_scan(this);
			      stmt_cur_->u_.wait_.order_class_objects[idx] = expr_;
			      expr_ = 0;
			      stmt_cur_->u_.wait_.order_class_slots[idx] =
				    net->wait_order_item_class_slot(idx);
			} else if (net->wait_order_item_is_array(idx)) {
			      stmt_cur_->u_.wait_.order_is_array[idx] = 1;
			      const NetEvent*array_ev =
				    net->wait_order_item_array_event(idx);
			      ivl_scope_t ev_scope = lookup_scope_(array_ev->scope());
			      assert(ev_scope);
			      ivl_scope_objects_s*objects = ev_scope->objects_();
			      ivl_event_t ev_tmp = 0;
			      if (objects) {
				for (unsigned eidx = 0; eidx < objects->nevent_;
				     eidx += 1) {
				      const char*ename =
					    ivl_event_basename(objects->event_[eidx]);
				      if (ename && strcmp(array_ev->name(), ename) == 0) {
					ev_tmp = objects->event_[eidx];
					break;
				      }
				}
			      }
			      stmt_cur_->u_.wait_.order_array_events[idx] = ev_tmp;
			      const NetExpr*item =
				    net->wait_order_item_array_index(idx);
			      assert(expr_ == 0);
			      item->expr_scan(this);
			      stmt_cur_->u_.wait_.order_array_indices[idx] = expr_;
			      expr_ = 0;
			} else {
			      if (net->nevents() == 1)
					stmt_cur_->u_.wait_.order_events[idx] =
					      stmt_cur_->u_.wait_.event;
			      else
					stmt_cur_->u_.wait_.order_events[idx] =
					      stmt_cur_->u_.wait_.events[static_idx];
			      static_idx += 1;
			}
		  }
	    }
      }

	/* The ivl_statement_t for the wait statement is not complete
	   until we calculate the sub-statement. */

      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = stmt_cur_->u_.wait_.stmt_;
      bool flag = net->emit_recurse(this);
      if (flag && (stmt_cur_->type_ == IVL_ST_NONE))
	    stmt_cur_->type_ = IVL_ST_NOOP;

      if (net->is_wait_order()) {
	    stmt_cur_ = save_cur_->u_.wait_.failure_stmt_;
	    const NetProc*failure = net->failure_statement();
	    bool failure_flag = failure ? failure->emit_proc(this) : true;
	    if (failure_flag && (stmt_cur_->type_ == IVL_ST_NONE))
		  stmt_cur_->type_ = IVL_ST_NOOP;
	    flag = flag && failure_flag;
      }

      stmt_cur_ = save_cur_;

      return flag;
}

void dll_target::proc_while(const NetWhile*net)
{
      assert(stmt_cur_);
      assert(stmt_cur_->type_ == IVL_ST_NONE);
      FILE_NAME(stmt_cur_, net);

      stmt_cur_->type_ = IVL_ST_WHILE;
      stmt_cur_->u_.while_.stmt_ = new struct ivl_statement_s();

      assert(expr_ == 0);
      net->expr()->expr_scan(this);
      stmt_cur_->u_.while_.cond_ = expr_;
      expr_ = 0;

	/* Now generate the statement of the while loop. We know it is
	   a single statement, and we know that the
	   emit_proc_recurse() will call emit_proc() for it. */

      ivl_statement_t save_cur_ = stmt_cur_;
      stmt_cur_ = save_cur_->u_.while_.stmt_;
      net->emit_proc_recurse(this);
      stmt_cur_ = save_cur_;
}
