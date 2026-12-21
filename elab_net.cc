/*
 * Copyright (c) 1999-2025 Stephen Williams (steve@icarus.com)
 * Copyright CERN 2012 / Stephen Williams (steve@icarus.com)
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

# include  "PExpr.h"
# include  "PPackage.h"
# include  "netlist.h"
# include  "netmisc.h"
# include  "netstruct.h"
# include  "netparray.h"
# include  "netvector.h"
# include  "compiler.h"

# include  <cstdlib>
# include  <cstring>
# include  <iostream>
# include  "ivl_assert.h"

using namespace std;

/*
 * The concatenation is also OK an an l-value. This method elaborates
 * it as a structural l-value. The return values is the *input* net of
 * the l-value, which may feed via part selects to the final
 * destination. The caller can connect gate outputs to this signal to
 * make the l-value connections.
 */
NetNet* PEConcat::elaborate_lnet_common_(Design*des, NetScope*scope,
					 bool bidirectional_flag,
					 bool var_allowed_in_sv,
					 bool pass_switch_flag,
                                         net_alias_operand_t*alias) const
{
      ivl_assert(*this, scope);

      std::vector<NetNet*> nets(parms_.size());
      unsigned source_errors = des->errors;
      unsigned width = 0;
      unsigned errors = 0;

      if (repeat_) {
	    cerr << repeat_->get_fileline() << ": error: "
	         << "repeat concatenations are not allowed in net l-values."
	         << endl;
	    des->errors += 1;
	    return 0;
      }

	/* Elaborate the operands of the concatenation. */
      if (alias) alias->children.resize(nets.size());
      for (unsigned idx = 0 ;  idx < nets.size() ;  idx += 1) {

	    if (debug_elaborate) {
		  cerr << get_fileline() << ": debug: Elaborate subexpression "
		       << idx << " of " << nets.size() << " l-values: "
		       << *parms_[idx] << endl;
	    }

	    if (parms_[idx] == 0) {
		  cerr << get_fileline() << ": error: Empty expressions "
		       << "not allowed in concatenations." << endl;
		  errors += 1;
		  continue;
	    }

	    if (bidirectional_flag) {
		  if (pass_switch_flag)
			nets[idx] = parms_[idx]->elaborate_pass_net(des, scope,
			                                            var_allowed_in_sv);
		  else if (alias)
			nets[idx] = parms_[idx]->elaborate_bi_net(des, scope,
					  var_allowed_in_sv, &alias->children[idx]);
		  else
			nets[idx] = parms_[idx]->elaborate_bi_net(des, scope,
			                                          var_allowed_in_sv);
	    } else {
		  nets[idx] = parms_[idx]->elaborate_lnet(des, scope, var_allowed_in_sv);
	    }

	    if (nets[idx] == 0) {
                  errors += 1;
            } else if (nets[idx]->data_type() == IVL_VT_REAL) {
		  cerr << parms_[idx]->get_fileline() << ": error: "
		       << "concatenation operand can no be real: "
		       << *parms_[idx] << endl;
		  errors += 1;
		  continue;
	    } else {
                  width += nets[idx]->vector_width();
            }
      }

      if (errors) {
	    des->errors += errors;
	    return 0;
      }

	/* Make the temporary signal that connects to all the
	   operands, and connect it up. Scan the operands of the
	   concat operator from most significant to least significant,
	   which is the order they are given in the concat list. */

      if (alias && source_errors == des->errors && !nets.empty()) {
	    bool described = true;
	    for (const auto& child : alias->children)
		  if (!child.value) { described = false; break; }
	    if (described) {
		  std::unique_ptr<NetEConcat> value(new NetEConcat(
				nets.size(), 1, nets[0]->data_type()));
		  value->set_line(*this);
		  for (unsigned idx = 0; idx < nets.size(); ++idx)
			value->set(idx, alias->children[idx].value.release());
		  alias->value = std::move(value);
		  alias->net = nullptr;
		  alias->selects.clear();
		  alias->unpacked_parent.clear();
		  alias->is_pattern = lvalue_pattern_;
	    }
      }

      const netvector_t*tmp2_vec = new netvector_t(nets[0]->data_type(),width-1,0);
      NetNet*osig = new NetNet(scope, scope->local_symbol(),
			       NetNet::IMPLICIT, tmp2_vec);

	/* Assume that the data types of the nets are all the same, so
	   we can take the data type of any, the first will do. */
      osig->local_flag(true);
      osig->set_line(*this);

      if (bidirectional_flag) {
	    if (debug_elaborate) {
		  cerr << get_fileline() << ": debug: Generating tran(VP) "
		       << "to connect input l-value to subexpressions."
		       << endl;
	    }

	    for (unsigned idx = 0 ; idx < nets.size() ; idx += 1) {
		  unsigned wid = nets[idx]->vector_width();
		  unsigned off = width - wid;
		  NetTran*ps = new NetTran(scope, scope->local_symbol(),
					   osig->vector_width(), wid, off);
		  des->add_node(ps);
		  ps->set_line(*this);

		  connect(ps->pin(0), osig->pin(0));
		  connect(ps->pin(1), nets[idx]->pin(0));

		  ivl_assert(*this, wid <= width);
		  width -= wid;
	    }

      } else {
	    if (debug_elaborate) {
		  cerr << get_fileline() << ": debug: Generating part selects "
		       << "to connect input l-value to subexpressions."
		       << endl;
	    }

	    NetPartSelect::dir_t part_dir = NetPartSelect::VP;

	    for (unsigned idx = 0 ;  idx < nets.size() ;  idx += 1) {
		  unsigned wid = nets[idx]->vector_width();
		  unsigned off = width - wid;
		  NetPartSelect*ps = new NetPartSelect(osig, off, wid, part_dir);
		  des->add_node(ps);
		  ps->set_line(*this);

		  connect(ps->pin(1), osig->pin(0));
		  connect(ps->pin(0), nets[idx]->pin(0));

		  ivl_assert(*this, wid <= width);
		  width -= wid;
	    }
	    ivl_assert(*this, width == 0);
      }

      return osig;
}

NetNet* PEConcat::elaborate_lnet(Design*des, NetScope*scope,
                                 bool var_allowed_in_sv) const
{
      return elaborate_lnet_common_(des, scope, false, var_allowed_in_sv);
}

NetNet* PEConcat::elaborate_bi_net(Design*des, NetScope*scope,
                                   bool var_allowed_in_sv,
                                   net_alias_operand_t*alias) const
{
      if (alias) {
	    alias->net = nullptr;
	    alias->value.reset();
	    alias->selects.clear();
	    alias->unpacked_parent.clear();
	    alias->children.clear();
	    alias->is_pattern = false;
      }
      return elaborate_lnet_common_(des, scope, true, var_allowed_in_sv,
                                    false, alias);
}

NetNet* PEConcat::elaborate_pass_net(Design*des, NetScope*scope,
                                     bool var_allowed_in_sv) const
{
	  return elaborate_lnet_common_(des, scope, true, var_allowed_in_sv, true);
}

bool PEConcat::is_collapsible_net(Design*des, NetScope*scope,
                                  NetNet::PortType port_type) const
{
      ivl_assert(*this, scope);

        // Repeat concatenations are not currently supported.
      if (repeat_)
            return false;

	// Test the operands of the concatenation.
      for (unsigned idx = 0 ;  idx < parms_.size() ;  idx += 1) {

              // Empty expressions are not allowed in concatenations
	    if (parms_[idx] == 0)
                  return false;

	    if (!parms_[idx]->is_collapsible_net(des, scope, port_type))
                  return false;
      }

      return true;
}

/*
 * This private method evaluates the part selects (if any) for the
 * signal. The sig argument is the NetNet already located for the
 * PEIdent name. The midx and lidx arguments are loaded with the
 * results, which may be the whole vector, or a single bit, or
 * anything in between. The values are in canonical indices.
 */
bool PEIdent::eval_part_select_(Design*des, NetScope*scope, const NetNet*sig,
				long&midx, long&lidx) const
{
      list<long> prefix_indices;
      bool rc = calculate_packed_indices_(des, scope, sig, prefix_indices);
      ivl_assert(*this, rc);

      const name_component_t&name_tail = path_.back();
	// Only treat as part/bit selects any index that is beyond the
	// word selects for an array. This is not an array, then
	// dimensions==0 and any index is treated as a select.
      if (name_tail.index.size() <= sig->unpacked_dimensions()) {
	    midx = sig->vector_width()-1;
	    lidx = 0;
	    return true;
      }

      ivl_assert(*this, !name_tail.index.empty());

      const index_component_t&index_tail = name_tail.index.back();

      switch (index_tail.sel) {
	  default:
	    cerr << get_fileline() << ": internal error: "
		 << "Unexpected sel_ value = " << index_tail.sel << endl;
	    ivl_assert(*this, 0);
	    break;

	  case index_component_t::SEL_IDX_DO:
	  case index_component_t::SEL_IDX_UP: {
		NetExpr*tmp_ex = elab_and_eval(des, scope, index_tail.msb, -1, true);
		const NetEConst*tmp = dynamic_cast<NetEConst*>(tmp_ex);
		if (!tmp) {
		      cerr << get_fileline() << ": error: Indexed part select "
		              "base expression must be a constant integral value "
			      "in this context." << endl;
		      cerr << get_fileline() << ":      : This expression "
			      "violates that rule: " << *index_tail.msb << endl;
		      des->errors += 1;
		      return 0;
		}

		  /* The width (a constant) is calculated here. */
		unsigned long wid = 0;
		bool flag = calculate_up_do_width_(des, scope, wid);
		if (! flag) return false;

		  /* We have an undefined index and that is out of range. */
		if (! tmp->value().is_defined()) {
		      delete tmp_ex;
		      if (warn_ob_select) {
			    cerr << get_fileline() << ": warning: "
			         << sig->name();
			    if (sig->unpacked_dimensions() > 0) cerr << "[]";
			    cerr << "['bx";
			    if (index_tail.sel ==
			        index_component_t::SEL_IDX_UP) {
				  cerr << "+:";
			    } else {
				  cerr << "-:";
			    }
			    cerr << wid << "] is always outside the vector."
			         << endl;
		      }
		      return false;
		}

		long midx_val = tmp->value().as_long();

		  // Check whether an unsigned base fits in a 32 bit int.
		  // This ensures correct results for the vlog95 target, and
		  // for the vvp target on LLP64 platforms (Microsoft Windows).
		if (!tmp->has_sign() && (int32_t)midx_val < 0) {
		        // The base is wrapped around.
		      delete tmp_ex;
		      if (warn_ob_select) {
			    cerr << get_fileline() << ": warning: " << sig->name();
			    cerr << "[" << (unsigned long)midx_val
				 << (index_tail.sel == index_component_t::SEL_IDX_UP ? "+:" : "-:")
				 << wid << "] is always outside vector." << endl;
		      }
		      return false;
		}

		delete tmp_ex;

		if (prefix_indices.size()+1 < sig->packed_dims().size()) {
			// Here we are selecting one or more sub-arrays.
			// Make this work by finding the indexed sub-arrays and
			// creating a generated slice that spans the whole range.
		      long loff, moff;
		      unsigned long lwid, mwid;
		      bool mrc, lrc;
		      mrc = sig->sb_to_slice(prefix_indices, midx_val, moff, mwid);
		      if (index_tail.sel == index_component_t::SEL_IDX_UP)
			    lrc = sig->sb_to_slice(prefix_indices, midx_val+wid-1, loff, lwid);
		      else
			    lrc = sig->sb_to_slice(prefix_indices, midx_val-wid+1, loff, lwid);
		      if (!mrc || !lrc) {
			    cerr << get_fileline() << ": error: ";
			    cerr << "Part-select [" << midx_val;
			    if (index_tail.sel == index_component_t::SEL_IDX_UP) {
				  cerr << "+:";
			    } else {
				  cerr << "-:";
			    }
			    cerr << wid << "] exceeds the declared bounds for ";
			    cerr << sig->name();
			    if (sig->unpacked_dimensions() > 0) cerr << "[]";
			    cerr << "." << endl;
			    des->errors += 1;
			    return 0;
		      }
		      ivl_assert(*this, lwid == mwid);

		      if (moff > loff) {
			    lidx = loff;
			    midx = moff + mwid - 1;
		      } else {
			    lidx = moff;
			    midx = loff + lwid - 1;
		      }
		} else {
		      midx = sig->sb_to_idx(prefix_indices, midx_val);

		      if (index_tail.sel == index_component_t::SEL_IDX_UP)
			    lidx = sig->sb_to_idx(prefix_indices, midx_val+wid-1);
		      else
			    lidx = sig->sb_to_idx(prefix_indices, midx_val-wid+1);

		      if (midx < lidx) {
			    long tmpx = midx;
			    midx = lidx;
			    lidx = tmpx;
		      }

			/* Warn about an indexed part select that is out of range. */
		      if (warn_ob_select && (lidx < 0)) {
			    cerr << get_fileline() << ": warning: " << sig->name();
			    if (sig->unpacked_dimensions() > 0) cerr << "[]";
			    cerr << "[" << midx_val;
			    if (index_tail.sel == index_component_t::SEL_IDX_UP) {
				  cerr << "+:";
			    } else {
				  cerr << "-:";
			    }
			    cerr << wid << "] is selecting before vector." << endl;
		      }
		      if (warn_ob_select && (midx >= (long)sig->vector_width())) {
			    cerr << get_fileline() << ": warning: " << sig->name();
			    if (sig->unpacked_dimensions() > 0) {
				  cerr << "[]";
			    }
			    cerr << "[" << midx_val;
			    if (index_tail.sel == index_component_t::SEL_IDX_UP) {
				  cerr << "+:";
			    } else {
				  cerr << "-:";
			    }
			    cerr << wid << "] is selecting after vector." << endl;
		      }

			/* This is completely out side the signal so just skip it. */
		      if (lidx >= (long)sig->vector_width() || midx < 0) {
			    return false;
		      }
		}

		break;
	  }

	  case index_component_t::SEL_PART: {

		long msb, lsb;
		bool part_defined_flag;
		/* bool flag = */ calculate_parts_(des, scope, msb, lsb, part_defined_flag);

		  /* We have an undefined index and that is out of range. */
		if (!part_defined_flag) {
		      if (warn_ob_select) {
			    cerr << get_fileline() << ": warning: "
			         << sig->name();
			    if (sig->unpacked_dimensions() > 0) cerr << "[]";
			    cerr << "['bx] is always outside the vector."
			         << endl;
		      }
		      return false;
		}

		if (prefix_indices.size()+1 < sig->packed_dims().size()) {
		      // Here we have a slice that doesn't have enough indices
		      // to get to a single slice. For example:
		      //    wire [9:0][5:1] foo
		      //      ... foo[4:3] ...
		      // Make this work by finding the indexed slices and
		      // creating a generated slice that spans the whole
		      // range.
		      unsigned long lwid, mwid;
		      bool lrc, mrc;
		      lrc = sig->sb_to_slice(prefix_indices, lsb, lidx, lwid);
		      mrc = sig->sb_to_slice(prefix_indices, msb, midx, mwid);
		      if (!mrc || !lrc) {
			    cerr << get_fileline() << ": error: ";
			    cerr << "Part-select [" << msb << ":" << lsb;
			    cerr << "] exceeds the declared bounds for ";
			    cerr << sig->name();
			    if (sig->unpacked_dimensions() > 0) cerr << "[]";
			    cerr << "." << endl;
			    des->errors += 1;
			    return 0;
		      }
		      ivl_assert(*this, lwid == mwid);
		      midx += mwid - 1;
		} else {
		      lidx = sig->sb_to_idx(prefix_indices, lsb);
		      midx = sig->sb_to_idx(prefix_indices, msb);
	        }

		  /* Detect reversed indices of a part select. */
		if (lidx > midx) {
		      cerr << get_fileline() << ": error: Part select "
			  << sig->name() << "[" << msb << ":"
			  << lsb << "] indices reversed." << endl;
		      cerr << get_fileline() << ":      : Did you mean "
			  << sig->name() << "[" << lsb << ":"
			  << msb << "]?" << endl;
		      des->errors += 1;

		      std::swap(lidx, midx);
		}

		  /* Warn about a part select that is out of range. */
		if (midx >= (long)sig->vector_width() || lidx < 0) {
		      cerr << get_fileline() << ": warning: Part select "
			   << sig->name();
		      if (sig->unpacked_dimensions() > 0) {
			  cerr << "[]";
		      }
		      cerr << "[" << msb << ":" << lsb
			   << "] is out of range." << endl;
		}

		  /* This is completely out side the signal so just skip it. */
		if (lidx >= (long)sig->vector_width() || midx < 0) {
		      return false;
		}
		break;
	  }

	  case index_component_t::SEL_BIT:
	    if (name_tail.index.size() > sig->unpacked_dimensions()) {
		  long msb;
		  bool bit_defined_flag;
		  /* bool flag = */ calculate_bits_(des, scope, msb, bit_defined_flag);

		  /* We have an undefined index and that is out of range. */
		  if (!bit_defined_flag) {
			if (warn_ob_select) {
			      cerr << get_fileline() << ": warning: "
			           << sig->name();
			      if (sig->unpacked_dimensions() > 0) cerr << "[]";
			      cerr << "['bx] is always outside the vector."
			           << endl;
			}
			return false;
		  }


		  if (prefix_indices.size()+2 <= sig->packed_dims().size()) {
			long tmp_loff;
			unsigned long tmp_lwid;
			bool rcl = sig->sb_to_slice(prefix_indices, msb,
						    tmp_loff, tmp_lwid);
                        if(rcl) {
                          midx = tmp_loff + tmp_lwid - 1;
                          lidx = tmp_loff;
                        } else {
                          cerr << get_fileline() << ": error: Index " << sig->name()
                               << "[" << msb << "] is out of range."
                               << endl;
                          des->errors += 1;
                          midx = 0;
                          lidx = 0;
                        }
		  } else {
			midx = sig->sb_to_idx(prefix_indices, msb);
			if (midx >= (long)sig->vector_width()) {
			      cerr << get_fileline() << ": error: Index " << sig->name()
				   << "[" << msb << "] is out of range."
				   << endl;
			      des->errors += 1;
			      midx = 0;
			}
			lidx = midx;
		  }

	    } else {
		  cerr << get_fileline() << ": internal error: "
		       << "Bit select " << path_ << endl;
		  ivl_assert(*this, 0);
		  midx = sig->vector_width() - 1;
		  lidx = 0;
	    }
	    break;
      }

      return true;
}

bool check_unresolved_net_driver(Design*des, const LineInfo&loc,
				 NetNet*sig, unsigned msb, unsigned lsb,
				 unsigned long word, bool repeated)
{
      if (!repeated && !sig->test_part_driven(msb, lsb, word))
	    return true;

      if (sig->user_nettype() && sig->user_nettype()->has_resolution_function()) {
	    // Only an unpacked-struct nettype net is checked here.
	    cerr << loc.get_fileline() << ": sorry: Net `" << sig->name()
		 << "' of a resolved unpacked-struct nettype can only be driven "
		    "by continuous assignments in its own scope." << endl;
      } else {
	    cerr << loc.get_fileline() << ": error: ";
	    if (sig->user_nettype()) {
		  cerr << "Net `" << sig->name() << "' with user-defined nettype `"
		       << sig->declared_user_nettype()->pform_type()->name()
		       << "' cannot have multiple drivers because it has "
			  "no resolution function." << endl;
	    } else {
		  cerr << (sig->coerced_to_uwire() ? "Variable '" : "Unresolved wire '")
		       << sig->name() << "' cannot have multiple drivers." << endl;
	    }
	    if (debug_elaborate) {
		  cerr << loc.get_fileline() << ":\t: Overlap in "
		       << "[" << msb << ":" << lsb << "] (canonical)"
		       << ", widx=" << word << ", vector width="
		       << sig->vector_width() << endl;
	    }
      }
      des->errors += 1;
      return false;
}

/*
 * This is the common code for l-value nets and bi-directional
 * nets. There is very little that is different between the two cases,
 * so most of the work for both is done here.
 */
/* Preserve the declared constant selector coordinates for alias metadata.
   Unsupported or non-constant selectors simply omit the metadata. */
static bool alias_selects_(Design*des, NetScope*scope,
                           const list<index_component_t>&indices,
                           vector<ivl_alias_select_t>&out)
{
      for (const auto&idx : indices) {
            ivl_alias_select_t sel = {};
            switch (idx.sel) {
                case index_component_t::SEL_BIT:
                  sel.type = IVL_ALIAS_INDEX;
                  break;
                case index_component_t::SEL_PART:
                  sel.type = IVL_ALIAS_PART;
                  break;
                case index_component_t::SEL_IDX_UP:
                  sel.type = IVL_ALIAS_INDEXED_UP;
                  break;
                case index_component_t::SEL_IDX_DO:
                  sel.type = IVL_ALIAS_INDEXED_DOWN;
                  break;
                default:
                  return false;
            }
            if (!idx.msb) return false;
            std::unique_ptr<NetExpr> first(elab_and_eval(des, scope, idx.msb,
                                                         -1, true));
            const NetEConst*left = dynamic_cast<const NetEConst*>(first.get());
            if (!left || !left->value().is_defined()) return false;
            sel.first = left->value().as_long();
            if (sel.type != IVL_ALIAS_INDEX) {
                  if (!idx.lsb) return false;
                  std::unique_ptr<NetExpr> second(elab_and_eval(
                        des, scope, idx.lsb, -1, true));
                  const NetEConst*right =
                        dynamic_cast<const NetEConst*>(second.get());
                  if (!right || !right->value().is_defined()) return false;
                  sel.second = right->value().as_long();
            }
            out.push_back(sel);
      }
      return true;
}

NetNet* PEIdent::elaborate_lnet_common_(Design*des, NetScope*scope,
					bool bidirectional_flag,
					bool var_allowed_in_sv,
					bool pass_switch_flag,
					net_alias_operand_t*alias) const
{
      ivl_assert(*this, scope);
      if (alias) {
	    alias->net = nullptr;
	    alias->value.reset();
	    alias->selects.clear();
	    alias->unpacked_parent.clear();
	    alias->children.clear();
	    alias->is_pattern = false;
      }
      unsigned source_errors = des->errors;
      std::vector<ivl_alias_select_t> alias_members;
      std::vector<ivl_alias_select_t> alias_unpacked_members;
      std::string alias_unpacked_parent;

      symbol_search_results sr;
      symbol_search(this, des, scope, path_, lexical_pos_, &sr);
      check_package_unit_value(des, *this, scope, sr);
      if (path_.name.size() > 1)
	    note_virtual_interface_outside_reference(scope, sr.scope);

      if (sr.eve != 0) {
	    cerr << get_fileline() << ": error: named events (" << path_
		 << ") cannot be l-values in continuous "
		 << "assignments." << endl;
	    des->errors += 1;
	    return 0;
      }

      NetNet*sig = sr.net;
      pform_name_t base_path = sr.path_head;
      pform_name_t member_path = sr.path_tail;

	// Built-in unpacked-struct wires use ordinary member NetNets for net
	// resolution.  Retarget a continuous-assignment member l-value before
	// the generic packed-structure offset path processes it.
      const netstruct_t*net_record = sig ? sig->struct_type() : nullptr;
      const bool builtin_unpacked_struct_net = sig
	    && sig->type() == NetNet::WIRE
	    && sig->port_type() == NetNet::NOT_A_PORT
	    && !sig->user_nettype()
	    && sig->unpacked_dimensions() == 0
	    && net_record && !net_record->packed() && !net_record->union_flag();
      if (builtin_unpacked_struct_net && !member_path.empty()) {
	    NetNet*member_parent = sig;
	    NetNet*selected_member = nullptr;
	    bool supported_path = true;
	    std::vector<ivl_alias_select_t> unpacked_members;
	    size_t idx = 0;
	    for (pform_name_t::iterator cur = member_path.begin();
		 cur != member_path.end(); ++cur, ++idx) {
		  name_component_t&component = *cur;
		  const netstruct_t*parent_type = member_parent->struct_type();
		  if (!parent_type || parent_type->packed() || parent_type->union_flag()) {
			supported_path = false;
			break;
		  }
		  unsigned member_idx = parent_type->member_index(component.name);
		  if (member_idx == (unsigned)-1) {
			supported_path = false;
			break;
		  }
		  NetNet*member_net =
			member_parent->resolve_builtin_net_struct_member(member_idx);
		  if (!member_net) {
			supported_path = false;
			break;
		  }
		  const netstruct_t::member_t&member_desc =
			parent_type->members()[member_idx];
		  ivl_alias_select_t unpacked_member = {};
		  unpacked_member.type = IVL_ALIAS_UNPACKED_MEMBER;
		  unpacked_member.member = member_desc.name.str();
		  unpacked_member.member_type = member_desc.net_type;
		  unpacked_members.push_back(unpacked_member);
		  bool last = idx + 1 == member_path.size();
		  if (!last) {
			if (!component.index.empty()
			    || member_net->unpacked_dimensions() != 0) {
			      supported_path = false;
			      break;
			}
			member_parent = member_net;
		  } else if (const netstruct_t*leaf = member_net->struct_type()) {
			if (!leaf->packed()) {
			      supported_path = false;
			      break;
			}
		  }
		  if (last) {
			selected_member = member_net;
		  }
	    }
	    if (!supported_path) {
		  cerr << get_fileline() << ": error: This member path through a "
		       << "built-in unpacked-struct net is not yet supported." << endl;
		  des->errors += 1;
		  return nullptr;
	    }
	    if (alias) {
		  alias_unpacked_parent = sig->name().str();
		  alias_unpacked_members = std::move(unpacked_members);
	    }
	    sig = selected_member;
	    member_path.clear();
      }

      if (pass_switch_flag && sig
	  && sig->type() == NetNet::UNRESOLVED_WIRE) {
	    cerr << get_fileline() << ": error: Unresolved wire `"
	         << sig->name() << "' cannot be connected to a bidirectional "
	         << "terminal of a pass switch." << endl;
	    des->errors += 1;
	    return 0;
      }

      if (sig == 0) {
	    cerr << get_fileline() << ": error: Net " << path_
		 << " is not defined in this context." << endl;
	    if (sr.is_found()) {
		  cerr << sr.scope->get_fileline() << ":      : Found a "
		       << sr.result_type() << " with this name here." << endl;
	    }
	    if (sr.decl_after_use) {
		  cerr << sr.decl_after_use->get_fileline() << ":      : "
			  "A symbol with that name was declared here. "
			  "Check for declaration after use." << endl;
	    }
	    des->errors += 1;
	    return 0;
      }

      if (debug_elaborate) {
	    cerr << get_fileline() << ": " << __func__ << ": "
		 << "Found l-value path_=" << path_
		 << " as sig=" << sig->name()
		 << " base_path=" << base_path
		 << " member_path=" << member_path
		 << " unpacked_dimensions()=" << sig->unpacked_dimensions()
		 << endl;
      }

      if (sig->get_const()) {
	    cerr << get_fileline() << ": error: Continuous assignment to const"
	         << " signal `" << sig->name() << "` is not allowed." << endl;
	    des->errors++;
	    return nullptr;
      }

      /* A user-defined net is one indivisible driven object, whether or not
       * it has a resolver. Reject syntactic member/index selects before the
       * generic struct/array lowering can turn them into independently driven
       * bits. */
      if (sig->user_nettype()
          && (!member_path.empty()
              || (!base_path.empty() && !base_path.back().index.empty()))) {
            cerr << get_fileline() << ": error: Net `" << sig->name()
                 << "' with user-defined nettype `"
                 << sig->declared_user_nettype()->pform_type()->name()
                 << "' cannot be partially driven." << endl;
            des->errors += 1;
            return 0;
      }

      // If this is SystemVerilog and the variable is not yet
      // assigned by anything, then convert it to an unresolved
      // wire.
      //
      // The var->uwire promotion and the "can't drive a variable" error
      // used to live HERE, before the l-value's bit range is known, and
      // gave up whenever peek_lref() was non-zero -- a whole-signal
      // count of behavioural l-values with no bit information. A
      // generate block's processes register their l-values before a
      // module-level continuous assign is elaborated, so
      //
      //     assign data_state[0] = data_i;
      //     for (genvar r = 0; r < N; r++)
      //       always_comb data_state[r+1] = ...;
      //
      // was rejected even though the two drivers touch DIFFERENT
      // elements, which IEEE 1800-2017 6.5 permits -- and the identical
      // design written without the generate, in either textual order,
      // was accepted. The decision tracked elaboration order rather
      // than semantics.
      //
      // Both steps now happen below, once midx/lidx are final, where
      // the question can be asked about the bits actually driven.
      // Nothing between here and there reads sig->type().

      // Some parts below need the tail component. This is a convenient
      // reference to it.
      const name_component_t&path_tail = path_.back();

      // Default part select is the entire word.
      unsigned midx = sig->vector_width()-1, lidx = 0;
      // The default word select is the first.
      long widx = 0;
      // Set this to true if we calculate the word index. This is
      // used to distinguish between unpacked array assignment and
      // array word assignment.
      bool widx_flag = false;
      // A constant prefix of a multi-dimensional unpacked array selects
      // a contiguous run of words. Keep the remaining declared dimensions
      // so the caller sees an array value, not merely its first element.
      bool unpacked_slice_flag = false;
      netranges_t unpacked_slice_dims;
      unsigned long unpacked_slice_count = 0;

      // Detect the net is a structure and there was a method path
      // detected. We have already broken the path_ into the path to
      // the net, and the path of member names. For example, if the
      // path_ is a.b.x.y, we have determined that a.b is a reference
      // to the net, and that x.y are the member_path. So in this case
      // we handle the member_path.
	// The DECLARED type of the member the path finally selects, when
	// the l-value turns out to be a struct member. The synthesized
	// l-value net below is otherwise given a bare vector of the right
	// WIDTH, which loses the member's type -- and PGAssign::elaborate
	// passes that type to the r-value, so an assignment pattern onto
	// `hw2reg.tpm_cap' was matched against a bit count instead of
	// against the struct, and its member names had nowhere to bind.
	// The same pattern in an always_comb was accepted, because the
	// procedural l-value keeps the member type.
      ivl_type_t member_net_type = 0;
	// True when a packed-array member branch has already translated the
	// final component's indices into member_off/member_width. The generic
	// trailing vector select must not apply those same indices again.
      bool trailing_member_index_consumed = false;

      const netstruct_t*struct_type = 0;
      if ((struct_type = sig->struct_type()) && !member_path.empty()) {

	    if (debug_elaborate) {
	          cerr << get_fileline() << ": PEIdent::elaborate_lnet_common_: "
		       << "Signal " << sig->name() << " is a structure, "
		       << "try to match member path " << member_path << endl;
	    }

	    unsigned long member_off = 0;
	    unsigned long member_width = sig->vector_width();

	      // An UNPACKED array of structs, like `o[i].m'. The word
	      // index lives on the BASE path component (`o[i]'), not on
	      // path_tail -- path_tail is the last component of the
	      // whole path, which here is the member `.m' and carries no
	      // index. Without selecting the word, this signal keeps a
	      // pin per array element, PGAssign::elaborate sees
	      // pin_count() > 1 and routes the assignment to the
	      // whole-array path, which then rejects the scalar r-value
	      // with "Can not assign non-array expression ... to array".
	      // Worse, every iteration of a generate loop produced such
	      // a whole-array driver, so N legitimate per-element
	      // assignments were reported as N drivers on one array.
	      // This is the net-side counterpart of the packed-member
	      // l-value work in the canonical-packed-access campaign.
	    if (sig->unpacked_dimensions() > 0 && !base_path.empty()
		&& !base_path.back().index.empty()) {
		  const list<index_component_t>&widx_src = base_path.back().index;
		  if (widx_src.size() < sig->unpacked_dimensions()) {
			cerr << get_fileline() << ": error: Array " << path()
			     << " needs " << sig->unpacked_dimensions()
			     << " indices, but got only " << widx_src.size()
			     << ". (net member)" << endl;
			des->errors += 1;
			return 0;
		  }
		  list<NetExpr*> widx_exprs;
		  list<long> widx_const;
		  indices_flags widx_flags;
		  indices_to_expressions(des, scope, this, widx_src,
					 sig->unpacked_dimensions(), true,
					 widx_flags, widx_exprs, widx_const);
		  if (widx_flags.invalid) {
			return 0;
		  } else if (widx_flags.variable) {
			cerr << get_fileline() << ": error: array '"
			     << sig->name() << "' index must be a constant"
			     << " in this context." << endl;
			des->errors += 1;
			return 0;
		  } else if (widx_flags.undefined) {
			cerr << get_fileline() << ": warning: ignoring"
			     << " undefined l-value array access "
			     << sig->name() << as_indices(widx_exprs) << "."
			     << endl;
			widx = -1;
			widx_flag = true;
		  } else {
			NetExpr*canon = normalize_variable_unpacked(sig, widx_const);
			if (canon == 0) {
			      cerr << get_fileline() << ": warning: ignoring"
				   << " out of bounds l-value array access "
				   << sig->name() << as_indices(widx_const)
				   << "." << endl;
			      widx = -1;
			} else {
			      const NetEConst*cc = dynamic_cast<NetEConst*>(canon);
			      ivl_assert(*this, cc);
			      widx = cc->value().as_long();
			      delete canon;
			}
			widx_flag = true;
		  }
	    }

	    // Might be an array of structs, like a.b[N].x.y. (A packed
	    // array.) Handle that here by taking a part select that
	    // reflects the array index.
	    if (sig->packed_dimensions() > 1) {
		  list<index_component_t>tmp_index = base_path.back().index;
		  index_component_t member_select;
		  member_select.sel = index_component_t::SEL_BIT;
		  member_select.msb = new PENumber(new verinum(member_off));
		  tmp_index.push_back(member_select);
		  NetExpr*packed_base = collapse_array_indices(des, scope, sig, tmp_index);
		  if (debug_elaborate) {
		        cerr << get_fileline() << ": " << __func__ << ": "
			     << "packed_base=" << *packed_base
			     << endl;
		  }

		  long tmp;
		  if (packed_base && eval_as_long(tmp, packed_base)) {
		        member_off = tmp;
			member_width = struct_type->packed_width();
			delete packed_base;
			packed_base = 0;
		  }

		  // Only support constant dimensions here.
		  ivl_assert(*this, packed_base == 0);
	    }

	    // Now run through the member names, possibly nested, to take
	    // further part selects reflected by the member name. So for
	    // example, (.x.y) member x has an offset and width within the
	    // containing vector, and member y an offset and width within
	    // that.
	    pform_name_t use_path = member_path;

	    while (! use_path.empty()) {
	          trailing_member_index_consumed = false;
	          const name_component_t member_comp = use_path.front();
	          const perm_string&member_name = member_comp.name;

		  unsigned long tmp_off;

		  const struct netstruct_t::member_t*member = struct_type->packed_member(member_name, tmp_off);

                  if(!member) {
                    cerr << get_fileline() << ": error: missing element " << path() << endl;
		    des->errors += 1;
		    return 0;
                  }

		  use_path.pop_front();

		  member_off += tmp_off;
		  member_width = member->net_type->packed_width();
		  if (alias) {
			ivl_alias_select_t alias_member = {};
			alias_member.type = IVL_ALIAS_MEMBER;
			alias_member.first = static_cast<long>(tmp_off);
			alias_member.second = static_cast<long>(member_width);
			alias_member.member = member_name.str();
			alias_member.member_type = member->net_type;
			alias_members.push_back(alias_member);
		  }
		    // Remember what was selected. The branches below may
		    // narrow this further (an index into a packed-array
		    // member, a nested struct); the width guard at the
		    // point of use rejects a stale answer.
		  member_net_type = member->net_type;

		  if (const netparray_t*array = dynamic_cast<const netparray_t*> (member->net_type)) {
			  // The member is a PACKED ARRAY, so this path
			  // component carries an index that selects into it
			  // before the walk can continue -- `hw2reg.key[3].d'
			  // with `key' declared as `key_t [31:0]'. Take the
			  // part select the index implies, then step to the
			  // element type so the remaining path components
			  // (here `.d') resolve against it.
			  //
			  // This mirrors what the procedural lvalue path
			  // already does (elaborate_lval_net_packed_member_);
			  // the continuous-assignment path used to fall
			  // through to the else branch below and abort on its
			  // assertion.
			ivl_assert(*this, array->packed());

			if (member_comp.index.empty()) {
				// Whole array selected, no element to step into.
			      struct_type = 0;
			      continue;
			}

			const netranges_t&mem_packed_dims = array->static_dimensions();

			if (member_comp.index.size() > mem_packed_dims.size()) {
			      cerr << get_fileline() << ": error: "
				   << "Too many index expressions for member "
				   << member_name << "." << endl;
			      des->errors += 1;
			      return 0;
			}

			  // Evaluate all but the last index into prefix_indices.
			list<long>prefix_indices;
			if (! evaluate_index_prefix(des, scope, prefix_indices,
						    member_comp.index)) {
			      cerr << get_fileline() << ": error: "
				   << "Array index expressions for member "
				   << member_name << " must be constant here."
				   << endl;
			      des->errors += 1;
			      return 0;
			}

			  // And the last one into a constant long.
			NetExpr*texpr = elab_and_eval(des, scope,
						      member_comp.index.back().msb,
						      -1, true);
			long tmp_idx;
			if (texpr == 0 || !eval_as_long(tmp_idx, texpr)) {
			      cerr << get_fileline() << ": error: "
				   << "Array index expressions for member "
				   << member_name << " must be constant here."
				   << endl;
			      des->errors += 1;
			      delete texpr;
			      return 0;
			}
			delete texpr;

			long loff;
			unsigned long lwid;
			prefix_to_slice(mem_packed_dims, prefix_indices, tmp_idx,
					loff, lwid);

			  // prefix_to_slice works in ELEMENTS; scale to bits.
			ivl_type_t element_type = array->element_type();
			long element_width = element_type->packed_width();

			member_off += loff * element_width;
			member_width = lwid * element_width;
			trailing_member_index_consumed = true;

			  // Step to the element type so the rest of the path
			  // (if any) resolves against it.
			struct_type = dynamic_cast<const netstruct_t*> (element_type);
			if (ivl_type_t selected = packed_type_after_dims(
				      member->net_type, member_comp.index.size()))
			      member_net_type = selected;

		  } else if (const netvector_t*member_vec =
			       dynamic_cast<const netvector_t*>(member->net_type)) {
			if (!member_comp.index.empty()) {
			      NetExpr*member_base = 0;
			      unsigned long member_slice_width = 0;
			      if (!collapse_packed_member_indices(
					des, scope, this, member_vec->packed_dims(),
					member_comp.index, member_base,
					member_slice_width))
				    return 0;
			      long member_base_value = 0;
			      if (!eval_as_long(member_base_value, member_base)) {
				    cerr << get_fileline() << ": error: packed-vector "
					 << "member index must be constant in a "
					 << "continuous-assignment l-value." << endl;
				    des->errors += 1;
				    delete member_base;
				    return 0;
			      }
			      delete member_base;
			      member_off += member_base_value;
			      member_width = member_slice_width;
			      trailing_member_index_consumed = true;
				// A bit/part select of a vector member has the
				// select's plain packed-vector type, even if it
				// happens to cover the member's full width.
			      member_net_type = 0;
			}
			struct_type = 0;

		  } else if (const netstruct_t*tmp_struct = dynamic_cast<const netstruct_t*> (member->net_type)) {
		        struct_type = tmp_struct;
		  } else {
		        struct_type = 0;
		  }

		    // A path component remaining with nothing left to walk
		    // into is malformed input, not an internal error. Say so
		    // instead of aborting the compiler.
		  if (struct_type == 0 && ! use_path.empty()) {
		        cerr << get_fileline() << ": error: "
			     << "Member " << member_name << " of " << path()
			     << " has no member `" << use_path.front().name
			     << "'." << endl;
			des->errors += 1;
			return 0;
		  }
	    }

	    // Look for part selects on the final member. For example if
	    // the path is a.b.x.y[3:0], the end of the member_path will
	    // have an index that needs to be handled.
	    // For now, assume there is unly a single part/bit select, and
	    // assume it's constant.
	    if (member_path.back().index.size() > 0
		&& !trailing_member_index_consumed) {
		  list<index_component_t>tmp_index = member_path.back().index;
		  if (debug_elaborate) {
		        cerr << get_fileline() << ": " << __func__ << ": "
			     << "Process trailing bit/part select. "
			     << "index.size()=" << tmp_index.size()
			     << endl;
		  }
		  ivl_assert(*this, tmp_index.size() == 1);
		  const index_component_t&tail_sel = tmp_index.back();
		  ivl_assert(*this, tail_sel.sel == index_component_t::SEL_PART || tail_sel.sel == index_component_t::SEL_BIT);
		  long tmp_off;
		  unsigned long tmp_wid;
		  bool rc = calculate_part(this, des, scope, tail_sel, tmp_off, tmp_wid);
		  ivl_assert(*this, rc);
		  member_off += tmp_off;
		  member_width = tmp_wid;
		    // The declared member type belongs to `s.member', not to
		    // the explicit `s.member[... ]' selection.
		  member_net_type = 0;
	    }

	    if (debug_elaborate) {
	          cerr << get_fileline() << ": " << __func__ << ": "
		       << "Final, calculated member " << member_path
		       << " offset=" << member_off
		       << " width=" << member_width
		       << endl;
	    }

	    // Rewrite a member select of a packed structure as a
	    // part select of the base variable.
	    lidx = member_off;
	    midx = lidx + member_width - 1;

	    // Elaborate an expression from the packed indices and
	    // the member offset (into the structure) to get a
	    // canonical expression into the packed signal vector.
	    if (sig->packed_dimensions() > 1) {
		  list<index_component_t>tmp_index = base_path.back().index;
		  index_component_t member_select;
		  member_select.sel = index_component_t::SEL_BIT;
		  member_select.msb = new PENumber(new verinum(member_off));
		  tmp_index.push_back(member_select);
		  const NetExpr*packed_base = collapse_array_indices(des, scope, sig, tmp_index);

		  if (debug_elaborate) {
			cerr << get_fileline() << ": PEIdent::elaborate_lnet_common_: "
			     << "packed_base=" << *packed_base
			     << ", member_off=" << member_off << endl;
		  }
	    }

      } else if (gn_system_verilog() && sig->unpacked_dimensions() > 0 && path_tail.index.empty()) {

	      // In this case, we are doing a continuous assignment to
	      // an unpacked array. The NetNet representation is a
	      // NetNet with a pin for each array element, so there is
	      // nothing more needed here.
	      //
	      // This can come up from code like this:
	      //   logic [...] data [0:3];
	      //   assign data = ...;
	      // In this case, "sig" is "data", and sig->pin_count()
	      // is 4 to account for the unpacked size.
	    if (debug_elaborate) {
		  cerr << get_fileline() << ": PEIdent::elaborate_lnet_common_: "
		       << "Net assign to unpacked array \"" << sig->name()
		       << "\" with " << sig->pin_count() << " elements." << endl;
	    }

      } else if (sig->unpacked_dimensions() > 0) {

	    list<long> unpacked_indices_const;

	      // A constant partial prefix selects a fixed unpacked subarray.
	      // Runtime-selected subarrays need scatter/gather machinery and are
	      // deliberately left loud for now.
	    if (path_tail.index.size() < sig->unpacked_dimensions()) {
		  if (!gn_system_verilog() || path_tail.index.empty()) {
			cerr << get_fileline() << ": error: Array " << path()
			     << " needs " << sig->unpacked_dimensions() << " indices,"
			     << " but got only " << path_tail.index.size()
			     << ". (net)" << endl;
			des->errors += 1;
			return 0;
		  }

		  for (const index_component_t&idx : path_tail.index) {
			if (idx.sel != index_component_t::SEL_BIT) {
			      cerr << get_fileline() << ": error: an unpacked-array"
				   << " subarray prefix must use integral element"
				   << " indices." << endl;
			      des->errors += 1;
			      return 0;
			}
		  }

		  list<NetExpr*> unpacked_indices;
		  indices_flags flags;
		  indices_to_expressions(des, scope, this, path_tail.index,
				 path_tail.index.size(), true, flags,
				 unpacked_indices, unpacked_indices_const);
		  for (NetExpr*idx : unpacked_indices)
			delete idx;

		  if (flags.invalid)
			return 0;
		  if (flags.variable) {
			cerr << get_fileline() << ": sorry: a run-time selected"
			     << " unpacked subarray is not yet supported in this"
			     << " continuous-assignment l-value." << endl;
			des->errors += 1;
			return 0;
		  }
		  if (flags.undefined) {
			cerr << get_fileline() << ": warning: ignoring undefined"
			     << " l-value unpacked-subarray access " << path()
			     << "." << endl;
			return 0;
		  }

		  NetExpr*base_expr = normalize_variable_unpacked(
			sig, unpacked_indices_const);
		  const NetEConst*base_const =
			dynamic_cast<const NetEConst*>(base_expr);
		  if (!base_const || !base_const->value().is_defined()) {
			cerr << get_fileline() << ": warning: ignoring out of bounds"
			     << " l-value unpacked-subarray access " << path()
			     << "." << endl;
			delete base_expr;
			return 0;
		  }

		  widx = base_const->value().as_long();
		  delete base_expr;
		  size_t used_dims = path_tail.index.size();
		  const netranges_t&dims = sig->unpacked_dims();
		  for (size_t dim = used_dims; dim < dims.size(); dim += 1)
			unpacked_slice_dims.push_back(dims[dim]);
		  unpacked_slice_count = netrange_width(unpacked_slice_dims);
		  if (widx < 0 || widx >= (long)sig->pin_count()
		      || unpacked_slice_count == 0
		      || unpacked_slice_count > sig->pin_count() - (unsigned long)widx) {
			cerr << get_fileline() << ": warning: ignoring out of bounds"
			     << " l-value unpacked-subarray access " << path()
			     << "." << endl;
			return 0;
		  }
		  widx_flag = true;
		  unpacked_slice_flag = true;
	    }

	    if (!unpacked_slice_flag) {
	      // Evaluate all the index expressions into an
	      // "unpacked_indices" array.
	    list<NetExpr*>unpacked_indices;
	    indices_flags flags;
	    indices_to_expressions(des, scope, this,
				   path_tail.index, sig->unpacked_dimensions(),
				   true,
				   flags,
				   unpacked_indices,
				   unpacked_indices_const);

	    if (flags.invalid) {
		  return 0;

	    } else if (flags.variable) {
		  cerr << get_fileline() << ": error: array '" << sig->name()
		       << "' index must be a constant in this context." << endl;
		  des->errors += 1;
		  return 0;

	    } else if (flags.undefined) {
		  cerr << get_fileline() << ": warning: "
		       << "ignoring undefined l-value array access "
		       << sig->name() << as_indices(unpacked_indices)
		       << "." << endl;
		  widx = -1;
		  widx_flag = true;

	    } else {
		  NetExpr*canon_index = 0;
		  ivl_assert(*this, unpacked_indices_const.size() == sig->unpacked_dimensions());
		  canon_index = normalize_variable_unpacked(sig, unpacked_indices_const);

		  if (canon_index == 0) {
			cerr << get_fileline() << ": warning: "
			     << "ignoring out of bounds l-value array access "
			     << sig->name() << as_indices(unpacked_indices_const)
			     << "." << endl;
			widx = -1;
			widx_flag = true;

		  } else {
			const NetEConst*canon_const = dynamic_cast<NetEConst*>(canon_index);
			ivl_assert(*this, canon_const);

			widx = canon_const->value().as_long();
			widx_flag = true;
			delete canon_index;
		  }
	    }

	    if (debug_elaborate)
		  cerr << get_fileline() << ": debug: Use [" << widx << "]"
		       << " to index l-value array." << endl;

	      /* The array has a part/bit select at the end. */
	    if (path_tail.index.size() > sig->unpacked_dimensions()) {
		  if (sig->get_scalar()) {
		        cerr << get_fileline() << ": error: "
		             << "can not select part of ";
			if (sig->data_type() == IVL_VT_REAL) cerr << "real";
			else cerr << "scalar";
			cerr << " array word: " << sig->name()
			     << as_indices(unpacked_indices_const) << endl;
		        des->errors += 1;
		        return 0;
		  }

		  long midx_tmp, lidx_tmp;
		  if (! eval_part_select_(des, scope, sig, midx_tmp, lidx_tmp))
		        return 0;

		  if (lidx_tmp < 0) {
		        cerr << get_fileline() << ": sorry: part selects "
		                "straddling the start of signal (" << path_
		             << ") are not currently supported." << endl;
		        des->errors += 1;
		        return 0;
		  }
		  midx = midx_tmp;
		  lidx = lidx_tmp;
	    }
	    }

      } else if (!path_tail.index.empty()) {
	    if (debug_elaborate) {
		  cerr << get_fileline() << ": PEIdent::elaborate_lnet_common_: "
		       << "path_tail.index.size()=" << path_tail.index.size()
		       << endl;
	    }

	      // There are index expressions on the name, so this is a
	      // bit/slice select of the name. Calculate a canonical
	      // part select.

	    if (sig->get_scalar()) {
		  cerr << get_fileline() << ": error: "
		       << "can not select part of ";
		  if (sig->data_type() == IVL_VT_REAL) cerr << "real: ";
		  else cerr << "scalar: ";
		  cerr << sig->name() << endl;
		  des->errors += 1;
		  return 0;
	    }

	    long midx_tmp, lidx_tmp;
	    if (! eval_part_select_(des, scope, sig, midx_tmp, lidx_tmp))
		  return 0;

	    if (lidx_tmp < 0) {
		  cerr << get_fileline() << ": sorry: part selects "
		          "straddling the start of signal (" << path_
                       << ") are not currently supported." << endl;
		  des->errors += 1;
		  return 0;
	    }
	    midx = midx_tmp;
	    lidx = lidx_tmp;
      }

      unsigned subnet_wid = midx-lidx+1;

	/* A select is semantically significant even when it spans every bit
	   of the physical signal. In particular, a bit/part select of an enum
	   is an unsigned packed vector, while the unselected object retains
	   its enum type. Count indices beyond the unpacked word selectors as
	   packed selects; a member path is likewise an explicit selection. */
      bool explicit_vector_select = !member_path.empty()
	    || path_tail.index.size() > sig->unpacked_dimensions();

	/* A select through every outer dimension of a packed array can leave
	   a declared struct/enum element type. Keep that type on the temporary
	   l-value net, just as the procedural l-value path does. Otherwise a
	   continuous assignment such as `assign table[i] = '{member: value}'
	   gives the assignment pattern only a flattened bit-vector context. */
      if (!member_net_type && member_path.empty()
	  && !path_tail.index.empty()) {
	    size_t skip = sig->unpacked_dimensions();
	    size_t packed_used = 0;
	    bool exact_elements = true;
	    for (list<index_component_t>::const_iterator cur =
		       path_tail.index.begin(); cur != path_tail.index.end(); ++cur) {
		  if (skip > 0) {
			skip -= 1;
			continue;
		  }
		  if (cur->sel != index_component_t::SEL_BIT) {
			exact_elements = false;
			break;
		  }
		  packed_used += 1;
	    }
	    if (exact_elements && packed_used > 0) {
		  ivl_type_t elem = packed_type_after_dims(sig->net_type(),
							 packed_used);
		  if (elem && elem->packed()
		      && elem->packed_width() == (long)subnet_wid
		      && dynamic_cast<const netvector_t*>(elem) == 0)
			member_net_type = elem;
	    }
      }

	long selected_word_base = widx_flag ? widx : 0;
	unsigned long selected_word_count = unpacked_slice_flag
	      ? unpacked_slice_count : (widx_flag ? 1 : sig->pin_count());

      if (sig->user_nettype()) {
            bool partial_drive = explicit_vector_select || widx_flag
                  || unpacked_slice_flag || midx != sig->vector_width()-1
                  || lidx != 0 || selected_word_count != sig->pin_count();
            if (partial_drive) {
                  cerr << get_fileline() << ": error: Net `" << sig->name()
                       << "' with user-defined nettype `"
                       << sig->declared_user_nettype()->pform_type()->name()
                       << "' cannot be partially driven." << endl;
                  des->errors += 1;
                  return 0;
            }
      }

	/* Keep original words as variable storage when an unpacked output
	   connection also drives this array. The normal l-net lowering still
	   supplies the value, strength and delay to the selected bridge. */
      if (!bidirectional_flag && var_allowed_in_sv && gn_var_can_be_uwire()
	  && retains_variable_array_storage(sig)) {
	    if (selected_word_base < 0
		|| static_cast<unsigned long>(selected_word_base) >= sig->pin_count())
		  return nullptr;
	    vector<unsigned> words;
	    words.reserve(selected_word_count);
	    for (unsigned long idx = 0; idx < selected_word_count; ++idx)
		  words.push_back(selected_word_base + idx);
	    if (!reserve_variable_array_driver(des, *this, sig, midx, lidx,
					       std::move(words)))
		  return nullptr;

	    const netranges_t dims = unpacked_slice_flag ? unpacked_slice_dims
		  : widx_flag ? netranges_t() : sig->unpacked_dims();
	    ivl_type_t type = sig->net_type();
	    if (subnet_wid != sig->vector_width() || explicit_vector_select) {
		  type = member_net_type;
		  if (!type || type->packed_width() != (long)subnet_wid)
			type = new netvector_t(sig->data_type(), subnet_wid - 1, 0);
	    }
	    return make_variable_array_driver_bridge(des, scope, *this, sig, dims,
						    type, selected_word_base, lidx);
      }

	bool procedural_overlap = false;
	for (unsigned long word = 0; word < selected_word_count; word += 1) {
	      if (sig->test_part_procedurally_driven(
		    midx, lidx, selected_word_base + word)) {
		    procedural_overlap = true;
		    break;
	      }
	}
	if (procedural_overlap) {
	      extern bool synthesis;
	      const NetScope*instance = sig->scope();
	      bool unsafe_candidate = gn_commercial_unsafe_flag && !synthesis
		&& var_allowed_in_sv && sig->type() == NetNet::REG
		&& instance && instance->is_interface() && instance->parent()
		&& sig->unpacked_dimensions() == 0 && sig->pin_count() == 1
		&& selected_word_base == 0 && selected_word_count == 1
		&& lidx == 0 && midx == sig->vector_width()-1;
	      if (unsafe_candidate) {
		/* The task-call graph is incomplete until all roots and late
		   bodies elaborate. Reserve this concrete member now, then
		   prove every overlapping write dead at the final pass. */
		ivl_unsafe_defer_interface_driver(sig, this);
	      } else {
		cerr << get_fileline() << ": error: Variable '" << sig->name()
		     << "' cannot have continuous and procedural drivers on the"
		     << " same bits." << endl;
		des->errors += 1;
		return nullptr;
	      }
	}

	/* Now that the driven bits and words are known and a behavioural
	   overlap has been rejected, decide whether this variable can become
	   an unresolved wire (see the note where this test used to live). */
      if (gn_var_can_be_uwire() && var_allowed_in_sv
	  && (sig->type() == NetNet::REG)) {
	    sig->type(NetNet::UNRESOLVED_WIRE);
	    sig->set_variable_uwire();
      }

	/* Don't allow registers as assign l-values. */
      if (sig->type() == NetNet::REG) {
	    cerr << get_fileline() << ": error: Variable '" << sig->name()
	         << "' cannot be driven by a ";
	    if (var_allowed_in_sv) cerr << "continuous assignment/module";
	    else cerr << "primitive";
	    if (gn_var_can_be_uwire()) {
		  cerr << " or continuous assignment with non-default strength." << endl;
	    } else {
		  cerr << "." << endl;
		  if (var_allowed_in_sv) {
			cerr << get_fileline() << ":      : "
			     << "This is allowed when SystemVerilog is enabled."
			     << endl;
		  }
	    }
	    des->errors += 1;
	    return nullptr;
      }

	/* Check if the l-value bits are double-driven. */

      if (sig->type() == NetNet::UNRESOLVED_WIRE) {
	    ivl_assert(*this, widx_flag || (widx == 0));
	    for (unsigned long idx = 0; idx < selected_word_count; idx += 1) {
		  if (!check_unresolved_net_driver(des, *this, sig, midx, lidx,
						   selected_word_base + idx))
			return 0;
	    }
	    for (unsigned long idx = 0; idx < selected_word_count; idx += 1) {
		  bool overlap = sig->test_and_set_part_driver(
			midx, lidx, selected_word_base + idx);
		  ivl_assert(*this, !overlap);
	    }
	    if (sig->coerced_to_uwire()) {
		  ivl_note_clocking_output_continuous_write(sig, this);
		  if (sig->scope() && sig->scope()->is_interface()
		      && sig->scope()->parent())
			ivl_note_interface_continuous_member(sig, this);
	    }
      }

      /* Keep the declared whole net for alias statement metadata before the
	   delayed-net substitution below replaces it with the raw driver. */
      if (alias && source_errors == des->errors) {
	    bool have = false;
	    bool selectors_ok = true;
	    std::vector<ivl_alias_select_t> selects;
	    const name_component_t&sel_tail = path_tail;
	    if (!alias_unpacked_members.empty()) {
		  selects = alias_unpacked_members;
		  selectors_ok = alias_selects_(des, scope, sel_tail.index, selects);
		  if (selectors_ok) have = true;
	    } else if (member_path.empty() && sel_tail.index.empty()) {
		  if (sig->unpacked_dimensions() == 0 && !explicit_vector_select)
			have = true;
	    } else if (member_path.empty()) {
		  selectors_ok = alias_selects_(des, scope, sel_tail.index, selects);
		  if (selectors_ok) {
			if (sig->unpacked_dimensions() > 0) {
			      size_t nsel = sel_tail.index.size();
			      if (widx_flag && widx >= 0
				  && (nsel >= sig->unpacked_dimensions()
				      || (unpacked_slice_flag && unpacked_slice_count == 1)))
				have = true;
			} else {
			      have = true;
			}
		  }
	    } else {
		  if (!base_path.empty())
			selectors_ok = alias_selects_(des, scope,
						  base_path.back().index, selects);
		  size_t member_idx = 0;
		  for (const auto& member : member_path) {
			if (!selectors_ok || member_idx >= alias_members.size()) {
			      selectors_ok = false;
			      break;
			}
			selects.push_back(alias_members[member_idx++]);
			if (!alias_selects_(des, scope, member.index, selects))
			      selectors_ok = false;
		  }
		  if (member_idx != alias_members.size()) selectors_ok = false;
		  if (selectors_ok) have = true;
	    }
	    if (have && selectors_ok && source_errors == des->errors) {
		  NetExpr*value = sig->unpacked_dimensions()
			? new NetESignal(sig, new NetEConst(verinum(widx)))
			: new NetESignal(sig);
		  if (explicit_vector_select)
			value = new NetESelect(value,
				new NetEConst(verinum(lidx)), subnet_wid);
		  value->set_line(*this);
		  alias->net = sig;
		  alias->value.reset(value);
		  alias->selects = std::move(selects);
		  alias->unpacked_parent = std::move(alias_unpacked_parent);
	    }
      }

	/* A net declaration delay is a boundary after the declared net's
       * drivers resolve. All structural l-values therefore drive the hidden
       * raw net, while expression reads continue to find the declared,
       * delayed NetNet through the scope symbol table. */
      /* Port collapsing can chain dominated inner nets to a delay domain in
       * an enclosing scope. Follow the outward chain to its canonical raw
       * resolver. The links are acyclic by construction: ownership only
       * moves from an inner scope to a dominating outer scope. */
      while (NetNet*raw = sig->net_delay_driver()) {
	    ivl_assert(*this, raw != sig);
	    sig = raw;
      }

      if (sig->unpacked_dimensions() > 0 && unpacked_slice_flag) {
	    NetNet*view = new NetNet(scope, scope->local_symbol(),
				 NetNet::WIRE, unpacked_slice_dims,
				 sig->net_type());
	    view->set_line(*this);
	    view->local_flag(true);
	    for (unsigned long pin = 0; pin < view->pin_count(); pin += 1)
		  connect(view->pin(pin), sig->pin(widx + pin));
	    return view;

      } else if (sig->unpacked_dimensions() > 0 && widx_flag) {
	    if (widx < 0 || widx >= (long) sig->pin_count())
		  return 0;
	    NetNet*tmp = new NetNet(scope, scope->local_symbol(),
				    sig->type(), sig->net_type());
	    tmp->set_line(*this);
	    tmp->local_flag(true);
	    connect(sig->pin(widx), tmp->pin(0));
	    sig = tmp;

	  } else if (sig->unpacked_dimensions() > 0) {

	      // If this turns out to be an l-value unpacked array,
	      // then let the caller handle it. It will probably be
	      // converted into an array of assignments.
	    return sig;
      }

	/* Use a NetPartSelect node when the desired l-value is narrower or
	   when the source spelling explicitly selected a packed range/member.
	   The latter must not be skipped merely because its width matches the
	   original vector: doing so leaks the whole object's named type into
	   the r-value assignment context. */

      if (subnet_wid != sig->vector_width() || explicit_vector_select) {
	      /* If we are processing a tran or inout, then the
		 partselect is bi-directional. Otherwise, it is a
		 Part-to-Vector select. */

	    if (debug_elaborate)
		  cerr << get_fileline() << ": debug: "
		       << "Elaborate lnet part select "
		       << sig->name()
		       << "[base=" << lidx
		       << " wid=" << subnet_wid <<"]"
		       << endl;

	      // Keep the member's DECLARED type when this select is
	      // exactly that member -- the width test is what makes that
	      // safe, since a member walk that then indexed into a packed
	      // array leaves a type wider than the slice actually taken.
	      // Everything else gets the bare vector it always got.
	    ivl_type_t use_type = 0;
	    if (member_net_type
		&& member_net_type->packed_width() == (long)subnet_wid)
		  use_type = member_net_type;
	    if (!use_type)
		  use_type = new netvector_t(sig->data_type(), subnet_wid-1, 0);

	    NetNet*subsig = new NetNet(sig->scope(),
				       sig->scope()->local_symbol(),
				       NetNet::WIRE, use_type);
	    subsig->local_flag(true);
	    subsig->set_line(*this);

	    if (bidirectional_flag) {
		    // Make a tran(VP)
		  NetTran*sub = new NetTran(scope, scope->local_symbol(),
					    sig->vector_width(),
					    subnet_wid, lidx);
		  sub->set_line(*this);
		  des->add_node(sub);
		  connect(sub->pin(0), sig->pin(0));
		  connect(sub->pin(1), subsig->pin(0));

	    } else {
		  NetPartSelect*sub = new NetPartSelect(sig, lidx, subnet_wid,
							NetPartSelect::PV);
		  des->add_node(sub);
		  sub->set_line(*this);
		  connect(sub->pin(0), subsig->pin(0));
	    }
	    sig = subsig;
      }

      return sig;
}

/*
 * Identifiers in continuous assignment l-values are limited to wires
 * and that ilk. Detect registers and memories here and report errors.
 */
NetNet* PEIdent::elaborate_lnet(Design*des, NetScope*scope,
                                bool var_allowed_in_sv) const
{
      return elaborate_lnet_common_(des, scope, false, var_allowed_in_sv);
}

NetNet* PEIdent::elaborate_bi_net(Design*des, NetScope*scope,
                                  bool var_allowed_in_sv,
                                  net_alias_operand_t*alias) const
{
      return elaborate_lnet_common_(des, scope, true, var_allowed_in_sv,
				    false, alias);
}

NetNet* PEIdent::elaborate_pass_net(Design*des, NetScope*scope,
                                    bool var_allowed_in_sv) const
{
      return elaborate_lnet_common_(des, scope, true, var_allowed_in_sv, true);
}

/*
 * This method is used to elaborate identifiers that are ports to a
 * scope. The scope is presumed to be that of the module that has the
 * port. This elaboration is done inside the module, and is only done
 * to PEIdent objects. This method is used by elaboration of a module
 * instantiation (PGModule::elaborate_mod_) to get NetNet objects for
 * the port.
 */
NetNet* PEIdent::elaborate_subport(Design*des, NetScope*scope) const
{
      ivl_assert(*this, scope->type() == NetScope::MODULE);
      NetNet*sig = des->find_signal(scope, path_.name);
      if (sig == 0) {
	    cerr << get_fileline() << ": error: no wire/reg " << path_
		 << " in module " << scope_path(scope) << "." << endl;
	    des->errors += 1;
	    return 0;
      }

	/* Check the port_type of the signal to make sure it is really
	   a port, and its direction is resolved. */
      switch (sig->port_type()) {
	  case NetNet::PINPUT:
	  case NetNet::POUTPUT:
	  case NetNet::PINOUT:
	  case NetNet::PREF:
	    break;

	      /* If the name matches, but the signal is not a port,
		 then the user declared the object but there is no
		 matching input/output/inout declaration. */

	  case NetNet::NOT_A_PORT:
	    cerr << get_fileline() << ": error: signal " << path_ << " in"
		 << " module " << scope_path(scope) << " is not a port." << endl;
	    cerr << get_fileline() << ":      : Are you missing an input/"
		 << "output/inout declaration?" << endl;
	    des->errors += 1;
	    return 0;

	      /* This should not happen. A PWire can only become
		 PIMPLICIT if this is a UDP reg port, and the make_udp
		 function should turn it into an output.... I think. */

	  case NetNet::PIMPLICIT:
	    cerr << get_fileline() << ": internal error: signal " << path_
		 << " in module " << scope_path(scope) << " is left as "
		 << "port type PIMPLICIT." << endl;
	    des->errors += 1;
	    return 0;
      }

      long midx;
      long lidx;

      if (debug_elaborate) {
	    cerr << get_fileline() << ": PEIdent::elaborate_subport: "
		 << "path_ = \"" << path_
		 << "\", unpacked_dimensions=" << sig->unpacked_dimensions()
		 << ", port_type()=" << sig->port_type() << endl;
      }

      if (sig->unpacked_dimensions() && !gn_system_verilog()) {
	    cerr << get_fileline() << ": error: "
		 << "Ports cannot be unpacked arrays. Try enabling SystemVerilog support." << endl;
	    des->errors += 1;
	    return 0;
      }

	// There cannot be parts to an unpacked array, so process this
	// simply as an unpacked array.
      if (sig->unpacked_dimensions()) {
	    if (debug_elaborate) {
		  cerr << get_fileline() << ": PEIdent::elaborate_subport: "
		       << "path_=\"" << path_
		       << "\" is an unpacked array with " << sig->pin_count()
		       << " elements." << endl;
	    }
	    scope->add_module_port_net(sig);
	    return sig;
      }

	/* Evaluate the part/bit select expressions, to get the part
	   select of the signal that attaches to the port. Also handle
	   range and direction checking here. */

      if (! eval_part_select_(des, scope, sig, midx, lidx))
	    return 0;

      /* A selected input variable is driven by the port connection. Use the
         ordinary continuous-lvalue path so that the variable is promoted and
         the selected bits participate in driver conflict checks. */
      if (sig->port_type() == NetNet::PINPUT && gn_var_can_be_uwire()
          && (sig->type() == NetNet::REG || sig->coerced_to_uwire())
          && !path_.name.back().index.empty()) {
            PEIdent target(path_.name, UINT_MAX);
            target.set_line(*this);
            NetNet*port = target.elaborate_lnet(des, scope, true);
            if (!port) return 0;
            port->port_type(NetNet::PINPUT);
            scope->add_module_port_net(port);
            return port;
      }

	/* If this is a part select of the entire signal (or no part
	   select at all) then we're done. */
      if ((lidx == 0) && (midx == (long)sig->vector_width()-1)) {
	    scope->add_module_port_net(sig);
	    return sig;
      }

      unsigned swid = abs(midx - lidx) + 1;
      ivl_assert(*this, swid > 0 && swid < sig->vector_width());

      const netvector_t*tmp2_vec = new netvector_t(sig->data_type(),swid-1,0);
      NetNet*tmp = new NetNet(scope, scope->local_symbol(),
			      NetNet::WIRE, tmp2_vec);
      tmp->port_type(sig->port_type());
      tmp->set_line(*this);
      tmp->local_flag(true);
      NetNode*ps = 0;
      switch (sig->port_type()) {

	  case NetNet::PINPUT:
	    ps = new NetPartSelect(sig, lidx, swid, NetPartSelect::PV);
	    connect(tmp->pin(0), ps->pin(0));
	    sig = tmp;
	    break;

	  case NetNet::POUTPUT:
	    ps = new NetPartSelect(sig, lidx, swid, NetPartSelect::VP);
	    connect(tmp->pin(0), ps->pin(0));
	    sig = tmp;
	    break;

	  case NetNet::PREF:
	      // For the purposes of module ports, treat ref ports
	      // just like inout ports.
	  case NetNet::PINOUT:
	    ps = new NetTran(scope, scope->local_symbol(), sig->vector_width(),
			     swid, lidx);
	    connect(sig->pin(0), ps->pin(0));
	    connect(tmp->pin(0), ps->pin(1));
	    sig = tmp;
	    break;

	  default:
	    ivl_assert(*this, 0);
	    break;
      }

      ps->set_line(*this);
      des->add_node(ps);

      scope->add_module_port_net(sig);
      return sig;
}

NetNet*PEIdent::elaborate_unpacked_net(Design*des, NetScope*scope,
				       ivl_type_t target_type) const
{
      symbol_search_results sr;
      symbol_search(this, des, scope, path_, lexical_pos_, &sr);
      if (!sr.net && sr.par_val && target_type) {
	    NetExpr*value = elaborate_expr(des, scope, target_type, NO_FLAGS);
	    if (!value)
		  return nullptr;
	    NetNet*result = value->synthesize(des, scope, value);
	    delete value;
	    return result;
      }
      if (!sr.net) {
	    cerr << get_fileline() << ": error: Net " << path_
		 << " is not defined in this context." << endl;
	    if (sr.is_found()) {
		  cerr << sr.scope->get_fileline() << ":      : Found a "
		       << sr.result_type() << " with this name here." << endl;
	    }
	    if (sr.decl_after_use) {
		  cerr << sr.decl_after_use->get_fileline() << ":      : "
			  "A symbol with that name was declared here. "
			  "Check for declaration after use." << endl;
	    }
	    des->errors += 1;
	    return nullptr;
      }

      check_package_unit_value(des, *this, scope, sr);
      const name_component_t&name_tail = path_.back();
      if (!name_tail.index.empty()) {
	    const netuarray_t*target_array =
		  dynamic_cast<const netuarray_t*>(target_type);
	    const netranges_t&source_dims = sr.net->unpacked_dims();
	    unsigned used_dims = name_tail.index.size();
	    if (target_array && used_dims > 0
		&& used_dims < source_dims.size()
		&& target_array->static_dimensions().size()
		     == source_dims.size() - used_dims) {
		  list<NetExpr*>index_exprs;
		  list<long>index_consts;
		  indices_flags flags;
		  indices_to_expressions(des, scope, this, name_tail.index,
					 used_dims, true, flags,
					 index_exprs, index_consts);
		  if (!flags.invalid && !flags.undefined && !flags.variable) {
			NetExpr*base_expr = normalize_variable_unpacked(
			      sr.net, index_consts);
			const NetEConst*base_const =
			      dynamic_cast<const NetEConst*>(base_expr);
			if (base_const) {
			      long base = base_const->value().as_long();
			      netranges_t slice_dims;
			      for (size_t dim = used_dims ; dim < source_dims.size();
				   dim += 1)
				slice_dims.push_back(source_dims[dim]);
			      bool shape_ok = netrange_equivalent(
				    slice_dims, target_array->static_dimensions());
			      bool type_ok = sr.net->net_type()->type_equivalent(
				    target_array->element_type());
			      if (shape_ok && type_ok) {
				    NetNet*view = new NetNet(
					  scope, scope->local_symbol(),
					  NetNet::IMPLICIT, slice_dims,
					  sr.net->net_type());
				    view->set_line(*this);
				    view->local_flag(true);
				    for (unsigned pin = 0 ; pin < view->pin_count();
					 pin += 1)
					  connect(view->pin(pin),
						  sr.net->pin(base + pin));
				    delete base_expr;
				    return view;
			      }
			}
			delete base_expr;
		  }
	    }
	    /* IEEE 1800-2017/2023: a range select on a single-dimension
	       fixed unpacked array (e.g. `arr[hi:lo]`) selects a contiguous
	       sub-array of the same element type -- a different index shape
	       than the partial-index case above (same dimension count,
	       fewer elements, rather than fewer dimensions -- SEL_PART/
	       SEL_IDX_UP/SEL_IDX_DO rather than a plain SEL_BIT). Reuse the
	       existing fixed-array-slice decoder, already relied on for
	       function/task arguments, concatenation operands, and lvalues,
	       instead of reimplementing bound/direction checking here. */
	    if (target_array && source_dims.size() == 1) {
		  fixed_uarray_slice_t slice;
		  int rc = decode_fixed_uarray_slice(des, scope, *this, this,
						     false, slice);
		  if (rc < 0)
			return nullptr;
		  if (rc > 0) {
			netranges_t slice_dims;
			slice_dims.push_back(slice.selected_range);
			bool shape_ok = netrange_equivalent(
			      slice_dims, target_array->static_dimensions());
			bool type_ok = slice.element_type
			      && slice.element_type->type_equivalent(
				    target_array->element_type());
			if (shape_ok && type_ok) {
			      NetNet*view = new NetNet(
				    scope, scope->local_symbol(),
				    NetNet::IMPLICIT, slice_dims,
				    sr.net->net_type());
			      view->set_line(*this);
			      view->local_flag(true);
			      for (unsigned pin = 0 ; pin < view->pin_count();
				   pin += 1)
				    connect(view->pin(pin),
					    sr.net->pin(slice.canonical_base + pin));
			      return view;
			}
		  }
	    }
	    cerr << get_fileline() << ": sorry: Array slices are not yet "
	         << "supported for continuous assignment." << endl;
	    des->errors += 1;
	    return nullptr;
      }

      return sr.net;
}

bool PEIdent::is_collapsible_net(Design*des, NetScope*scope,
                                 NetNet::PortType port_type) const
{
      ivl_assert(*this, scope);

	/* A selected actual needs the ordinary directional port connection
	   machinery to preserve its bit mapping. Collapsing the underlying whole
	   net would erase the selection and can reflect an output back into the
	   child as a structural driver. */
      for (const name_component_t&component : path_.name) {
            if (!component.index.empty())
                  return false;
      }

      symbol_search_results sr;
      symbol_search(this, des, scope, path_.name, lexical_pos_, &sr);

      if (sr.eve != 0)
            return false;

      NetNet*sig = sr.net;

      if (sig == 0)
            return false;

      ivl_assert(*this, sig);

	/* If this is SystemVerilog and the variable is not yet
	   assigned by anything, then convert it to an unresolved
	   wire. */
      if (gn_var_can_be_uwire() &&
          (sig->type() == NetNet::REG) &&
          (sig->peek_eref() == 0) &&
          (port_type == NetNet::POUTPUT)) {
	    sig->type(NetNet::UNRESOLVED_WIRE);
      }

      if (sig->type() == NetNet::UNRESOLVED_WIRE && sig->pin(0).is_linked())
            return false;

      if (sig->type() == NetNet::REG)
            return false;

      return true;
}
