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

# include  "netlist.h"
# include  "netclass.h"
# include  "netdarray.h"
# include  "netparray.h"
# include  "netqueue.h"
# include  "netstruct.h"
# include  "netenum.h"
# include  "netvector.h"
# include  "netmisc.h"
# include  "compiler.h"
# include  "ivl_assert.h"

using namespace std;

/* A property l-value registers against its handle NetNet, not the physical
 * interface member. Keep the live descriptors until late port binding can
 * resolve every statically bound alias to the concrete member. */
static set<const NetAssign_*>interface_member_lvals_;

/*
 * NetAssign
 */

unsigned count_lval_width(const NetAssign_*idx)
{
      unsigned wid = 0;
      while (idx) {
	    wid += idx->lwidth();
	    idx = idx->more;
      }
      return wid;
}

NetAssign_::NetAssign_(NetAssign_*n)
: nest_(n), sig_(0), word_(0), base_(0), sel_type_(IVL_SEL_OTHER)
{
      lwid_ = 0;
      more = 0;
      signed_ = false;
      turn_sig_to_wire_on_release_ = false;
}

NetAssign_::NetAssign_(NetNet*s)
: nest_(0), sig_(s), word_(0), base_(0), sel_type_(IVL_SEL_OTHER)
{
      unsafe_task_body_owner_ = ivl_unsafe_current_task_body();
      lwid_ = sig_->vector_width();
      sig_->incr_lref();
      sig_->register_lref(this);
      more = 0;
      signed_ = false;
      turn_sig_to_wire_on_release_ = false;
}

NetAssign_::~NetAssign_()
{
      interface_member_lvals_.erase(this);
      if (sig_) {
	    if (!force_lval_)
		  sig_->unregister_lref(this);
	    sig_->decr_lref();
	    if (turn_sig_to_wire_on_release_ && sig_->peek_lref() == 0)
		  sig_->type(NetNet::WIRE);
      }

      delete more;
      delete nest_;
      delete word_;
      delete slice_coordinate_;
      delete base_;
      delete source_select_;
      delete dynamic_part_carrier_;
      delete stream_range_first_;
      delete stream_range_second_;
}

NetAssign_* NetAssign_::dup_lval() const
{
      NetAssign_*copy = nest_ ? new NetAssign_(nest_->dup_lval())
                              : new NetAssign_(sig_);

      if (!member_.nil())
	    copy->set_property(member_, member_idx_);

      if (word_) {
	    if (slice_type_)
		  copy->set_array_slice(word_->dup_expr(), slice_type_);
	    else
		  copy->set_word(word_->dup_expr());
      }
      if (slice_coordinate_)
	    copy->set_array_slice_projection(slice_coordinate_->dup_expr(),
					     slice_stride_, slice_dim_width_);
      if (array_word_prefix_)
            copy->set_array_word_prefix(array_word_first_, array_word_count_);

      if (base_) {
	    if (part_data_type_)
		  copy->set_part(base_->dup_expr(), part_data_type_);
	    else
		  copy->set_part(base_->dup_expr(), lwid_, sel_type_);
      }
      if (source_select_)
          copy->set_source_select(source_select_->dup_expr(),
				    source_select_is_bit_, source_select_type_);
      if (part_carrier_wid_)
	    copy->set_part_carrier(part_carrier_off_, part_carrier_wid_);
      if (dynamic_part_carrier_)
            copy->set_dynamic_part_carrier(
                  dynamic_part_carrier_->dup_expr(), part_carrier_wid_);

      if (stream_range_ != IVL_STREAM_RANGE_NONE)
	    copy->set_stream_range(stream_range_,
		  stream_range_first_->dup_expr(),
		  stream_range_second_ ? stream_range_second_->dup_expr() : 0);

      copy->signed_ = signed_;
      if (force_lval_)
	    copy->mark_force_lval();
      if (more)
	    copy->more = more->dup_lval();
      return copy;
}

void NetAssign_::set_dynamic_part_carrier(NetExpr*base, unsigned wid)
{
      ivl_assert(*this, dynamic_part_carrier_ == nullptr);
      ivl_assert(*this, base);
      dynamic_part_carrier_ = base;
      part_carrier_off_ = 0;
      part_carrier_wid_ = wid;
}

void NetAssign_::collect_dynamic_selectors(
		std::vector<const NetExpr*>&selectors) const
{
      if (nest_)
	    nest_->collect_dynamic_selectors(selectors);
      if (word_ && !dynamic_cast<const NetEConst*>(word_))
	    selectors.push_back(word_);
      if (base_ && !dynamic_cast<const NetEConst*>(base_))
	    selectors.push_back(base_);
      if (dynamic_part_carrier_
	  && !dynamic_cast<const NetEConst*>(dynamic_part_carrier_))
	    selectors.push_back(dynamic_part_carrier_);
      if (more)
	    more->collect_dynamic_selectors(selectors);
}

size_t NetAssign_::replace_dynamic_selectors(
		const std::vector<NetNet*>&selectors, size_t offset)
{
      if (nest_)
	    offset = nest_->replace_dynamic_selectors(selectors, offset);

      auto replace = [this, &selectors, &offset] (NetExpr*&selector) {
	    if (!selector || dynamic_cast<const NetEConst*>(selector))
		  return;
	    ivl_assert(*this, offset < selectors.size());
	    NetESignal*captured = new NetESignal(selectors[offset++]);
	    captured->set_line(*selector);
	    delete selector;
	    selector = captured;
      };
      replace(word_);
      replace(base_);
      replace(dynamic_part_carrier_);

      if (more)
	    offset = more->replace_dynamic_selectors(selectors, offset);
      return offset;
}

void NetAssign_::set_stream_range(ivl_stream_range_t kind, NetExpr*first,
                                  NetExpr*second)
{
      ivl_assert(*this, stream_range_ == IVL_STREAM_RANGE_NONE);
      ivl_assert(*this, first);
      ivl_assert(*this, kind != IVL_STREAM_RANGE_NONE);
      ivl_assert(*this, (kind == IVL_STREAM_RANGE_INDEX) == (second == 0));
      stream_range_ = kind;
      stream_range_first_ = first;
      stream_range_second_ = second;
}

string NetAssign_::get_fileline() const
{
      if (sig_) return sig_->get_fileline();
      else return nest_->get_fileline();
}

NetScope*NetAssign_::scope() const
{
      if (sig_) return sig_->scope();
      else return nest_->scope();
}

void NetAssign_::set_word(NetExpr*r)
{
      ivl_assert(*this, word_ == 0);
      word_ = r;
}

void NetAssign_::set_array_slice(NetExpr*base_word, ivl_type_t slice_type)
{
      ivl_assert(*this, word_ == 0);
      word_ = base_word;
      slice_type_ = slice_type;
}

void NetAssign_::set_array_slice_projection(NetExpr*coordinate,
					   unsigned long stride,
					   unsigned long dimension_width)
{
      ivl_assert(*this, slice_type_ && !slice_coordinate_ && coordinate);
      slice_coordinate_ = coordinate;
      slice_stride_ = stride;
      slice_dim_width_ = dimension_width;
}

NetExpr* NetAssign_::word()
{
      return word_;
}

const NetExpr* NetAssign_::word() const
{
      return word_;
}

const NetExpr* NetAssign_::get_base() const
{
      return base_;
}

ivl_select_type_t NetAssign_::select_type() const
{
      return sel_type_;
}

unsigned NetAssign_::lwidth() const
{
	// This gets me the type of the l-value expression, down to
	// the type of this exact member. net_type() is deliberately nil for
	// a concatenation head, so use lval_type(): falling back to the root
	// signal width makes a wide class/interface property appear one bit
	// wide whenever another l-value follows it.
      ivl_type_t ntype = lval_type();
      if (ntype)
	    return ntype->packed_width();

      return lwid_;
}

ivl_variable_type_t NetAssign_::expr_type() const
{
      ivl_type_t ntype = net_type();
      if (ntype)
	    return ntype->base_type();

	/* net_type() is deliberately nil for a concatenation head. A packed
	 * concatenation is four-state when any leaf is four-state, and two-state
	 * only when every leaf is two-state (IEEE 1800-2023 11.3.4). Using just
	 * the rightmost leaf silently converted X/Z to zero for
	 * {logic_leaf, bit_leaf} compound assignments. */
	if (more) {
	      ivl_variable_type_t aggregate = IVL_VT_NO_TYPE;
	      for (const NetAssign_*cur = this; cur; cur = cur->more) {
		    ntype = cur->lval_type();
		    if (!ntype)
			  continue;
		    ivl_variable_type_t leaf_type = ntype->base_type();
		    if (leaf_type == IVL_VT_LOGIC)
			  return IVL_VT_LOGIC;
		    if (leaf_type == IVL_VT_BOOL)
			  aggregate = IVL_VT_BOOL;
		    else if (aggregate == IVL_VT_NO_TYPE)
			  aggregate = leaf_type;
	      }
	      if (aggregate != IVL_VT_NO_TYPE)
		    return aggregate;
      }

      if (sig_ == 0) {
	    return IVL_VT_NO_TYPE;
      }
      return sig_->data_type();
}

ivl_type_t NetAssign_::net_type() const
{
	// This is a concatenation, it does not have a type
      if (more)
	    return nullptr;

      return lval_type();
}

ivl_type_t NetAssign_::lval_type() const
{

	// An unpacked-array slice presents its sub-array type to the r-value
	// (e.g. `m[i]` of int[2][3] presents int[3]); word_ is the flat base
	// index, but the type must NOT be unwrapped to the scalar element.
      if (slice_type_)
	    return slice_type_;

       // Selected sub-vector can have its own data type
      if (base_)
	    return part_data_type_;

      ivl_type_t ntype;
      if (nest_) {
	    ntype = nest_->net_type();
      } else {
	    ivl_assert(*this, sig_);

	    if (sig_->unpacked_dimensions() && !word_)
		  ntype = sig_->array_type();
	    else
		  ntype = sig_->net_type();
      }

      if (!member_.nil()) {
	    if (const netclass_t *class_type = dynamic_cast<const netclass_t*>(ntype)) {
		  ntype = class_type->get_prop_type(member_idx_);
	    } else if (const netstruct_t *struct_type = dynamic_cast<const netstruct_t*>(ntype)) {
		  const auto&members = struct_type->members();
		  if ((member_idx_ >= 0) && ((size_t)member_idx_ < members.size()))
			ntype = members[member_idx_].net_type;
		  else
			ntype = nullptr;
	    } else if (word_
		       && (dynamic_cast<const netuarray_t*>(ntype)
			   || dynamic_cast<const netdarray_t*>(ntype))) {
		    /* member-of-an-indexed-element (pool[0].x, with pool an
		       array of structs -- a static class property is how
		       this was found): this single-node l-value carries
		       both word_ and member_, and this composition means
		       the WORD selects the element the member resolves
		       against. Unwrap, then retry the member. The common
		       composition (h.arr[0]: member first, then word) is
		       the ordinary path above and stays untouched. */
		  ivl_type_t etype = ntype;
		  if (const netdarray_t *darray = dynamic_cast<const netdarray_t*>(etype))
			etype = darray->element_type();
		  else if (const netuarray_t *uarray = dynamic_cast<const netuarray_t*>(etype))
			etype = uarray->element_type();
		  if (const netstruct_t *element_struct = dynamic_cast<const netstruct_t*>(etype)) {
			const auto&members = element_struct->members();
			if ((member_idx_ >= 0) && ((size_t)member_idx_ < members.size()))
			      return members[member_idx_].net_type;
		  }
		  ntype = nullptr;
	    } else {
		    /* Unresolvable member path: a diagnostic, not an abort
		       (this used to be ivl_assert(0), which turned a merely
		       unsupported l-value shape into a compiler crash --
		       recovery D4). */
		  ntype = nullptr;
	    }
      }

      if (word_ && !(sig_ && sig_->unpacked_dimensions())) {
	    /* For a signal-backed fixed unpacked array, word_ is the
	     * canonical address of the fixed OUTER element.  net_type() has
	     * already returned that element type above, so do not descend a
	     * second time merely because the element happens to be a queue,
	     * dynamic array, or associative array.  A scalar container signal
	     * has no unpacked dimensions; there word_ really is the container
	     * index and still unwraps to the container element type. */
	    if (const netdarray_t *darray = dynamic_cast<const netdarray_t*>(ntype))
		  ntype = darray->element_type();
	    else if (const netuarray_t *uarray = dynamic_cast<const netuarray_t*>(ntype)) {
		  const netranges_t&dims = uarray->static_dimensions();
		  if (nest_ && member_.nil() && dims.size() > 1) {
			netranges_t remaining(dims.begin() + 1, dims.end());
			ntype = new netuarray_t(remaining, uarray->element_type());
		  } else
			ntype = uarray->element_type();
	    } else if (const netqueue_t *queue = dynamic_cast<const netqueue_t*>(ntype))
		  ntype = queue->element_type();
      }

      return ntype;
}

perm_string NetAssign_::name() const
{
      if (sig_) {
	    return sig_->name();
      } else {
	    return perm_string::literal("");
      }
}

NetNet* NetAssign_::sig() const
{
      ivl_assert(*this, sig_ ? nest_ == 0 : nest_ != 0);
      return sig_;
}

bool NetAssign_::is_interface_member() const
{
      if (member_.nil() || member_idx_ < 0)
            return false;

      ivl_type_t owner_type = nest_ ? nest_->net_type()
                                    : sig_ ? sig_->net_type() : 0;
      const netclass_t*owner =
            dynamic_cast<const netclass_t*>(owner_type);
      return owner && owner->is_interface();
}

NetNet* NetAssign_::resolve_interface_member_signal() const
{
      if (!is_interface_member())
            return 0;

      const NetAssign_*owner = nest_ ? nest_ : this;
      NetNet*root = owner->sig_;
      if (!root)
            return 0;

      unsigned root_word = 0;
      if (root->unpacked_dimensions()) {
            const NetEConst*word = owner->word_
                  ? dynamic_cast<const NetEConst*>(owner->word_) : 0;
            if (!word || !word->value().is_defined())
                  return 0;
            unsigned long value = word->value().as_ulong();
            if (value >= root->pin_count())
                  return 0;
            root_word = static_cast<unsigned>(value);
      }

      return root->resolve_interface_member(
            root_word, static_cast<size_t>(member_idx_));
}

void NetAssign_::mark_force_lval()
{
      if (sig_ && !force_lval_)
	    sig_->unregister_lref(this);
      force_lval_ = true;
      if (nest_)
	    nest_->mark_force_lval();
      if (more)
	    more->mark_force_lval();
}

void NetAssign_::set_part(NetExpr*base, unsigned wid,
                          ivl_select_type_t sel_type)
{
      base_ = base;
      lwid_ = wid;
      sel_type_ = sel_type;
}

void NetAssign_::set_part(NetExpr*base, ivl_type_t data_type)
{
      part_data_type_ = data_type;
      set_part(base, part_data_type_->packed_width());
}

void NetAssign_::set_source_select(NetExpr*sel, bool is_bit,
                                   ivl_select_type_t sel_type)
{
      delete source_select_;
      source_select_ = sel;
      source_select_is_bit_ = is_bit;
      source_select_type_ = sel_type;
}

void NetAssign_::set_property(const perm_string&mname, unsigned idx)
{
      member_ = mname;
      member_idx_ = idx;
      if (is_interface_member())
	interface_member_lvals_.insert(this);
}

const set<const NetAssign_*>& NetAssign_::interface_member_lvals()
{
      return interface_member_lvals_;
}

/*
 */
void NetAssign_::turn_sig_to_wire_on_release()
{
      turn_sig_to_wire_on_release_ = true;
}

NetNet* NetAssign_::synth_array_write_token()
{
      if (synth_array_write_token_)
	    return synth_array_write_token_;

      ivl_assert(*this, sig_);
      ivl_assert(*this, sig_->unpacked_dimensions());
      unsigned width = sig_->vector_width();
      const netvector_t*type = new netvector_t(sig_->data_type(), width-1, 0);
      synth_array_write_token_ = new NetNet(
	    sig_->scope(), sig_->scope()->local_symbol(), NetNet::WIRE, type);
      synth_array_write_token_->local_flag(true);
      synth_array_write_token_->set_line(*sig_);
      return synth_array_write_token_;
}

NetArrayDq* NetAssign_::synth_array_write_port() const
{
      return synth_array_write_port_;
}

void NetAssign_::synth_array_write_port(NetArrayDq*port)
{
      ivl_assert(*this, !synth_array_write_port_);
      ivl_assert(*this, port);
      synth_array_write_port_ = port;
}

NetAssignBase::NetAssignBase(NetAssign_*lv, NetExpr*rv)
: lval_(lv), rval_(rv), delay_(0)
{
}

NetAssignBase::~NetAssignBase()
{
      if (proc_cont_previous_)
	    proc_cont_previous_->decr_eref();
      delete rval_;
      delete delay_;
      while (lval_) {
	    NetAssign_*tmp = lval_;
	    lval_ = tmp->more;
	    tmp->more = 0;
	    delete tmp;
      }
}

void NetAssignBase::set_proc_cont_previous(NetNet*previous)
{
      assert(!proc_cont_previous_);
      proc_cont_previous_ = previous;
      previous->incr_eref();
}

NetExpr* NetAssignBase::rval()
{
      return rval_;
}

const NetExpr* NetAssignBase::rval() const
{
      return rval_;
}

void NetAssignBase::set_rval(NetExpr*r)
{
      delete rval_;
      rval_ = r;
}

NetExpr* NetAssignBase::exchange_rval(NetExpr*r)
{
      NetExpr*old = rval_;
      rval_ = r;
      return old;
}

NetAssign_* NetAssignBase::l_val(unsigned idx)
{
      NetAssign_*cur = lval_;
      while (idx > 0) {
	    if (cur == 0)
		  return cur;

	    cur = cur->more;
	    idx -= 1;
      }

      ivl_assert(*this, idx == 0);
      return cur;
}

const NetAssign_* NetAssignBase::l_val(unsigned idx) const
{
      const NetAssign_*cur = lval_;
      while (idx > 0) {
	    if (cur == 0)
		  return cur;

	    cur = cur->more;
	    idx -= 1;
      }

      ivl_assert(*this, idx == 0);
      return cur;
}

unsigned NetAssignBase::l_val_count() const
{
      const NetAssign_*cur = lval_;
      unsigned cnt = 0;
      while (cur) {
	    cnt += 1;
	    cur = cur->more;
      }

      return cnt;
}

unsigned NetAssignBase::lwidth() const
{
      unsigned sum = 0;
      for (const NetAssign_*cur = lval_ ;  cur ;  cur = cur->more)
	    sum += cur->lwidth();
      return sum;
}

void NetAssignBase::set_delay(NetExpr*expr)
{
      delay_ = expr;
}

const NetExpr* NetAssignBase::get_delay() const
{
      return delay_;
}

NetAssign::NetAssign(NetAssign_*lv, NetExpr*rv)
: NetAssignBase(lv, rv), op_(0)
{
}

NetAssign::NetAssign(NetAssign_*lv, char op, NetExpr*rv)
: NetAssignBase(lv, rv), op_(op)
{
}

NetAssign::~NetAssign()
{
}

NetAssignNB::NetAssignNB(NetAssign_*lv, NetExpr*rv, NetEvWait*ev, NetExpr*cnt)
: NetAssignBase(lv, rv)
{
      event_ = ev;
      count_ = cnt;
}

NetAssignNB::~NetAssignNB()
{
      delete event_;
      delete count_;
}

unsigned NetAssignNB::nevents() const
{
      if (event_) return event_->nevents();
      return 0;
}

const NetEvent*NetAssignNB::event(unsigned idx) const
{
      if (event_) return event_->event(idx);
      return 0;
}

const NetExpr*NetAssignNB::get_count() const
{
      return count_;
}

void NetAssignNB::set_repeat_control(std::unique_ptr<RepeatControl> control)
{
      repeat_control_ = std::move(control);
}

const NetExpr*NetAssignNB::source_repeat_count() const
{
      if (!repeat_control_) return nullptr;
      return count_ ? count_ : repeat_control_->optimized_count.get();
}

NetCAssign::NetCAssign(NetAssign_*lv, NetExpr*rv, NetExpr*link_rv)
: NetAssignBase(lv, rv), cassign_link_rval_(link_rv)
{
}

NetCAssign::~NetCAssign()
{
      delete cassign_link_rval_;
}

const NetExpr* NetCAssign::cassign_link_rval() const
{
      return cassign_link_rval_ ? cassign_link_rval_ : rval();
}

NetDeassign::NetDeassign(NetAssign_*l)
: NetAssignBase(l, 0)
{
}

NetDeassign::~NetDeassign()
{
}

NetForce::NetForce(NetAssign_*lv, NetExpr*rv, NetExpr*link_rv)
: NetAssignBase(lv, rv), force_link_rval_(link_rv)
{
}

NetForce::LhsNode::~LhsNode()
{
      for (LhsNode*c : children) delete c;
}

NetForce::~NetForce()
{
      delete lhs_tree_;
      delete force_vpi_rhs_;
      delete force_link_rval_;
}

const NetExpr* NetForce::force_link_rval() const
{
      return force_link_rval_ ? force_link_rval_ : rval();
}

NetRelease::NetRelease(NetAssign_*l)
: NetAssignBase(l, 0)
{
}

static std::map<const NetRelease*, const NetForce::LhsNode*>&release_lhs_trees_()
{
      static std::map<const NetRelease*, const NetForce::LhsNode*> trees;
      return trees;
}

void net_release_set_lhs_tree(const NetRelease*rel, NetForce::LhsNode*tree)
{
      std::map<const NetRelease*, const NetForce::LhsNode*>&trees =
	    release_lhs_trees_();
      std::map<const NetRelease*, const NetForce::LhsNode*>::iterator found =
	    trees.find(rel);
      if (found != trees.end()) {
	    delete found->second;
	    found->second = tree;
      } else if (tree) {
	    trees[rel] = tree;
      }
}

const NetForce::LhsNode* net_release_lhs_tree(const NetRelease*rel)
{
      std::map<const NetRelease*, const NetForce::LhsNode*>&trees =
	    release_lhs_trees_();
      std::map<const NetRelease*, const NetForce::LhsNode*>::iterator found =
	    trees.find(rel);
      return found == trees.end() ? 0 : found->second;
}

NetRelease::~NetRelease()
{
      std::map<const NetRelease*, const NetForce::LhsNode*>&trees =
	    release_lhs_trees_();
      std::map<const NetRelease*, const NetForce::LhsNode*>::iterator found =
	    trees.find(this);
      if (found != trees.end()) {
	    delete found->second;
	    trees.erase(found);
      }
}
