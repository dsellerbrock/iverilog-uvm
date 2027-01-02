/*
 * Copyright (c) 2000-2025 Stephen Williams (steve@icarus.com)
 * Copyright CERN 2013 / Stephen Williams (steve@icarus.com)
 * Copyright (c) 2016 CERN Michele Castellana (michele.castellana@cern.ch)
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
# include  "StringHeap.h"
# include  "t-dll.h"
# include  "discipline.h"
# include  "netclass.h"
# include  "netdarray.h"
# include  "netenum.h"
# include  "netparray.h"
# include  "netqueue.h"
# include  "netscalar.h"
# include  "netstruct.h"
# include  "netvector.h"
# include  "sv_vpi_user.h"
# include  "Module.h"
# include  "PClass.h"
# include  "pform_types.h"
# include  "PConfig.h"
# include  <algorithm>
# include  <cstdlib>
# include  <cstdio>
# include  <cstring>
# include  <map>
# include  <sstream>
# include  "config.h"
# ifdef HAVE_EXECINFO_H
#  include  <execinfo.h>
# endif
# include  "ivl_alloc.h"

using namespace std;

static StringHeap api_strings;
static map<ivl_nexus_t,const char*> api_nexus_names;

/* THE FOLLOWING ARE FUNCTIONS THAT ARE CALLED FROM THE TARGET. */

extern "C" ivl_island_t ivl_branch_island(ivl_branch_t net)
{
      assert(net);
      return net->island;
}

extern "C" ivl_nexus_t ivl_branch_terminal(ivl_branch_t net, int idx)
{
      assert(net);
      assert(idx >= 0);
      assert(idx < 2);
      return net->pins[idx];
}
extern "C" const char*ivl_design_delay_sel(ivl_design_t des)
{
      assert(des);
      assert(des->self);
      return des->self->get_delay_sel();
}

extern "C" const char*ivl_design_flag(ivl_design_t des, const char*key)
{
      assert(des);
      assert(des->self);
      return des->self->get_flag(key);
}

extern "C" int ivl_design_process(ivl_design_t des,
				  ivl_process_f func,
				  void*cd)
{
      assert(des);
      for (ivl_process_t idx = des->threads_;  idx;  idx = idx->next_) {
	    int rc = (func)(idx, cd);
	    if (rc != 0)
		  return rc;
      }

      return 0;
}

extern "C" ivl_scope_t ivl_design_root(ivl_design_t des)
{
      cerr << "ANACHRONISM: ivl_design_root called. "
       "Use ivl_design_roots instead." << endl;
      assert(des);
      assert (des->roots.size() > 0);
      return des->roots[0];
}

extern "C" void ivl_design_roots(ivl_design_t des, ivl_scope_t **scopes,
				 unsigned int *nscopes)
{
      assert(des);
      assert (nscopes && scopes);

	/* A target that opts out of target-side graph materialization receives
	   a valid skeletal design. Make the empty-root API result explicit
	   instead of taking element zero of an empty vector. */
      if (des->packages.empty() && des->roots.empty()) {
	    *scopes = 0;
	    *nscopes = 0;
	    return;
      }

      if (des->root_scope_list.size() == 0) {
	    size_t fill = 0;
	    des->root_scope_list.resize(des->packages.size() + des->roots.size());

	    for (size_t idx = 0 ; idx < des->packages.size() ; idx += 1)
		  des->root_scope_list[fill++] = des->packages[idx];
	    for (size_t idx = 0 ; idx < des->roots.size() ; idx += 1)
		  des->root_scope_list[fill++] = des->roots[idx];
      }

      *scopes = &des->root_scope_list[0];
      *nscopes = des->root_scope_list.size();
}

extern "C" int ivl_design_time_precision(ivl_design_t des)
{
      assert(des);
      return des->time_precision;
}

extern "C" unsigned ivl_design_consts(ivl_design_t des)
{
      assert(des);
      return des->consts.size();
}

extern "C" ivl_net_const_t ivl_design_const(ivl_design_t des, unsigned idx)
{
      assert(des);
      assert(idx < des->consts.size());
      return des->consts[idx];
}

extern "C" unsigned ivl_design_disciplines(ivl_design_t des)
{
      assert(des);
      return des->disciplines.size();
}

extern "C" ivl_discipline_t ivl_design_discipline(ivl_design_t des, unsigned idx)
{
      assert(des);
      assert(idx < des->disciplines.size());
      return des->disciplines[idx];
}

extern "C" ivl_dis_domain_t ivl_discipline_domain(ivl_discipline_t net)
{
      assert(net);
      return net->domain();
}

extern "C" ivl_nature_t ivl_discipline_flow(ivl_discipline_t net)
{
      assert(net);
      return net->flow();
}

extern "C" const char* ivl_discipline_name(ivl_discipline_t net)
{
      assert(net);
      return net->name();
}

extern "C" ivl_nature_t ivl_discipline_potential(ivl_discipline_t net)
{
      assert(net);
      return net->potential();
}

extern "C" ivl_expr_type_t ivl_expr_type(ivl_expr_t net)
{
      if (net == 0)
	    return IVL_EX_NONE;
      return static_cast<ivl_expr_type_t>(net->type_);
}

extern "C" const char*ivl_expr_file(ivl_expr_t net)
{
      assert(net);
      return dll_target_expr_file(net->location_);
}

extern "C" unsigned ivl_expr_lineno(ivl_expr_t net)
{
      assert(net);
      return static_cast<unsigned>(net->location_);
}

extern "C" uint64_t ivl_expr_sfunc_source_id(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      return net->u_.sfunc_.source_id_;
}

extern "C" long ivl_expr_array_slice_base(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_SLICE);
      return net->u_.array_slice_.canonical_base;
}

extern "C" unsigned long ivl_expr_array_slice_count(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_SLICE);
      return net->u_.array_slice_.count;
}

extern "C" long ivl_expr_array_slice_left(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_SLICE);
      return net->u_.array_slice_.left;
}

extern "C" long ivl_expr_array_slice_right(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_SLICE);
      return net->u_.array_slice_.right;
}

extern "C" ivl_variable_type_t ivl_const_type(ivl_net_const_t net)
{
      assert(net);
      return net->type;
}

extern "C" const char*ivl_const_basename(ivl_net_const_t net)
{
      return net->name;
}

extern "C" const char*ivl_const_bits(ivl_net_const_t net)
{
      assert(net);
      switch (net->type) {

	  case IVL_VT_BOOL:
	  case IVL_VT_LOGIC:
	  case IVL_VT_STRING:
	    if (net->width_ <= sizeof(net->b.bit_))
		  return net->b.bit_;
	    else
		  return net->b.bits_;

	  default:
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_const_delay(ivl_net_const_t net, unsigned transition)
{
      assert(net);
      assert(transition < 3);
      return net->delay ? net->delay[transition] : 0;
}

extern "C" const char*ivl_const_file(ivl_net_const_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_const_lineno(ivl_net_const_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_nexus_t ivl_const_nex(ivl_net_const_t net)
{
      assert(net);
      return net->pin_;
}

extern "C" double ivl_const_real(ivl_net_const_t net)
{
      assert(net);
      assert(net->type == IVL_VT_REAL);
      return net->b.real_value;
}

extern "C" ivl_scope_t ivl_const_scope(ivl_net_const_t net)
{
      assert(net);
      return net->scope;
}

extern "C" int ivl_const_signed(ivl_net_const_t net)
{
      assert(net);
      return net->signed_;
}

extern "C" int ivl_const_event_synchronous(ivl_net_const_t net)
{
      assert(net);
      return net->event_synchronous;
}

extern "C" unsigned ivl_const_width(ivl_net_const_t net)
{
      assert(net);
      return net->width_;
}

extern "C" unsigned ivl_enum_names(ivl_enumtype_t net)
{
      assert(net);
      return net->size();
}

extern "C" const char* ivl_enum_name(ivl_enumtype_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->size());
      return net->name_at(idx);
}

extern "C" const char* ivl_enum_bits(ivl_enumtype_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->size());
      return net->bits_at(idx);
}

extern "C" ivl_variable_type_t ivl_enum_type(ivl_enumtype_t net)
{
      assert(net);
      return net->base_type();
}

extern "C" ivl_type_t ivl_enum_base_type(ivl_enumtype_t net)
{
      assert(net);
      return net->base_type_obj();
}

extern "C" unsigned ivl_enum_width(ivl_enumtype_t net)
{
      assert(net);
      return net->packed_width();
}

extern "C" int ivl_enum_signed(ivl_enumtype_t net)
{
      assert(net);
      return net->get_signed();
}

extern "C" const char*ivl_enum_file(ivl_enumtype_t net)
{
      assert(net);
      return net->get_file().str();
}

extern "C" unsigned ivl_enum_lineno(ivl_enumtype_t net)
{
      assert(net);
      return net->get_lineno();
}

extern "C" const char* ivl_event_name(ivl_event_t net)
{
      assert(net);
      static char*name_buffer = 0;
      static unsigned name_size = 0;

      ivl_scope_t scope = net->scope;
      const char*sn = ivl_scope_name(scope);

      unsigned need = strlen(sn) + 1 + strlen(net->name) + 1;
      if (need > name_size) {
	    name_buffer = static_cast<char*>(realloc(name_buffer, need));
	    name_size = need;
      }

      strcpy(name_buffer, sn);
      char*tmp = name_buffer + strlen(sn);
      *tmp++ = '.';
      strcpy(tmp, net->name);

      cerr << "ANACHRONISM: Call to anachronistic ivl_event_name." << endl;

      return name_buffer;
}

extern "C" const char* ivl_event_basename(ivl_event_t net)
{
      assert(net);
      return net->name;
}

extern "C" const char*ivl_event_file(ivl_event_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_event_lineno(ivl_event_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_scope_t ivl_event_scope(ivl_event_t net)
{
      assert(net);
      return net->scope;
}

extern "C" ivl_lifetime_t ivl_event_lifetime(ivl_event_t net)
{
      assert(net);
      return net->lifetime;
}

extern "C" int ivl_event_class_declaration(ivl_event_t net, int*declaration_only)
{
      *declaration_only = net->declaration_only;
      return net->class_declaration;
}

extern "C" unsigned ivl_event_is_array(ivl_event_t net)
{
      assert(net);
      return net->is_array;
}

extern "C" unsigned ivl_event_array_base(ivl_event_t net)
{
      assert(net);
      return net->array_base;
}

extern "C" unsigned ivl_event_array_count(ivl_event_t net)
{
      assert(net);
      return net->array_count;
}

extern "C" long ivl_event_array_msb(ivl_event_t net)
{
      assert(net);
      return net->array_msb;
}

extern "C" long ivl_event_array_lsb(ivl_event_t net)
{
      assert(net);
      return net->array_lsb;
}

extern "C" unsigned ivl_event_nany(ivl_event_t net)
{
      assert(net);
      return net->nany;
}

extern "C" ivl_nexus_t ivl_event_any(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->nany);
      return net->pins[idx];
}

extern "C" int ivl_event_any_is_obj_handle_change(ivl_event_t net,
                                                    unsigned idx)
{
      assert(net);
      assert(idx < net->nany);
      assert(net->any_is_obj_handle_change.size() == net->nany);
      return net->any_is_obj_handle_change[idx] ? 1 : 0;
}

extern "C" unsigned ivl_event_nedg(ivl_event_t net)
{
      assert(net);
      return net->nedg;
}

extern "C" ivl_nexus_t ivl_event_edg(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->nedg);
      return net->pins[net->nany + net->nneg + net->npos + idx];
}

extern "C" unsigned ivl_event_nneg(ivl_event_t net)
{
      assert(net);
      return net->nneg;
}

extern "C" ivl_nexus_t ivl_event_neg(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->nneg);
      return net->pins[net->nany + idx];
}

extern "C" unsigned ivl_event_npos(ivl_event_t net)
{
      assert(net);
      return net->npos;
}

extern "C" ivl_nexus_t ivl_event_pos(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->npos);
      return net->pins[net->nany + net->nneg + idx];
}

extern "C" int ivl_event_is_vif_posedge(ivl_event_t net)
{
      assert(net);
      return net->is_vif_posedge ? 1 : 0;
}

extern "C" int ivl_event_is_vif_negedge(ivl_event_t net)
{
      assert(net);
      return net->is_vif_negedge ? 1 : 0;
}

extern "C" int ivl_event_is_vif_anyedge(ivl_event_t net)
{
      assert(net);
      return net->is_vif_anyedge ? 1 : 0;
}

extern "C" unsigned ivl_event_vif_N(ivl_event_t net)
{
      assert(net);
      return net->vif_N;
}

extern "C" unsigned ivl_event_vif_M(ivl_event_t net)
{
      assert(net);
      return net->vif_M;
}

extern "C" unsigned ivl_event_vif_member_word(ivl_event_t net)
{
      assert(net);
      return net->vif_member_word;
}

extern "C" unsigned ivl_event_vif_pre_N(ivl_event_t net)
{
      assert(net);
      return net->vif_pre_N;
}

extern "C" unsigned ivl_event_vif_path_count(ivl_event_t net)
{
      assert(net);
      return net->vif_path.size();
}

extern "C" unsigned ivl_event_vif_path_index(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->vif_path.size());
      return net->vif_path[idx];
}

extern "C" unsigned ivl_event_vif_root_pin(ivl_event_t net)
{
      assert(net);
      return net->vif_root_pin;
}

extern "C" ivl_expr_t ivl_event_vif_object_expr(ivl_event_t net)
{
      assert(net);
      return net->vif_object_expr;
}

extern "C" ivl_nexus_t ivl_event_vif_validity(ivl_event_t net)
{
      assert(net);
      return net->vif_validity;
}

extern "C" int ivl_event_is_obj_mutation(ivl_event_t net)
{
      assert(net);
      return net->is_obj_mutation ? 1 : 0;
}

extern "C" unsigned ivl_event_obj_N(ivl_event_t net)
{
      assert(net);
      return net->obj_N;
}

extern "C" unsigned ivl_event_obj_pre_N(ivl_event_t net)
{
      assert(net);
      return net->obj_pre_N;
}

extern "C" unsigned ivl_event_obj_mutation_count(ivl_event_t net)
{
      assert(net);
      return net->obj_mutation_paths.size();
}

extern "C" unsigned ivl_event_obj_mutation_N(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].obj_N;
}

extern "C" unsigned ivl_event_obj_mutation_pre_N(ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].obj_pre_N;
}

extern "C" unsigned ivl_event_obj_mutation_root_pin(ivl_event_t net,
                                                      unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].root_pin;
}

extern "C" unsigned ivl_event_obj_mutation_property_N(ivl_event_t net,
                                                        unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].property_N;
}

extern "C" unsigned ivl_event_obj_mutation_property_word(ivl_event_t net,
                                                           unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].property_word;
}

extern "C" ivl_expr_t ivl_event_obj_mutation_property_word_expr(
      ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].property_word_expr;
}

extern "C" unsigned ivl_event_obj_mutation_property_bit(ivl_event_t net,
                                                          unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].property_bit;
}

extern "C" ivl_expr_t ivl_event_obj_mutation_property_bit_expr(
      ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].property_bit_expr;
}

extern "C" ivl_expr_t ivl_event_obj_mutation_owner_expr(
      ivl_event_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->obj_mutation_paths.size());
      return net->obj_mutation_paths[idx].owner_expr;
}

extern "C" ivl_expr_t ivl_event_observer_expr(ivl_event_t net)
{
      assert(net);
      return net->observer_expr;
}

extern "C" unsigned ivl_event_observer_edge(ivl_event_t net)
{
      assert(net);
      return net->observer_edge;
}

extern "C" const char* ivl_expr_bits(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_NUMBER);
      return net->u_.number_.bits_;
}

extern "C" ivl_branch_t ivl_expr_branch(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_BACCESS);
      return net->u_.branch_.branch;
}

extern "C" ivl_scope_t ivl_expr_def(ivl_expr_t net)
{
      assert(net);

      switch (net->type_) {

	  case IVL_EX_UFUNC:
	    return net->u_.ufunc_.def;

	  default:
	    assert(0);
      }

      return 0;
}

extern "C" unsigned ivl_expr_is_super_call(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_UFUNC);
      return net->super_call_;
}

extern "C" uint64_t ivl_expr_delay_val(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_DELAY);
      return net->u_.delay_.value;
}

extern "C" double ivl_expr_dvalue(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_REALNUM);
      return net->u_.real_.value;
}

extern "C" ivl_enumtype_t ivl_expr_enumtype(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ENUMTYPE);
      return net->u_.enumtype_.type;
}

extern "C" ivl_type_t ivl_expr_net_type(ivl_expr_t net)
{
      assert(net);
      return net->net_type;
}

extern "C" const char* ivl_expr_name(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {

	  case IVL_EX_SFUNC:
	    return net->u_.sfunc_.name_;

	  case IVL_EX_SIGNAL:
	    return ivl_signal_basename(net->u_.signal_.sig);

	  case IVL_EX_ARRAY_SLICE:
	    return ivl_signal_basename(net->u_.array_slice_.sig);

	  case IVL_EX_PROPERTY:
	      { ivl_signal_t sig = ivl_expr_signal(net);
		ivl_type_t use_type;
		if (sig) {
		      use_type = ivl_signal_net_type(sig);
		} else {
		      ivl_expr_t base = ivl_expr_oper2(net);
		      use_type = base ? ivl_expr_net_type(base) : 0;
		      if (!use_type && base
			  && ivl_expr_type(base) == IVL_EX_SIGNAL) {
			ivl_signal_t base_sig = ivl_expr_signal(base);
			if (base_sig) use_type = ivl_signal_net_type(base_sig);
		      }
		}
		if (!use_type) return "<nested>";
		unsigned idx = ivl_expr_property_idx(net);
		return ivl_type_prop_name(use_type, idx);
	      }

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_nature_t ivl_expr_nature(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_BACCESS);
      return net->u_.branch_.nature;
}

extern "C" char ivl_expr_opcode(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_EX_BINARY:
	    return net->u_.binary_.op_;

	  case IVL_EX_UNARY:
	    return net->u_.unary_.op_;

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" unsigned ivl_expr_two_state_part_incdec(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_UNARY);
      return net->u_.unary_.two_state_part_incdec_;
}

extern "C" ivl_expr_t ivl_expr_oper1(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_EX_BINARY:
	    return net->u_.binary_.lef_;

	  case IVL_EX_PROPERTY:
	    return net->u_.property_.index;

	  case IVL_EX_SELECT:
	    return net->u_.select_.expr_;

	  case IVL_EX_UNARY:
	    return net->u_.unary_.sub_;

	  case IVL_EX_UNION_TAG:
	    return net->u_.union_tag_.value;

	  case IVL_EX_MEMORY:
	    return net->u_.memory_.idx_;

	  case IVL_EX_NEW:
	    return net->u_.new_.size;

	  case IVL_EX_SHALLOWCOPY:
	    return net->u_.shallow_.dest;

	  case IVL_EX_SIGNAL:
	    return net->u_.signal_.word;

	  case IVL_EX_TERNARY:
	    return net->u_.ternary_.cond;

	  default:
	    assert(0);
      }

      return 0;
}

extern "C" ivl_expr_t ivl_expr_oper2(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_EX_BINARY:
	    return net->u_.binary_.rig_;

	  case IVL_EX_NEW:
	    return net->u_.new_.init_val;

	  case IVL_EX_PROPERTY:
	    return net->property_signal_ ? 0
		 : net->u_.property_.source.base;

	  case IVL_EX_SELECT:
	    return net->u_.select_.base_;

	  case IVL_EX_SHALLOWCOPY:
	    return net->u_.shallow_.src;

	  case IVL_EX_TERNARY:
	    return net->u_.ternary_.true_e;

	  default:
	    assert(0);
      }

      return 0;
}

extern "C" ivl_expr_t ivl_expr_oper3(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {

	  case IVL_EX_TERNARY:
	    return net->u_.ternary_.false_e;

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_parameter_t ivl_expr_parameter(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_EX_NUMBER:
	    return net->u_.number_.parameter;
	  case IVL_EX_STRING:
	    return net->u_.string_.parameter;
	  case IVL_EX_REALNUM:
	    return net->u_.real_.parameter;
	  default:
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_expr_parm(ivl_expr_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {

	  case IVL_EX_ARRAY_PATTERN:
	    assert(idx < net->u_.array_pattern_.parms);
	    return net->u_.array_pattern_.parm[idx];

	  case IVL_EX_CONCAT:
	    assert(idx < net->u_.concat_.parms);
	    return net->u_.concat_.parm[idx];

	  case IVL_EX_SFUNC:
	    assert(idx < net->u_.sfunc_.parms);
	    return net->u_.sfunc_.parm[idx];

	  case IVL_EX_UFUNC:
	    assert(idx < net->u_.ufunc_.parms);
	    return net->u_.ufunc_.parm[idx];

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_expr_parms(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {

	  case IVL_EX_ARRAY_PATTERN:
	    return net->u_.array_pattern_.parms;

	  case IVL_EX_CONCAT:
	    return net->u_.concat_.parms;

	  case IVL_EX_SFUNC:
	    return net->u_.sfunc_.parms;

	  case IVL_EX_UFUNC:
	    return net->u_.ufunc_.parms;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_expr_condition(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_PATTERN);
      return net->u_.array_pattern_.condition;
}

extern "C" ivl_expr_t ivl_expr_true_pattern(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_PATTERN);
      return net->u_.array_pattern_.true_pattern;
}

extern "C" ivl_expr_t ivl_expr_false_pattern(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_PATTERN);
      return net->u_.array_pattern_.false_pattern;
}

extern "C" ivl_lval_t ivl_expr_ref_lval(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      return net->u_.sfunc_.ref_lval;
}

extern "C" ivl_lval_t ivl_expr_ref_lval2(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      return net->u_.sfunc_.ref_lval2;
}

extern "C" ivl_lval_t ivl_expr_ref_lval_at(ivl_expr_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      assert(idx < net->u_.sfunc_.ref_lval_count);
      return net->u_.sfunc_.ref_lvals[idx];
}

extern "C" unsigned ivl_expr_ref_lval_count(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      return net->u_.sfunc_.ref_lval_count;
}

extern "C" ivl_scope_t ivl_expr_vif_method(ivl_expr_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      assert(idx < net->u_.sfunc_.vif_methods);
      return net->u_.sfunc_.vif_method[idx];
}

extern "C" unsigned ivl_expr_vif_methods(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      return net->u_.sfunc_.vif_methods;
}

extern "C" int ivl_expr_vif_parm_is_default(ivl_expr_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_EX_SFUNC);
      assert(idx < net->u_.sfunc_.parms);
      return net->u_.sfunc_.vif_parm_default
	   && net->u_.sfunc_.vif_parm_default[idx];
}

extern "C" int ivl_expr_union_active_member(ivl_expr_t net)
{
      assert(net);
      if (net->type_ != IVL_EX_ARRAY_PATTERN)
	    return -1;
      return net->u_.array_pattern_.union_active_member;
}

extern "C" unsigned ivl_expr_repeat(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_CONCAT);
      return net->u_.concat_.rept;
}

extern "C" ivl_event_t ivl_expr_event(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_EVENT);
      return net->u_.event_.event;
}

extern "C" ivl_scope_t ivl_expr_sequence_scope(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SEQUENCE);
      return net->u_.sequence_.scope;
}

extern "C" unsigned ivl_expr_sequence_index(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SEQUENCE);
      return net->u_.sequence_.index;
}

extern "C" ivl_scope_t ivl_expr_property_ref_scope(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_PROPERTY_REF);
      return net->u_.property_ref_.scope;
}

extern "C" unsigned ivl_expr_property_ref_index(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_PROPERTY_REF);
      return net->u_.property_ref_.index;
}

extern "C" int ivl_expr_property_idx(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_PROPERTY);
      return net->u_.property_.prop_idx;
}

extern "C" ivl_scope_t ivl_expr_scope(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SCOPE);
      return net->u_.scope_.scope;
}

extern "C" unsigned ivl_expr_vif_binds(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SCOPE);
      return net->u_.scope_.nbinds;
}

extern "C" ivl_signal_t ivl_expr_vif_bind(ivl_expr_t net, unsigned idx,
					  unsigned*pid)
{
      assert(net);
      assert(net->type_ == IVL_EX_SCOPE);
      assert(idx < net->u_.scope_.nbinds);
      *pid = net->u_.scope_.bind_pid[idx];
      return net->u_.scope_.bind_sig[idx];
}

extern "C" ivl_select_type_t ivl_expr_sel_type(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SELECT);
      return net->u_.select_.sel_type_;
}

extern "C" ivl_expr_t ivl_expr_select_source(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SELECT);
      return net->u_.select_.src_;
}

extern "C" unsigned char ivl_expr_select_source_kind(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SELECT);
      return net->u_.select_.src_kind_;
}

extern "C" int ivl_expr_explicit_cast(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SELECT);
      return net->u_.select_.explicit_cast_ ? 1 : 0;
}

extern "C" int ivl_expr_sign_cast(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_SELECT);
      return net->u_.select_.sign_cast_ ? 1 : 0;
}

extern "C" unsigned ivl_expr_array_pattern_order(ivl_expr_t net,
						 unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_EX_ARRAY_PATTERN);
      if (net->u_.array_pattern_.order)
	    return net->u_.array_pattern_.order[idx];
      return idx;
}

extern "C" ivl_signal_t ivl_expr_signal(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {

	  case IVL_EX_SIGNAL:
	  case IVL_EX_ARRAY:
	    return net->u_.signal_.sig;

	  case IVL_EX_ARRAY_SLICE:
	    return net->u_.array_slice_.sig;

	  case IVL_EX_PROPERTY:
	    return net->property_signal_
		 ? net->u_.property_.source.sig : 0;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" int ivl_expr_signed(ivl_expr_t net)
{
      assert(net);
      return net->signed_;
}

extern "C" int ivl_expr_sized(ivl_expr_t net)
{
      assert(net);
      return net->sized_;
}

extern "C" const char* ivl_expr_string(ivl_expr_t net)
{
      assert(net);
      assert(net->type_ == IVL_EX_STRING);
      return net->u_.string_.value_;
}

extern "C" unsigned long ivl_expr_uvalue(ivl_expr_t net)
{
      assert(net);
      switch (net->type_) {

	  case IVL_EX_ULONG:
	    return net->u_.ulong_.value;

	  case IVL_EX_NUMBER: {
		unsigned long val = 0;
		for (unsigned long idx = 0 ;  idx < net->width_ ;  idx += 1) {
		      if (net->u_.number_.bits_[idx] == '1')
			    val |= 1UL << idx;
		}

		return val;
	  }

	  default:
	    assert(0);
      }

      assert(0);
      return 0;
}

extern "C" ivl_variable_type_t ivl_expr_value(ivl_expr_t net)
{
      assert(net);
      return static_cast<ivl_variable_type_t>(net->value_);
}

extern "C" unsigned ivl_expr_width(ivl_expr_t net)
{
      assert(net);
      return net->width_;
}

/*
 *  ivl_file_table_index puts entries in the map as needed and returns
 *  the appropriate index.
 *  ivl_file_table_size returns the number of entries in the table.
 *  ivl_file_table_item returns the file name for the given index.
 */
struct ltstr
{
      bool operator()(const char*s1, const char*s2) const
      {
	    return strcmp(s1, s2) < 0;
      }
};
static map<const char*, unsigned, ltstr> fn_map;
static vector<const char*> fn_vector;

static void ivl_file_table_init()
{
        /* The first two index entries do not depend on a real
         * file name and are always available. */
      fn_vector.push_back("N/A");
      fn_map["N/A"] = 0;
      fn_vector.push_back("<interactive>");
      fn_map["<interactive>"] = 1;
}

extern "C" const char* ivl_file_table_item(unsigned idx)
{
      if (fn_vector.empty()) {
	    ivl_file_table_init();
      }

      assert(idx < fn_vector.size());
      return fn_vector[idx];
}

extern "C" unsigned ivl_file_table_index(const char*name)
{
      if (fn_vector.empty()) {
	    ivl_file_table_init();
      }

      if (name == NULL) return 0;

        /* The new index is the current map size. This is inserted only
         * if the file name is not currently in the map. */
      pair<map<const char*, unsigned, ltstr>::iterator, bool> result;
      result = fn_map.insert(make_pair(name, fn_vector.size()));
      if (result.second) {
	    fn_vector.push_back(name);
      }
      return result.first->second;
}

extern "C" unsigned ivl_file_table_size()
{
      if (fn_vector.empty()) {
	    ivl_file_table_init();
      }

      return fn_vector.size();
}

extern "C" int ivl_island_flag_set(ivl_island_t net, unsigned flag, int value)
{
      assert(net);
      if (flag >= net->flags.size()) {
	    if (value == 0)
		  return 0;
	    else
		  net->flags.resize(flag+1, false);
      }

      int old_flag = net->flags[flag];
      net->flags[flag] = value != 0;
      return old_flag;
}

extern "C" int ivl_island_flag_test(ivl_island_t net, unsigned flag)
{
      assert(net);
      if (flag >= net->flags.size())
	    return 0;
      else
	    return net->flags[flag];
}

extern "C" const char*ivl_logic_file(ivl_net_logic_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_logic_lineno(ivl_net_logic_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" unsigned ivl_logic_is_cassign(ivl_net_logic_t net)
{
      assert(net);
      return net->is_cassign;
}

extern "C" const char* ivl_logic_attr(ivl_net_logic_t net, const char*key)
{
      assert(net);
      unsigned idx;

      for (idx = 0 ;  idx < net->nattr ;  idx += 1) {

	    if (strcmp(net->attr[idx].key, key) == 0)
		  return net->attr[idx].type == IVL_ATT_STR
			? net->attr[idx].val.str
			: 0;
      }

      return 0;
}

extern "C" unsigned ivl_logic_attr_cnt(ivl_net_logic_t net)
{
      assert(net);
      return net->nattr;
}

extern "C" ivl_attribute_t ivl_logic_attr_val(ivl_net_logic_t net,
					      unsigned idx)
{
      assert(net);
      assert(idx < net->nattr);
      return net->attr + idx;
}

extern "C" ivl_drive_t ivl_logic_drive0(ivl_net_logic_t net)
{
      ivl_nexus_t nex = ivl_logic_pin(net, 0);

      for (unsigned idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t cur = ivl_nexus_ptr(nex, idx);
	    if (ivl_nexus_ptr_log(cur) != net)
		  continue;
	    if (ivl_nexus_ptr_pin(cur) != 0)
		  continue;
	    return ivl_nexus_ptr_drive0(cur);
      }

      assert(0);
      return IVL_DR_STRONG;
}

extern "C" ivl_drive_t ivl_logic_drive1(ivl_net_logic_t net)
{
      ivl_nexus_t nex = ivl_logic_pin(net, 0);

      for (unsigned idx = 0 ;  idx < ivl_nexus_ptrs(nex) ;  idx += 1) {
	    ivl_nexus_ptr_t cur = ivl_nexus_ptr(nex, idx);
	    if (ivl_nexus_ptr_log(cur) != net)
		  continue;
	    if (ivl_nexus_ptr_pin(cur) != 0)
		  continue;
	    return ivl_nexus_ptr_drive1(cur);
      }

      assert(0);
      return IVL_DR_STRONG;
}

extern "C" const char* ivl_logic_name(ivl_net_logic_t net)
{
      assert(net);
      cerr << "ANACHRONISM: Call to anachronistic ivl_logic_name." << endl;
      return net->name_;
}

extern "C" const char* ivl_logic_basename(ivl_net_logic_t net)
{
      assert(net);
      return net->name_;
}

extern "C" ivl_scope_t ivl_logic_scope(ivl_net_logic_t net)
{
      assert(net);
      return net->scope_;
}

extern "C" ivl_logic_t ivl_logic_type(ivl_net_logic_t net)
{
      assert(net);
      return net->type_;
}

extern "C" unsigned ivl_logic_pins(ivl_net_logic_t net)
{
      assert(net);
      return net->npins_;
}

extern "C" ivl_nexus_t ivl_logic_pin(ivl_net_logic_t net, unsigned pin)
{
      assert(net);
      assert(pin < net->npins_);
      return net->pins_[pin];
}

extern "C" ivl_udp_t ivl_logic_udp(ivl_net_logic_t net)
{
      assert(net);
      assert(net->type_ == IVL_LO_UDP);
      assert(net->udp);
      return net->udp;
}

extern "C" ivl_expr_t ivl_logic_delay(ivl_net_logic_t net, unsigned transition)
{
      assert(net);
      assert(transition < 3);
      return net->delay ? net->delay[transition] : 0;
}

extern "C" unsigned ivl_logic_delay_is_per_bit(ivl_net_logic_t net)
{
      assert(net);
      return net->delay_is_per_bit;
}

extern "C" unsigned ivl_logic_delay_is_whole_vector(ivl_net_logic_t net)
{
      assert(net);
      return net->delay_is_whole_vector;
}

extern "C" unsigned ivl_logic_active_preload(ivl_net_logic_t net)
{
      assert(net);
      return net->active_preload;
}

extern "C" unsigned ivl_logic_width(ivl_net_logic_t net)
{
      assert(net);
      return net->width_;
}

extern "C" unsigned ivl_logic_event_synchronous(ivl_net_logic_t net)
{
      assert(net);
      return net->event_synchronous;
}

extern "C" unsigned ivl_logic_signed_xz_mask(ivl_net_logic_t net)
{
      assert(net);
      return net->signed_xz_mask;
}

extern "C" unsigned ivl_logic_port_buffer(ivl_net_logic_t net)
{
      assert(net);
      return net->is_port_buffer;
}

extern "C" unsigned ivl_logic_reactive_output(ivl_net_logic_t net)
{
      assert(net);
      return net->is_reactive_output;
}

extern "C" int  ivl_udp_sequ(ivl_udp_t net)
{
      assert(net);
      return net->sequ;
}

extern "C" unsigned ivl_udp_nin(ivl_udp_t net)
{
      assert(net);
      return net->nin;
}

extern "C" char ivl_udp_init(ivl_udp_t net)
{
      assert(net);
      return net->init;
}

extern "C" const char* ivl_udp_port(ivl_udp_t net, unsigned idx)
{
      assert(net);
      assert(idx <= net->nin);
      assert(net->ports);
      assert(net->ports[idx].c_str());
      return net->ports[idx].c_str();
}

extern "C" const char* ivl_udp_row(ivl_udp_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->nrows);
      assert(net->table);
      assert(net->table[idx]);
      return net->table[idx];
}

extern "C" unsigned    ivl_udp_rows(ivl_udp_t net)
{
      assert(net);
      return net->nrows;
}

extern "C" const char* ivl_udp_name(ivl_udp_t net)
{
      assert(net);
      assert(net->name);
      return net->name;
}

extern "C" const char* ivl_udp_file(ivl_udp_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_udp_lineno(ivl_udp_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" const char* ivl_lpm_basename(ivl_lpm_t net)
{
      assert(net);
      return net->name;
}

extern "C" ivl_nexus_t ivl_lpm_async_clr(ivl_lpm_t net)
{
      assert(net);
      switch(net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.aclr;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_nexus_t ivl_lpm_sync_clr(ivl_lpm_t net)
{
      assert(net);
      switch(net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.sclr;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_lpm_delay(ivl_lpm_t net, unsigned transition)
{
      assert(net);
      assert(transition < 3);
      return net->delay ? net->delay[transition] : 0;
}

extern "C" ivl_nexus_t ivl_lpm_async_set(ivl_lpm_t net)
{
      assert(net);
      switch(net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.aset;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_lpm_async_set_priority(ivl_lpm_t net)
{
      assert(net);
      switch(net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.aset_priority_flag;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_nexus_t ivl_lpm_sync_set(ivl_lpm_t net)
{
      assert(net);
      switch(net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.sset;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_signal_t ivl_lpm_array(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_ARRAY:
	    return net->u_.array.sig;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_lpm_base(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_PART_VP:
	  case IVL_LPM_PART_PV:
	    return net->u_.part.base;
	  case IVL_LPM_SUBSTITUTE:
	    return net->u_.substitute.base;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_lpm_negedge(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.negedge_flag;
	  case IVL_LPM_ARRAY:
	    return net->u_.array.negedge_flag;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_nexus_t ivl_lpm_clk(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.clk;
	  case IVL_LPM_ARRAY:
	    return net->u_.array.clk;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_lpm_aset_value(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.aset_value;
	  default:
	    assert(0);
	    return 0;
      }
}
extern "C" ivl_expr_t ivl_lpm_sset_value(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.sset_value;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_scope_t ivl_lpm_define(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_UFUNC:
	    return net->u_.ufunc.def;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_nexus_t ivl_lpm_enable(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_FF:
	    return net->u_.ff.we;
	  case IVL_LPM_LATCH:
	    return net->u_.latch.e;
	  case IVL_LPM_ARRAY:
	    return net->u_.array.we;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" const char* ivl_lpm_file(ivl_lpm_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_lpm_lineno(ivl_lpm_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_nexus_t ivl_lpm_data(ivl_lpm_t net, unsigned idx)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_ABS:
	  case IVL_LPM_CAST_INT:
	  case IVL_LPM_CAST_INT2:
	  case IVL_LPM_CAST_REAL:
	  case IVL_LPM_CAST_REAL32:
	    assert(idx == 0);
	    return net->u_.arith.a;

	  case IVL_LPM_ADD:
	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_CMP_WEQ:
	  case IVL_LPM_CMP_WNE:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_MULT:
	  case IVL_LPM_POW:
	  case IVL_LPM_SUB:
	    assert(idx <= 1);
	    if (idx == 0)
		  return net->u_.arith.a;
	    else
		  return net->u_.arith.b;

	  case IVL_LPM_MUX:
	    assert(idx < net->u_.mux.size);
	    return net->u_.mux.d[idx];

	  case IVL_LPM_RE_AND:
	  case IVL_LPM_RE_OR:
	  case IVL_LPM_RE_XOR:
	  case IVL_LPM_RE_NAND:
	  case IVL_LPM_RE_NOR:
	  case IVL_LPM_RE_XNOR:
	  case IVL_LPM_SIGN_EXT:
	    assert(idx == 0);
	    return net->u_.reduce.a;

	  case IVL_LPM_SHIFTL:
	  case IVL_LPM_SHIFTR:
	    assert(idx <= 1);
	    if (idx == 0)
		  return net->u_.shift.d;
	    else
		  return net->u_.shift.s;

	  case IVL_LPM_FF:
	    assert(idx == 0);
	    return net->u_.ff.d.pin;
	  case IVL_LPM_LATCH:
	    assert(idx == 0);
	    return net->u_.latch.d.pin;
	  case IVL_LPM_ARRAY:
	    assert(idx == 0);
	    return net->u_.array.d;

	  case IVL_LPM_CONCAT:
	  case IVL_LPM_CONCATZ:
	    assert(idx < net->u_.concat.inputs);
	    return net->u_.concat.pins[idx+1];

	  case IVL_LPM_PART_VP:
	  case IVL_LPM_PART_PV:
	    assert(idx <= 1);
	    if (idx == 0)
		  return net->u_.part.a;
	    else
		  return net->u_.part.s;

	  case IVL_LPM_REPEAT:
	    assert(idx == 0);
	    return net->u_.repeat.a;

	  case IVL_LPM_VIF_PROXY:
	    assert(idx == 0);
	    return net->u_.vif_proxy.root;

	  case IVL_LPM_SFUNC:
	      // Skip the return port.
	    assert(idx < (net->u_.sfunc.ports-1));
	    return net->u_.sfunc.pins[idx+1];

	  case IVL_LPM_SUBSTITUTE:
	    assert(idx <= 2);
	    if (idx == 0)
		  return net->u_.substitute.a;
	    else if (idx == 1)
		  return net->u_.substitute.s;
	    else
		  return net->u_.substitute.b;

	  case IVL_LPM_UFUNC:
	      // Skip the return port.
	    assert(idx < (net->u_.ufunc.ports-1));
	    return net->u_.ufunc.pins[idx+1];

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_nexus_t ivl_lpm_datab(ivl_lpm_t net, unsigned idx)
{
      cerr << "ANACHRONISM: Call to anachronistic ivl_lpm_datab." << endl;
      assert(net);
      switch (net->type) {

	  case IVL_LPM_ADD:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_MULT:
	  case IVL_LPM_POW:
	  case IVL_LPM_SUB:
	    assert(idx == 0);
	    return net->u_.arith.b;

	  default:
	    assert(0);
	    return 0;
      }
}


/*
 * This function returns the hierarchical name for the LPM device. The
 * name needs to be built up from the scope name and the lpm base
 * name.
 *
 * Anachronism: This function is provided for
 * compatibility. Eventually, it will be removed.
 */
extern "C" const char* ivl_lpm_name(ivl_lpm_t net)
{
      assert(net);
      static char*name_buffer = 0;
      static unsigned name_size = 0;

      ivl_scope_t scope = ivl_lpm_scope(net);
      const char*sn = ivl_scope_name(scope);

      unsigned need = strlen(sn) + 1 + strlen(net->name) + 1;
      if (need > name_size) {
	    name_buffer = static_cast<char*>(realloc(name_buffer, need));
	    name_size = need;
      }

      strcpy(name_buffer, sn);
      char*tmp = name_buffer + strlen(sn);
      *tmp++ = '.';
      strcpy(tmp, net->name);
      return name_buffer;
}


extern "C" ivl_nexus_t ivl_lpm_q(ivl_lpm_t net)
{
      assert(net);

      switch (net->type) {
	  case IVL_LPM_ABS:
	  case IVL_LPM_ADD:
	  case IVL_LPM_CAST_INT:
	  case IVL_LPM_CAST_INT2:
	  case IVL_LPM_CAST_REAL:
	  case IVL_LPM_CAST_REAL32:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_CMP_WEQ:
	  case IVL_LPM_CMP_WNE:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_MULT:
	  case IVL_LPM_POW:
	  case IVL_LPM_SUB:
	    return net->u_.arith.q;

	  case IVL_LPM_FF:
	    return net->u_.ff.q.pin;
	  case IVL_LPM_LATCH:
	    return net->u_.latch.q.pin;

	  case IVL_LPM_MUX:
	    return net->u_.mux.q;

	  case IVL_LPM_RE_AND:
	  case IVL_LPM_RE_OR:
	  case IVL_LPM_RE_XOR:
	  case IVL_LPM_RE_NAND:
	  case IVL_LPM_RE_NOR:
	  case IVL_LPM_RE_XNOR:
	  case IVL_LPM_SIGN_EXT:
	    return net->u_.reduce.q;

	  case IVL_LPM_SHIFTL:
	  case IVL_LPM_SHIFTR:
	    return net->u_.shift.q;

	  case IVL_LPM_SFUNC:
	    return net->u_.sfunc.pins[0];

	  case IVL_LPM_UFUNC:
	    return net->u_.ufunc.pins[0];

	  case IVL_LPM_CONCAT:
	  case IVL_LPM_CONCATZ:
	    return net->u_.concat.pins[0];

	  case IVL_LPM_PART_VP:
	  case IVL_LPM_PART_PV:
	    return net->u_.part.q;

	  case IVL_LPM_REPEAT:
	    return net->u_.repeat.q;

	  case IVL_LPM_SUBSTITUTE:
	    return net->u_.substitute.q;

	  case IVL_LPM_ARRAY:
	    return net->u_.array.q;

	  case IVL_LPM_VIF_PROXY:
	    return net->u_.vif_proxy.q;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_drive_t ivl_lpm_drive0(ivl_lpm_t net)
{
      ivl_nexus_t nex = ivl_lpm_q(net);

      for (unsigned idx = 0 ; idx < ivl_nexus_ptrs(nex) ; idx += 1) {
	    ivl_nexus_ptr_t cur = ivl_nexus_ptr(nex, idx);
	    if (ivl_nexus_ptr_lpm(cur) != net)
		  continue;
	    if (ivl_nexus_ptr_pin(cur) != 0)
		  continue;
	    return ivl_nexus_ptr_drive0(cur);
      }

      assert(0);
      return IVL_DR_STRONG;
}

extern "C" ivl_drive_t ivl_lpm_drive1(ivl_lpm_t net)
{
      ivl_nexus_t nex = ivl_lpm_q(net);

      for (unsigned idx = 0 ; idx < ivl_nexus_ptrs(nex) ; idx += 1) {
	    ivl_nexus_ptr_t cur = ivl_nexus_ptr(nex, idx);
	    if (ivl_nexus_ptr_lpm(cur) != net)
		  continue;
	    if (ivl_nexus_ptr_pin(cur) != 0)
		  continue;
	    return ivl_nexus_ptr_drive1(cur);
      }

      assert(0);
      return IVL_DR_STRONG;
}

extern "C" ivl_scope_t ivl_lpm_scope(ivl_lpm_t net)
{
      assert(net);
      return net->scope;
}

extern "C" int ivl_lpm_reduce_signed_xz(ivl_lpm_t net)
{
      assert(net);
      return net->reduce_signed_xz;
}

extern "C" int ivl_lpm_shift_signed_xz(ivl_lpm_t net)
{
      assert(net && (net->type == IVL_LPM_SHIFTL || net->type == IVL_LPM_SHIFTR));
      return net->u_.shift.signed_xz;
}

extern "C" int ivl_lpm_shift_coalesce(ivl_lpm_t net)
{
      assert(net && (net->type == IVL_LPM_SHIFTL || net->type == IVL_LPM_SHIFTR));
      return net->u_.shift.coalesce;
}

extern "C" ivl_nexus_t ivl_lpm_select(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {

	  case IVL_LPM_MUX:
	    return net->u_.mux.s;

	  case IVL_LPM_ARRAY:
	    return net->u_.array.a;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_lpm_selects(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_MUX:
	    return net->u_.mux.swid;
	  case IVL_LPM_ARRAY:
	    return net->u_.array.swid;
	  case IVL_LPM_CONCAT:
	  case IVL_LPM_CONCATZ:
	    cerr << "error: ivl_lpm_selects() is no longer supported for "
	            "IVL_LPM_CONCAT, use ivl_lpm_size() instead." << endl;
	    // fallthrough
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" int ivl_lpm_signed(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_FF:
	  case IVL_LPM_MUX:
	    return 0;
	  case IVL_LPM_ABS:
	  case IVL_LPM_ADD:
	  case IVL_LPM_CAST_REAL:
	  case IVL_LPM_CAST_REAL32:
	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_CMP_WEQ:
	  case IVL_LPM_CMP_WNE:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_MULT:
	  case IVL_LPM_POW:
	  case IVL_LPM_SUB:
	  case IVL_LPM_CAST_INT2:
	    return net->u_.arith.signed_flag;
	  case IVL_LPM_RE_AND:
	  case IVL_LPM_RE_OR:
	  case IVL_LPM_RE_XOR:
	  case IVL_LPM_RE_NAND:
	  case IVL_LPM_RE_NOR:
	  case IVL_LPM_RE_XNOR:
	    return 0;
	  case IVL_LPM_SHIFTL:
	  case IVL_LPM_SHIFTR:
	    return net->u_.shift.signed_flag;
	  case IVL_LPM_CAST_INT:
	  case IVL_LPM_SIGN_EXT: // Sign extend is always signed.
	    return 1;
	  case IVL_LPM_SFUNC:
	    return 0;
	  case IVL_LPM_UFUNC:
	    return 0;
	  case IVL_LPM_CONCAT: // Concatenations are always unsigned
	  case IVL_LPM_CONCATZ: // Concatenations are always unsigned
	    return 0;
	  case IVL_LPM_PART_VP:
	  case IVL_LPM_PART_PV:
	    return net->u_.part.signed_flag;
	  case IVL_LPM_REPEAT:
	    return 0;
	  case IVL_LPM_SUBSTITUTE:
	    return net->u_.substitute.signed_flag;
	  case IVL_LPM_ARRAY: // Array ports take the signedness of the array.
	    return ivl_signal_signed(net->u_.array.sig);
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_lpm_size(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_MUX:
	    return net->u_.mux.size;
	  case IVL_LPM_SFUNC:
	    return net->u_.sfunc.ports - 1;
	  case IVL_LPM_UFUNC:
	    return net->u_.ufunc.ports - 1;
	  case IVL_LPM_REPEAT:
	    return net->u_.repeat.count;
	  case IVL_LPM_CONCAT:
	  case IVL_LPM_CONCATZ:
	    return net->u_.concat.inputs;
	  case IVL_LPM_ABS:
	  case IVL_LPM_CAST_INT:
	  case IVL_LPM_CAST_INT2:
	  case IVL_LPM_CAST_REAL:
	  case IVL_LPM_CAST_REAL32:
	  case IVL_LPM_RE_AND:
	  case IVL_LPM_RE_OR:
	  case IVL_LPM_RE_XOR:
	  case IVL_LPM_RE_NAND:
	  case IVL_LPM_RE_NOR:
	  case IVL_LPM_RE_XNOR:
	  case IVL_LPM_SIGN_EXT:
	  case IVL_LPM_FF:
	    return 1;
	  case IVL_LPM_ADD:
	  case IVL_LPM_CMP_EEQ:
	  case IVL_LPM_CMP_EQ:
	  case IVL_LPM_CMP_EQX:
	  case IVL_LPM_CMP_EQZ:
	  case IVL_LPM_CMP_GE:
	  case IVL_LPM_CMP_GT:
	  case IVL_LPM_CMP_NE:
	  case IVL_LPM_CMP_NEE:
	  case IVL_LPM_DIVIDE:
	  case IVL_LPM_MOD:
	  case IVL_LPM_MULT:
	  case IVL_LPM_POW:
	  case IVL_LPM_SUB:
	  case IVL_LPM_SHIFTL:
	  case IVL_LPM_SHIFTR:
	  case IVL_LPM_PART_VP:
	  case IVL_LPM_PART_PV:
	    return 2;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" const char* ivl_lpm_string(ivl_lpm_t net)
{
      assert(net);
      assert(net->type == IVL_LPM_SFUNC);
      return net->u_.sfunc.fun_name;
}

extern "C" ivl_lpm_type_t ivl_lpm_type(ivl_lpm_t net)
{
      assert(net);
      return net->type;
}

extern "C" unsigned ivl_lpm_width(ivl_lpm_t net)
{
      assert(net);
      return net->width;
}

extern "C" unsigned ivl_lpm_event_synchronous(ivl_lpm_t net)
{
      assert(net);
      return net->event_synchronous;
}

extern "C" int ivl_lpm_part_event_direct(ivl_lpm_t net)
{
      assert(net);
      if (net->type != IVL_LPM_PART_VP) return 0;
      return net->u_.part.event_direct;
}

extern "C" unsigned ivl_lpm_vif_root_word(ivl_lpm_t net)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      return net->u_.vif_proxy.root_word;
}

extern "C" ivl_nexus_t ivl_lpm_vif_validity(ivl_lpm_t net)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      return net->u_.vif_proxy.valid;
}

extern "C" unsigned ivl_lpm_vif_member(ivl_lpm_t net)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      return net->u_.vif_proxy.member;
}

extern "C" unsigned ivl_lpm_vif_word(ivl_lpm_t net)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      return net->u_.vif_proxy.word;
}

extern "C" unsigned ivl_lpm_vif_path_count(ivl_lpm_t net)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      return net->u_.vif_proxy.path_count;
}

extern "C" ivl_variable_type_t ivl_lpm_vif_struct_leaf_type(ivl_lpm_t net)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      return net->u_.vif_proxy.struct_leaf_type;
}

extern "C" unsigned ivl_lpm_vif_path(ivl_lpm_t net, unsigned idx)
{
      assert(net && net->type == IVL_LPM_VIF_PROXY);
      assert(idx < net->u_.vif_proxy.path_count);
      return net->u_.vif_proxy.path[idx];
}

extern "C" ivl_event_t ivl_lpm_trigger(ivl_lpm_t net)
{
      assert(net);
      switch (net->type) {
	  case IVL_LPM_SFUNC:
	    return net->u_.sfunc.trigger;
	  case IVL_LPM_UFUNC:
	    return net->u_.ufunc.trigger;
	  default:
	    assert(0);
	    return 0;
      }
}

/*
 * Deprecated
 */
extern "C" ivl_expr_t ivl_lval_mux(ivl_lval_t)
{
      return 0;
}

extern "C" ivl_expr_t ivl_lval_idx(ivl_lval_t net)
{
      assert(net);

      if (net->type_ == IVL_LVAL_ARR)
	    return net->idx;
      return 0x0;
}

extern "C" int ivl_lval_is_array_slice(ivl_lval_t net)
{
      assert(net);
      return net->array_slice_ ? 1 : 0;
}

extern "C" int ivl_lval_is_queue_slice(ivl_lval_t net)
{
      assert(net);
      return net->queue_slice_ ? 1 : 0;
}

extern "C" ivl_expr_t ivl_lval_source_expr(ivl_lval_t net)
{
      assert(net);
      return net->source_expr_;
}

extern "C" ivl_expr_t ivl_lval_part_off(ivl_lval_t net)
{
      assert(net);
      return net->loff;
}

extern "C" uint64_t ivl_lval_part_carrier_off(ivl_lval_t net)
{
      assert(net);
      return net->part_carrier_off_;
}

extern "C" unsigned ivl_lval_part_carrier_width(ivl_lval_t net)
{
      assert(net);
      return net->part_carrier_wid_;
}

extern "C" ivl_expr_t ivl_lval_dynamic_part_carrier(ivl_lval_t net)
{
      assert(net);
      return net->dynamic_part_carrier_;
}

extern "C" ivl_select_type_t ivl_lval_sel_type(ivl_lval_t net)
{
      assert(net);
      return static_cast<ivl_select_type_t>(net->sel_type);
}

extern "C" ivl_stream_range_t ivl_lval_stream_range(ivl_lval_t net)
{
      assert(net);
      return static_cast<ivl_stream_range_t>(net->stream_range_);
}

extern "C" ivl_expr_t ivl_lval_stream_range_first(ivl_lval_t net)
{
      assert(net);
      return net->stream_range_first_;
}

extern "C" ivl_expr_t ivl_lval_stream_range_second(ivl_lval_t net)
{
      assert(net);
      return net->stream_range_second_;
}

extern "C" unsigned ivl_lval_width(ivl_lval_t net)
{
      assert(net);
      return net->width_;
}

extern "C" ivl_type_t ivl_lval_net_type(ivl_lval_t net)
{
      assert(net);
      return net->net_type_;
}

extern "C" int ivl_lval_property_idx(ivl_lval_t net)
{
      assert(net);
      return net->property_idx;
}

extern "C" ivl_signal_t ivl_lval_sig(ivl_lval_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_LVAL_REG:
	  case IVL_LVAL_ARR:
	    return net->sig;
	  default:
	    return 0;
      }
}

extern "C" ivl_lval_t ivl_lval_nest(ivl_lval_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_LVAL_ARR:
	  case IVL_LVAL_LVAL:
	    return net->nest;
	  default:
	    break;
      }

      return 0;
}

extern "C" const char* ivl_nature_name(ivl_nature_t net)
{
      assert(net);
      return net->name();
}

/*
 * The nexus name is rarely needed. (Shouldn't be needed at all!) This
 * function will calculate the name if it is not already calculated.
 */
extern "C" const char* ivl_nexus_name(ivl_nexus_t net)
{
      assert(net);
      map<ivl_nexus_t,const char*>::const_iterator found =
	    api_nexus_names.find(net);
      if (found != api_nexus_names.end())
	    return found->second;

      char tmp[2 * sizeof(net) + 5];
      snprintf(tmp, sizeof tmp, "n%p", static_cast<void *>(net));
      const char*name = api_strings.add(tmp);
      api_nexus_names.insert(make_pair(net, name));
      return name;
}

extern "C" void* ivl_nexus_get_private(ivl_nexus_t net)
{
      assert(net);
      return net->private_data;
}

extern "C" void ivl_nexus_set_private(ivl_nexus_t net, void*data)
{
      assert(net);
      net->private_data = data;
}

extern "C" unsigned ivl_nexus_ptrs(ivl_nexus_t net)
{
      assert(net);
      return net->ptrs_.size();
}

extern "C" ivl_nexus_ptr_t ivl_nexus_ptr(ivl_nexus_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->ptrs_.size());
      return & net->ptrs_[idx];
}

extern "C" ivl_drive_t ivl_nexus_ptr_drive0(ivl_nexus_ptr_t net)
{
      assert(net);
      return (ivl_drive_t)(net->drive0);
}

extern "C" ivl_drive_t ivl_nexus_ptr_drive1(ivl_nexus_ptr_t net)
{
      assert(net);
      return (ivl_drive_t)(net->drive1);
}

extern "C" unsigned ivl_nexus_ptr_pin(ivl_nexus_ptr_t net)
{
      assert(net);
      return net->pin_;
}

extern "C" ivl_branch_t ivl_nexus_ptr_branch(ivl_nexus_ptr_t net)
{
      if (net == 0)
	    return 0;
      if (net->type_ != __NEXUS_PTR_BRA)
	    return 0;
      return net->l.bra;
}

extern "C" ivl_net_const_t ivl_nexus_ptr_con(ivl_nexus_ptr_t net)
{
      if (net == 0)
	    return 0;
      if (net->type_ != __NEXUS_PTR_CON)
	    return 0;
      return net->l.con;
}

extern "C" ivl_net_logic_t ivl_nexus_ptr_log(ivl_nexus_ptr_t net)
{
      if (net == 0)
	    return 0;
      if (net->type_ != __NEXUS_PTR_LOG)
	    return 0;
      return net->l.log;
}

extern "C" ivl_lpm_t ivl_nexus_ptr_lpm(ivl_nexus_ptr_t net)
{
      if (net == 0)
	    return 0;
      if (net->type_ != __NEXUS_PTR_LPM)
	    return 0;
      return net->l.lpm;
}

extern "C" ivl_signal_t ivl_nexus_ptr_sig(ivl_nexus_ptr_t net)
{
      if (net == 0)
	    return 0;
      if (net->type_ != __NEXUS_PTR_SIG)
	    return 0;
      return net->l.sig;
}

extern "C" ivl_switch_t ivl_nexus_ptr_switch(ivl_nexus_ptr_t net)
{
      if (net == 0)
	    return 0;
      if (net->type_ != __NEXUS_PTR_SWI)
	    return 0;
      return net->l.swi;
}

extern "C" const char* ivl_parameter_basename(ivl_parameter_t net)
{
      assert(net);
      return net->basename;
}

extern "C" int ivl_parameter_local(ivl_parameter_t net)
{
      assert(net);
      return net->local;
}

extern "C" int ivl_parameter_is_type(ivl_parameter_t net)
{
      assert(net);
      return net->is_type;
}

extern "C" ivl_type_t ivl_parameter_type(ivl_parameter_t net)
{
      assert(net);
      return net->is_type ? net->type : 0;
}

extern "C" ivl_type_t ivl_parameter_declared_type(ivl_parameter_t net)
{
      assert(net);
      return net->type;
}

extern "C" unsigned ivl_parameter_typedef_aliases(ivl_parameter_t net)
{
      assert(net);
      return static_cast<unsigned>(net->typedef_aliases.size());
}

extern "C" const char* ivl_parameter_typedef_alias(ivl_parameter_t net,
						      unsigned idx)
{
      assert(net);
      return idx < net->typedef_aliases.size()
	   ? net->typedef_aliases[idx].str() : 0;
}

extern "C" int ivl_parameter_signed(ivl_parameter_t net)
{
      assert(net);
      return net->signed_flag;
}

extern "C" int ivl_parameter_msb(ivl_parameter_t net)
{
      assert(net);
      return net->msb;
}

extern "C" int ivl_parameter_lsb(ivl_parameter_t net)
{
      assert(net);
      return net->lsb;
}

/*
 * No need to waste space with storing the width of the parameter since
 * it can easily be computed when needed.
 */
extern "C" unsigned ivl_parameter_width(ivl_parameter_t net)
{
      unsigned result = 1;
      assert(net);
      if (net->msb >= net->lsb) result += net->msb - net->lsb;
      else result += net->lsb - net->msb;
      return result;
}

extern "C" ivl_expr_t ivl_parameter_expr(ivl_parameter_t net)
{
      assert(net);
      return net->value;
}

extern "C" ivl_expr_t ivl_parameter_assign_expr(ivl_parameter_t net)
{
      assert(net);
      return net->assign_expr;
}

extern "C" ivl_expr_t ivl_parameter_default_expr(ivl_parameter_t net)
{
      assert(net);
      return net->default_expr;
}

extern "C" const char* ivl_parameter_file(ivl_parameter_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_parameter_lineno(ivl_parameter_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_scope_t ivl_parameter_scope(ivl_parameter_t net)
{
      assert(net);
      return net->scope;
}

extern "C" ivl_nexus_t ivl_path_condit(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->condit;
}

extern "C" const char* ivl_path_condition_text(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->condition_text;
}

extern "C" int ivl_path_is_condit(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->conditional ? 1 : 0;
}

extern "C" int ivl_path_is_parallel(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->parallel ? 1 : 0;
}

extern "C" unsigned ivl_path_dst_base(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->dst_base;
}

extern "C" unsigned ivl_path_dst_width(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->dst_width;
}

extern "C" unsigned ivl_path_src_base(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->src_base;
}

extern "C" unsigned ivl_path_src_width(ivl_delaypath_t obj)
{
      assert(obj);
      return obj->src_width;
}

extern "C" int ivl_path_pulse_limits(ivl_delaypath_t obj, uint64_t*reject,
				     uint64_t*error)
{
      assert(obj);
      if (!obj->has_pulse_limits)
	    return 0;
      *reject = obj->pulse_reject;
      *error = obj->pulse_error;
      return 1;
}

extern uint64_t ivl_path_delay(ivl_delaypath_t obj, ivl_path_edge_t edg)
{
      assert(obj);
      return obj->delay[edg];
}

extern ivl_scope_t ivl_path_scope(ivl_delaypath_t obj)
{
      assert(obj);
      assert(obj->scope);
      return obj->scope;
}

extern ivl_nexus_t ivl_path_source(ivl_delaypath_t net)
{
      assert(net);
      return net->src;
}

extern int ivl_path_source_posedge(ivl_delaypath_t net)
{
      assert(net);
      return net->posedge ? 1 : 0;
}

extern int ivl_path_source_negedge(ivl_delaypath_t net)
{
      assert(net);
      return net->negedge ? 1 : 0;
}

extern "C" const char*ivl_process_file(ivl_process_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_process_lineno(ivl_process_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_process_type_t ivl_process_type(ivl_process_t net)
{
      assert(net);
      return net->type_;
}

extern "C" ivl_process_type_t ivl_process_source_type(ivl_process_t net)
{
      assert(net);
      return net->source_type_;
}

extern "C" ivl_statement_t ivl_process_vpi_stmt(ivl_process_t net)
{
      assert(net);
      return net->vpi_source_stmt_;
}

extern "C" int ivl_process_analog(ivl_process_t net)
{
      assert(net);
      return net->analog_flag != 0;
}

extern "C" ivl_scope_t ivl_process_scope(ivl_process_t net)
{
      assert(net);
      return net->scope_;
}

extern "C" ivl_statement_t ivl_process_stmt(ivl_process_t net)
{
      assert(net);
      return net->stmt_;
}

extern "C" unsigned ivl_process_attr_cnt(ivl_process_t net)
{
      assert(net);
      return net->nattr;
}

extern "C" ivl_attribute_t ivl_process_attr_val(ivl_process_t net,
						unsigned idx)
{
      assert(net);
      assert(idx < net->nattr);
      return net->attr + idx;
}

extern "C" unsigned ivl_scope_attr_cnt(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->attr_cnt();
}

extern "C" const ivl_decl_attr_s* ivl_scope_decl_attr(ivl_scope_t net,
						       unsigned idx)
{
      assert(net);
      if (!net->aux_ || idx >= net->aux_->decl_attr_count)
	    return nullptr;
      return net->aux_->decl_attrs + idx;
}

extern "C" ivl_attribute_t ivl_scope_attr_val(ivl_scope_t net,
					      unsigned idx)
{
      assert(net);
      assert(net->net_);
      assert(idx < net->net_->attr_cnt());
      assert(net->aux_ && net->aux_->attr);
      return net->aux_->attr + idx;
}

extern "C" const char* ivl_scope_basename(ivl_scope_t net)
{
      assert(net);
      return net->name_;
}

extern "C" int ivl_scope_generate_array_member(ivl_scope_t net)
{
      assert(net && net->net_);
      return net->type_ == IVL_SCT_GENERATE &&
             net->net_->fullname().has_numbers() != 0;
}

extern "C" int ivl_scope_children(ivl_scope_t net,
				  ivl_scope_f func,
				  void*cd)
{
      vector<ivl_scope_t>children;
      if (net->child_count_)
	    children.assign(net->child, net->child + net->child_count_);
      sort(children.begin(), children.end(),
	   [](ivl_scope_t lhs, ivl_scope_t rhs) {
		 assert(lhs->net_);
		 assert(rhs->net_);
		 return lhs->net_->fullname() < rhs->net_->fullname();
	   });

      for (ivl_scope_t child : children) {
	    int rc = func(child, cd);
	    if (rc != 0)
		  return rc;
      }

      return 0;
}

extern "C" size_t ivl_scope_childs(ivl_scope_t net)
{
      assert(net);
      return net->child_count_;
}

extern "C" ivl_scope_t ivl_scope_child(ivl_scope_t net, size_t idx)
{
      assert(net);
      assert(idx < net->child_count_);
      return net->child[idx];
}

extern "C" ivl_type_t ivl_scope_class(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->aux_ && net->aux_->classes);
      assert(idx < net->aux_->classes->size());
      return (*net->aux_->classes)[idx];
}

extern "C" unsigned ivl_scope_classes(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->classes
	   ? net->aux_->classes->size() : 0;
}

extern "C" ivl_scope_t ivl_scope_class_declaration(ivl_scope_t net, int*concrete)
{
      const netclass_t*type = net->net_->class_def();
      if (!type || type->is_covergroup() || !net->net_->class_pform())
	    return 0;

      bool is_concrete = !type->generic_body_only() && !type->is_symbolic_class();
      if (type->specialized_instance() && !is_concrete)
	    return 0;

      *concrete = is_concrete;
      const NetScope*decl = type->class_declaration_scope();
      return decl->target_scope();
}

extern "C" int ivl_scope_class_virtual(ivl_scope_t net)
{
      return net->net_->class_def()->is_virtual();
}

extern "C" unsigned ivl_scope_class_constraints(ivl_scope_t net)
{
      return net->net_->class_pform()->type->constraint_order.size();
}

extern "C" const char*ivl_scope_class_constraint(ivl_scope_t net, unsigned idx,
						int*is_static, int*is_pure,
						int*is_external)
{
      const class_type_t*type = net->net_->class_pform()->type;
      perm_string name = type->constraint_order.at(idx);
      auto pure = type->pure_constraints.find(name);
      *is_pure = pure != type->pure_constraints.end();
      if (*is_pure) {
	    *is_static = pure->second.is_static;
	    *is_external = false;
      } else {
	    // Explicit extern prototypes must have a body by code generation.
	    const auto&decl = type->constraint_declarations.at(name);
	    *is_static = decl.is_static;
	    *is_external = decl.is_external;
      }
      return name;
}

extern "C" unsigned ivl_scope_class_methods(ivl_scope_t net)
{
      return net->net_->class_method_count();
}

extern "C" const char*ivl_scope_class_method_name(ivl_scope_t net, unsigned idx)
{
      return net->net_->class_method(idx).name;
}

extern "C" int ivl_scope_class_method_is_task(ivl_scope_t net, unsigned idx)
{
      return net->net_->class_method(idx).is_task;
}

extern "C" int ivl_scope_class_method_is_static(ivl_scope_t net, unsigned idx)
{
      return net->net_->class_method(idx).is_static;
}

extern "C" unsigned ivl_scope_class_properties(ivl_scope_t net)
{
      return net->net_->class_pform()->type->property_order.size();
}

extern "C" int ivl_scope_class_property(ivl_scope_t net, unsigned ordinal,
					 ivl_type_t*layout, const char**name, int*qual)
{
      const auto*source = net->net_->class_pform()->type;
      const auto*type = net->net_->class_def();
      perm_string property = source->property_order.at(ordinal);
      *name = property.str();
      *qual = source->properties.at(property).qual.mask();
      *layout = type;
      int index = type->property_idx_from_name(property);
      return index >= 0 && type->get_prop_declaring_class(index) == type
	   ? index : -1;
}

extern "C" ivl_scope_t ivl_type_class_decl_scope(ivl_type_t net)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      if (!type || !type->class_scope())
            return 0;
      ivl_scope_t scope = type->class_scope()->target_scope();
      return scope && scope->net_->class_pform() ? scope : 0;
}

extern "C" ivl_scope_t ivl_type_class_typespec_scope(ivl_type_t net)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      if (!type || !type->class_scope())
	    return 0;

      ivl_scope_t scope = type->class_scope()->target_scope();
      int concrete;
      return scope && ivl_scope_class_declaration(scope, &concrete) && concrete
	    ? scope : 0;
}

extern "C" ivl_type_t ivl_scope_class_base(ivl_scope_t net)
{
      const netclass_t*type = net->net_->class_def();
      return type ? type->get_super() : nullptr;
}

extern "C" int ivl_type_class_builtin(ivl_type_t net)
{
      const auto*type = dynamic_cast<const netclass_t*>(net);
      return type && !type->class_scope();
}

extern "C" ivl_scope_t ivl_scope_class_base_declaration(ivl_scope_t net)
{
      const auto*type = net->net_->class_def();
      const NetScope*decl = type ? type->vpi_base_declaration_scope() : nullptr;
      return decl && decl->class_pform() && !decl->class_def()->is_covergroup()
	    ? decl->target_scope() : nullptr;
}

extern "C" const char*ivl_scope_class_base_name(ivl_scope_t net)
{
      const auto*type = net->net_->class_def();
      return type ? type->vpi_base_name().str() : nullptr;
}

extern "C" unsigned ivl_scope_class_base_params(ivl_scope_t net)
{
      return net->aux_ && net->aux_->class_base_params
	    ? net->aux_->class_base_params->size() : 0;
}

extern "C" ivl_parameter_t ivl_scope_class_base_param(ivl_scope_t net, unsigned idx,
						       ivl_expr_t*rhs, int*by_name)
{
      const auto&arg = net->aux_->class_base_params->at(idx);
      *rhs = arg.rhs;
      *by_name = arg.by_name;
      return arg.formal;
}

extern "C" ivl_scope_t ivl_scope_class_chain(ivl_scope_t net)
{
      if (!net->net_ || net->type_ != IVL_SCT_FUNCTION)
	    return nullptr;
      const NetScope*parent = net->net_->parent();
      const netclass_t*type = parent ? parent->class_def() : nullptr;
      if (!type || type->class_declaration_scope() != parent
	  || type->vpi_chain_args().empty() || type->get_constructor() != net->net_)
	    return nullptr;
      return parent->target_scope();
}

extern "C" unsigned ivl_scope_class_chain_argc(ivl_scope_t net)
{
      return net->aux_ && net->aux_->class_chain_args
	    ? net->aux_->class_chain_args->size() : 0;
}

extern "C" ivl_expr_t ivl_scope_class_chain_arg(ivl_scope_t net, unsigned idx)
{
      return net->aux_->class_chain_args->at(idx);
}

extern "C" ivl_statement_t ivl_scope_def(ivl_scope_t net)
{
      assert(net);
      ivl_scope_proc_s*proc = net->proc_();
      return proc ? proc->def : 0;
}

extern "C" const char*ivl_scope_def_file(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_def_file().str();
}

extern "C" unsigned ivl_scope_def_lineno(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_def_lineno();
}

extern "C" unsigned ivl_scope_enumerates(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->enumerations_
	   ? net->aux_->enumerations_->size() : 0;
}

extern "C" ivl_enumtype_t ivl_scope_enumerate(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->aux_ && net->aux_->enumerations_);
      assert(idx < net->aux_->enumerations_->size());
      return (*net->aux_->enumerations_)[idx];
}

extern "C" unsigned ivl_scope_typedefs(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->typedefs_
	   ? net->aux_->typedefs_->size() : 0;
}

extern "C" const char* ivl_scope_typedef_name(ivl_scope_t net, unsigned idx)
{
      assert(net && net->aux_ && net->aux_->typedefs_);
      assert(idx < net->aux_->typedefs_->size());
      return (*net->aux_->typedefs_)[idx].first;
}

extern "C" ivl_type_t ivl_scope_typedef_type(ivl_scope_t net, unsigned idx)
{
      assert(net && net->aux_ && net->aux_->typedefs_);
      assert(idx < net->aux_->typedefs_->size());
      return (*net->aux_->typedefs_)[idx].second;
}

extern "C" unsigned ivl_scope_imports(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->import_count();
}

extern "C" const char* ivl_scope_import_name(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->net_);
      assert(idx < net->net_->import_count());
      return net->net_->import_name(idx);
}

extern "C" const char* ivl_scope_import_package(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->net_);
      assert(idx < net->net_->import_count());
      return net->net_->import_package(idx);
}

extern "C" unsigned ivl_scope_property_decl_count(ivl_scope_t net)
{
      assert(net && net->net_);
      return net->net_->property_decl_count();
}

extern "C" const char* ivl_scope_property_decl_name(ivl_scope_t net,
						 unsigned idx)
{
      assert(net && net->net_);
      return net->net_->property_decl_name(idx);
}

extern "C" unsigned ivl_scope_property_decl_formal_count(
      ivl_scope_t net, unsigned idx)
{
      assert(net && net->net_);
      return net->net_->property_decl_formal_count(idx);
}

extern "C" const char* ivl_scope_property_decl_formal_name(
      ivl_scope_t net, unsigned idx, unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->property_decl_formal_name(idx, formal_idx);
}

extern "C" int ivl_scope_property_decl_formal_direction(
      ivl_scope_t net, unsigned idx, unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->property_decl_formal_direction(idx, formal_idx);
}

extern "C" int ivl_scope_property_decl_formal_kind(
      ivl_scope_t net, unsigned idx, unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->property_decl_formal_kind(idx, formal_idx);
}

extern "C" ivl_type_t ivl_scope_property_decl_formal_type(
							ivl_scope_t net,
							unsigned idx,
							unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->property_decl_formal_type(idx, formal_idx);
}

extern "C" ivl_expr_t ivl_scope_property_decl_formal_default_expr(
							ivl_scope_t net, unsigned idx,
							unsigned formal_idx)
{
      if (!net || !net->aux_ || !net->aux_->property_formal_exprs)
	    return 0;
      const std::vector<std::vector<ivl_expr_t> >&list =
	    *net->aux_->property_formal_exprs;
      if (idx >= list.size() || formal_idx >= list[idx].size())
	    return 0;
      return list[idx][formal_idx];
}

static const ivl_clocking_event_term_s*formal_event_term_(
      ivl_scope_t net, bool property, unsigned idx, unsigned formal_idx,
      unsigned term_idx)
{
      if (!net || !net->aux_) return 0;
      std::vector<std::vector<std::vector<ivl_clocking_event_term_s> > >*all =
	    property ? net->aux_->property_formal_event_terms
	             : net->aux_->sequence_formal_event_terms;
      if (!all || idx >= all->size() || formal_idx >= (*all)[idx].size()
	  || term_idx >= (*all)[idx][formal_idx].size())
	    return 0;
      return &(*all)[idx][formal_idx][term_idx];
}

static unsigned formal_event_count_(ivl_scope_t net, bool property,
                                    unsigned idx, unsigned formal_idx)
{
      if (!net || !net->aux_) return 0;
      std::vector<std::vector<std::vector<ivl_clocking_event_term_s> > >*all =
	    property ? net->aux_->property_formal_event_terms
	             : net->aux_->sequence_formal_event_terms;
      if (!all || idx >= all->size() || formal_idx >= (*all)[idx].size())
	    return 0;
      return (*all)[idx][formal_idx].size();
}

extern "C" unsigned ivl_scope_property_decl_formal_event_count(
      ivl_scope_t net, unsigned idx, unsigned formal_idx)
{
      return formal_event_count_(net, true, idx, formal_idx);
}

extern "C" int ivl_scope_property_decl_formal_event_edge(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, true, idx, formal_idx, term_idx);
      return t ? t->edge : 0;
}

extern "C" int ivl_scope_property_decl_formal_event_named(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, true, idx, formal_idx, term_idx);
      return t && t->named ? 1 : 0;
}

extern "C" ivl_expr_t ivl_scope_property_decl_formal_event_expr(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, true, idx, formal_idx, term_idx);
      return t ? t->expr : 0;
}

extern "C" ivl_expr_t ivl_scope_property_decl_formal_event_guard(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, true, idx, formal_idx, term_idx);
      return t ? t->guard : 0;
}

extern "C" unsigned ivl_scope_sequence_decl_formal_event_count(
      ivl_scope_t net, unsigned idx, unsigned formal_idx)
{
      return formal_event_count_(net, false, idx, formal_idx);
}

extern "C" int ivl_scope_sequence_decl_formal_event_edge(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, false, idx, formal_idx, term_idx);
      return t ? t->edge : 0;
}

extern "C" int ivl_scope_sequence_decl_formal_event_named(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, false, idx, formal_idx, term_idx);
      return t && t->named ? 1 : 0;
}

extern "C" ivl_expr_t ivl_scope_sequence_decl_formal_event_expr(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, false, idx, formal_idx, term_idx);
      return t ? t->expr : 0;
}

extern "C" ivl_expr_t ivl_scope_sequence_decl_formal_event_guard(
      ivl_scope_t net, unsigned idx, unsigned formal_idx, unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    formal_event_term_(net, false, idx, formal_idx, term_idx);
      return t ? t->guard : 0;
}

extern "C" unsigned ivl_scope_clocking_decl_count(ivl_scope_t net)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_count();
}

extern "C" const char* ivl_scope_clocking_decl_name(ivl_scope_t net,
						     unsigned idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_name(idx);
}

extern "C" int ivl_scope_clocking_decl_named(ivl_scope_t net, unsigned idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_named(idx) ? 1 : 0;
}

extern "C" unsigned ivl_scope_clocking_decl_io_count(ivl_scope_t net,
						       unsigned cb_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_io_count(cb_idx);
}

extern "C" const char* ivl_scope_clocking_decl_io_name(
      ivl_scope_t net, unsigned cb_idx, unsigned io_idx)
{
      assert(net && net->net_);
      const clocking_io_decl_t*io =
	    net->net_->clocking_decl_io(cb_idx, io_idx);
      return io ? io->name.str() : 0;
}

extern "C" int ivl_scope_clocking_decl_io_direction(
      ivl_scope_t net, unsigned cb_idx, unsigned io_idx)
{
      assert(net && net->net_);
      const clocking_io_decl_t*io =
	    net->net_->clocking_decl_io(cb_idx, io_idx);
      return io ? io->direction : 0;
}

extern "C" const char* ivl_scope_clocking_decl_io_expr(
      ivl_scope_t net, unsigned cb_idx, unsigned io_idx)
{
      assert(net && net->net_);
      const clocking_io_decl_t*io =
	    net->net_->clocking_decl_io(cb_idx, io_idx);
      return io && !io->target.nil() ? io->target.str() : 0;
}

extern "C" ivl_expr_t ivl_scope_clocking_decl_io_expr_node(
      ivl_scope_t net, unsigned cb_idx, unsigned io_idx)
{
      if (!net || !net->aux_ || !net->aux_->clocking_io_exprs)
	    return 0;
      const std::vector<std::vector<ivl_expr_t> >&list =
	    *net->aux_->clocking_io_exprs;
      if (cb_idx >= list.size() || io_idx >= list[cb_idx].size())
	    return 0;
      return list[cb_idx][io_idx];
}

extern "C" int ivl_scope_clocking_decl_input_edge(ivl_scope_t net,
						    unsigned cb_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_input_edge(cb_idx);
}

extern "C" int ivl_scope_clocking_decl_output_edge(ivl_scope_t net,
						     unsigned cb_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_output_edge(cb_idx);
}

extern "C" unsigned ivl_scope_clocking_decl_property_count(
      ivl_scope_t net, unsigned cb_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_property_count(cb_idx);
}

extern "C" const char* ivl_scope_clocking_decl_property_name(
      ivl_scope_t net, unsigned cb_idx, unsigned prop_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_property_name(cb_idx, prop_idx);
}

extern "C" unsigned ivl_scope_clocking_property_decl_index(
      ivl_scope_t net, unsigned cb_idx, unsigned prop_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_property_decl_index(cb_idx, prop_idx);
}

extern "C" unsigned ivl_scope_clocking_decl_sequence_count(
      ivl_scope_t net, unsigned cb_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_sequence_count(cb_idx);
}

extern "C" const char* ivl_scope_clocking_decl_sequence_name(
      ivl_scope_t net, unsigned cb_idx, unsigned seq_idx)
{
      assert(net && net->net_);
      return net->net_->clocking_decl_sequence_name(cb_idx, seq_idx);
}

static const ivl_clocking_event_term_s*clocking_event_term_(
      ivl_scope_t net, unsigned cb_idx, unsigned term_idx)
{
      if (!net || !net->net_ || cb_idx >= net->net_->clocking_decl_count())
	    return 0;
      ivl_scope_aux_s*aux = net->aux_;
      if (!aux || !aux->clocking_event_terms
	  || cb_idx >= aux->clocking_event_terms->size()
	  || term_idx >= (*aux->clocking_event_terms)[cb_idx].size())
	    return 0;
      return &(*aux->clocking_event_terms)[cb_idx][term_idx];
}

extern "C" unsigned ivl_scope_clocking_decl_event_count(ivl_scope_t net,
							unsigned cb_idx)
{
      assert(net && net->net_);
      if (cb_idx >= net->net_->clocking_decl_count()) return 0;
      ivl_scope_aux_s*aux = net->aux_;
      if (!aux || !aux->clocking_event_terms
	  || cb_idx >= aux->clocking_event_terms->size())
	    return 0;
      return (*aux->clocking_event_terms)[cb_idx].size();
}

extern "C" int ivl_scope_clocking_decl_event_edge(ivl_scope_t net,
						  unsigned cb_idx,
						  unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    clocking_event_term_(net, cb_idx, term_idx);
      return t ? t->edge : 0;
}

extern "C" int ivl_scope_clocking_decl_event_named(ivl_scope_t net,
						   unsigned cb_idx,
						   unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    clocking_event_term_(net, cb_idx, term_idx);
      return t && t->named ? 1 : 0;
}

extern "C" ivl_expr_t ivl_scope_clocking_decl_event_expr(ivl_scope_t net,
						  unsigned cb_idx,
						  unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    clocking_event_term_(net, cb_idx, term_idx);
      return t ? t->expr : 0;
}

extern "C" ivl_expr_t ivl_scope_clocking_decl_event_guard(ivl_scope_t net,
						   unsigned cb_idx,
						   unsigned term_idx)
{
      const ivl_clocking_event_term_s*t =
	    clocking_event_term_(net, cb_idx, term_idx);
      return t ? t->guard : 0;
}

extern "C" unsigned ivl_scope_nettypes(ivl_scope_t net)
{
      assert(net && net->net_);
      return net->net_->local_nettypes().size();
}

extern "C" ivl_nettype_t ivl_scope_nettype(ivl_scope_t net, unsigned idx)
{
      assert(net && net->net_);
      const std::map<perm_string,NetNetType*>&types = net->net_->local_nettypes();
      assert(idx < types.size());
      std::map<perm_string,NetNetType*>::const_iterator cur = types.begin();
      std::advance(cur, idx);
      return reinterpret_cast<ivl_nettype_t>(cur->second);
}

extern "C" const char* ivl_nettype_name(ivl_nettype_t nettype)
{
      assert(nettype);
      const NetNetType*type = reinterpret_cast<const NetNetType*>(nettype);
      return type->name().str();
}

extern "C" const char* ivl_nettype_alias(ivl_nettype_t nettype)
{
      assert(nettype);
      const NetNetType*type = reinterpret_cast<const NetNetType*>(nettype);
      return type->alias_name().nil() ? 0 : type->alias_name().str();
}

extern "C" const char* ivl_nettype_with(ivl_nettype_t nettype)
{
      assert(nettype);
      const NetNetType*type = reinterpret_cast<const NetNetType*>(nettype);
      if (!type->has_declared_resolution_function())
            return 0;
      const NetFuncDef*func = type->resolution_function();
      if (!func)
            return 0;
      return func->scope()->basename().str();
}

extern "C" unsigned ivl_scope_events(ivl_scope_t net)
{
      assert(net);
      ivl_scope_objects_s*objects = net->objects_();
      return objects ? objects->nevent_ : 0;
}

extern "C" ivl_event_t ivl_scope_event(ivl_scope_t net, unsigned idx)
{
      assert(net);
      ivl_scope_objects_s*objects = net->objects_();
      assert(objects && idx < objects->nevent_);
      return objects->event_[idx];
}

extern "C" const char*ivl_scope_file(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_file().str();
}

extern "C" ivl_variable_type_t ivl_scope_func_type(ivl_scope_t net)
{
      assert(net);
      assert(net->type_ == IVL_SCT_FUNCTION);
      return net->func_type;
}

extern "C" int ivl_scope_func_signed(ivl_scope_t net)
{
      assert(net);
      assert(net->type_==IVL_SCT_FUNCTION);
      assert(net->func_type==IVL_VT_LOGIC || net->func_type==IVL_VT_BOOL);
      return net->func_signed? 1 : 0;
}

extern "C" unsigned ivl_scope_func_width(ivl_scope_t net)
{
      assert(net);
      assert(net->type_ == IVL_SCT_FUNCTION);
      assert(net->func_type==IVL_VT_LOGIC || net->func_type==IVL_VT_BOOL);
      return net->func_width;
}

extern "C" unsigned ivl_scope_is_auto(ivl_scope_t net)
{
      assert(net);
      return net->is_auto;
}

extern "C" unsigned ivl_scope_is_disable_target(ivl_scope_t net)
{
      assert(net);
      return net->is_disable_target;
}

extern "C" unsigned ivl_scope_auto_frame(ivl_scope_t net)
{
      assert(net);
      return net->auto_frame;
}

extern "C" unsigned ivl_scope_program(ivl_scope_t net)
{
      assert(net);
      return net->is_program;
}

extern "C" unsigned ivl_scope_is_interface(ivl_scope_t net)
{
      assert(net);
      return net->is_interface;
}

extern "C" unsigned ivl_scope_modports(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->modport_names().size();
}

extern "C" unsigned ivl_scope_sequence_decls(ivl_scope_t net)
{
      assert(net && net->net_);
      return net->net_->sequence_decls().size();
}

extern "C" const char* ivl_scope_sequence_decl_name(ivl_scope_t net, unsigned idx)
{
      assert(net && net->net_);
      const vector<perm_string>&names = net->net_->sequence_decls();
      if (idx >= names.size())
	    return 0;
      return names[idx].str();
}

extern "C" unsigned ivl_scope_sequence_decl_formal_count(ivl_scope_t net,
							unsigned idx)
{
      assert(net && net->net_);
      return net->net_->sequence_decl_formal_count(idx);
}

extern "C" const char* ivl_scope_sequence_decl_formal_name(ivl_scope_t net,
							unsigned idx,
							unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->sequence_decl_formal_name(idx, formal_idx);
}

extern "C" int ivl_scope_sequence_decl_formal_kind(ivl_scope_t net,
						  unsigned idx,
						  unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->sequence_decl_formal_kind(idx, formal_idx);
}

extern "C" ivl_type_t ivl_scope_sequence_decl_formal_type(ivl_scope_t net,
							  unsigned idx,
							  unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->sequence_decl_formal_type(idx, formal_idx);
}

extern "C" unsigned ivl_scope_sequence_decl_formal_local_input(
							ivl_scope_t net, unsigned idx,
							unsigned formal_idx)
{
      assert(net && net->net_);
      return net->net_->sequence_decl_formal_local_input(idx, formal_idx);
}

extern "C" ivl_expr_t ivl_scope_sequence_decl_formal_default_expr(
							ivl_scope_t net, unsigned idx,
							unsigned formal_idx)
{
      if (!net || !net->aux_ || !net->aux_->sequence_formal_exprs)
	    return 0;
      const std::vector<std::vector<ivl_expr_t> >&list =
	    *net->aux_->sequence_formal_exprs;
      if (idx >= list.size() || formal_idx >= list[idx].size())
	    return 0;
      return list[idx][formal_idx];
}

extern "C" const char* ivl_scope_modport_name(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->net_);
      const vector<perm_string>&names = net->net_->modport_names();
      if (idx >= names.size())
	    return 0;
      return names[idx].str();
}

/* M12-6: per-modport port lists with VPI direction codes. */
extern "C" unsigned ivl_scope_modport_ports(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->net_);
      if (idx >= net->net_->modport_names().size())
	    return 0;
      return static_cast<unsigned>(net->net_->modport_ports(idx).size());
}

extern "C" const char* ivl_scope_modport_port_name(ivl_scope_t net,
						   unsigned idx, unsigned pidx)
{
      assert(net);
      assert(net->net_);
      if (idx >= net->net_->modport_names().size())
	    return 0;
      const NetScope::modport_port_list_t&ports = net->net_->modport_ports(idx);
      if (pidx >= ports.size())
	    return 0;
      return ports[pidx].first.str();
}

extern "C" int ivl_scope_modport_port_dir(ivl_scope_t net,
					  unsigned idx, unsigned pidx)
{
      assert(net);
      assert(net->net_);
      if (idx >= net->net_->modport_names().size())
	    return 5;
      const NetScope::modport_port_list_t&ports = net->net_->modport_ports(idx);
      if (pidx >= ports.size())
	    return 5;
      return ports[pidx].second;
}

extern "C" int ivl_scope_is_dpi_import(ivl_scope_t net)
{
      assert(net);
      return net->is_dpi_import ? 1 : 0;
}

extern "C" int ivl_scope_is_virtual_method(ivl_scope_t net)
{
      assert(net);
      return net->is_virtual_method ? 1 : 0;
}

extern "C" const char*ivl_scope_dpi_c_name(ivl_scope_t net)
{
      assert(net);
      ivl_scope_proc_s*proc = net->proc_();
      return proc ? proc->dpi_c_name : 0;
}

extern "C" int ivl_scope_dpi_pure(ivl_scope_t net)
{
      assert(net);
      return net->dpi_pure ? 1 : 0;
}

extern "C" int ivl_scope_dpi_context(ivl_scope_t net)
{
      assert(net);
      return net->dpi_context ? 1 : 0;
}

extern "C" int ivl_scope_dpi_cstr(ivl_scope_t net)
{
      assert(net);
      if (!net->is_dpi_import && !net->is_dpi_export)
	    return 0;
      return net->dpi_legacy ? IVL_DPI : IVL_DPI_C;
}

extern "C" int ivl_scope_is_dpi_export(ivl_scope_t net)
{
      assert(net);
      return net->is_dpi_export ? 1 : 0;
}

extern "C" const char*ivl_scope_dpi_export_c_name(ivl_scope_t net)
{
      assert(net);
      ivl_scope_proc_s*proc = net->proc_();
      return proc ? proc->dpi_export_c_name : 0;
}

extern "C" unsigned ivl_scope_is_cell(ivl_scope_t net)
{
      assert(net);
      return net->is_cell;
}

extern "C" unsigned ivl_scope_lineno(ivl_scope_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_lineno();
}

extern "C" int ivl_scope_stmt_coverage(ivl_scope_t net)
{
      assert(net);
      return net->net_ && net->type_ == IVL_SCT_MODULE
	    && !net->is_program && !net->is_interface
	    && !net->net_->statement_coverage_unavailable;
}

extern "C" unsigned ivl_scope_logs(ivl_scope_t net)
{
      assert(net);
      ivl_scope_objects_s*objects = net->objects_();
      return objects ? objects->nlog_ : 0;
}

extern "C" ivl_net_logic_t ivl_scope_log(ivl_scope_t net, unsigned idx)
{
      assert(net);
      ivl_scope_objects_s*objects = net->objects_();
      assert(objects && idx < objects->nlog_);
      return objects->log_[idx];
}

extern "C" unsigned ivl_scope_lpms(ivl_scope_t net)
{
      assert(net);
      ivl_scope_objects_s*objects = net->objects_();
      return objects ? objects->nlpm_ : 0;
}

extern "C" ivl_lpm_t ivl_scope_lpm(ivl_scope_t net, unsigned idx)
{
      assert(net);
      ivl_scope_objects_s*objects = net->objects_();
      assert(objects && idx < objects->nlpm_);
      return objects->lpm_[idx];
}

static unsigned scope_name_len(ivl_scope_t net)
{
      unsigned len = 0;

      for (ivl_scope_t cur = net ;  cur ;  cur = cur->parent)
	    len += strlen(cur->name_) + 1;

      return len;
}

static void push_scope_basename(ivl_scope_t net, char*buf)
{
      assert(net);
      if (net->parent == 0) {
	    strcpy(buf, net->name_);
	    return;
      }

      push_scope_basename(net->parent, buf);
      strcat(buf, ".");
      strcat(buf, net->name_);
}

extern "C" const char* ivl_scope_name(ivl_scope_t net)
{
      assert(net);
      static char*name_buffer = 0;
      static unsigned name_size = 0;

      if (net->parent == 0)
	    return net->name_;

      unsigned needlen = scope_name_len(net);

      if (name_size < needlen) {
	    name_buffer = static_cast<char*>(realloc(name_buffer, needlen));
	    name_size = needlen;
      }

      push_scope_basename(net, name_buffer);

      return name_buffer;
}

extern "C" unsigned ivl_scope_params(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->param ? net->aux_->param->size() : 0;
}

extern "C" ivl_parameter_t ivl_scope_param(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->aux_ && net->aux_->param);
      assert(idx < net->aux_->param->size());
      return &(*net->aux_->param)[idx];
}

extern "C" ivl_scope_t ivl_scope_parent(ivl_scope_t net)
{
      assert(net);
      return net->parent;
}


extern "C" unsigned ivl_scope_mod_module_ports(ivl_scope_t net)
{
      assert(net);
      assert(net->type_ == IVL_SCT_MODULE );
      assert(net->net_);
      return static_cast<unsigned>(net->net_->module_port_info().size());
}

extern "C" ivl_expr_t ivl_scope_mod_module_port_highconn(ivl_scope_t net,
							 unsigned idx)
{
      assert(net);
      if (!net->aux_ || !net->aux_->port_highconns
	  || idx >= net->aux_->port_highconns->size())
	    return 0;
      return (*net->aux_->port_highconns)[idx];
}

extern "C" ivl_scope_t ivl_scope_mod_module_port_iface(ivl_scope_t net,
						      unsigned idx,
						      const char**modport)
{
      assert(net);
      if (modport) *modport = 0;
      if (!net->aux_ || !net->aux_->port_ifaces
	  || idx >= net->aux_->port_ifaces->size())
	    return 0;
      if (modport) *modport = (*net->aux_->port_ifaces)[idx].second;
      return (*net->aux_->port_ifaces)[idx].first;
}

extern "C" ivl_expr_t ivl_scope_mod_module_port_lowconn(ivl_scope_t net,
							unsigned idx)
{
      assert(net);
      if (!net->aux_ || !net->aux_->port_lowconns
	  || idx >= net->aux_->port_lowconns->size())
	    return 0;
      return (*net->aux_->port_lowconns)[idx];
}

static const ivl_inst_array_s* inst_array_(ivl_scope_t net, unsigned idx)
{
      assert(net);
      if (!net->aux_ || !net->aux_->inst_arrays
	  || idx >= net->aux_->inst_arrays->size())
	    return 0;
      return &(*net->aux_->inst_arrays)[idx];
}

extern "C" unsigned ivl_scope_inst_arrays(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->inst_arrays
	    ? static_cast<unsigned>(net->aux_->inst_arrays->size()) : 0;
}

extern "C" const char* ivl_scope_inst_array_name(ivl_scope_t net,
						  unsigned idx,
						  long*left, long*right)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      if (!arr) return 0;
      if (left) *left = arr->left;
      if (right) *right = arr->right;
      return arr->name;
}

extern "C" unsigned ivl_scope_inst_array_rank(ivl_scope_t net,
						unsigned idx)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      if (!arr) return 0;
      return arr->ranges.empty() ? 1 : static_cast<unsigned>(arr->ranges.size());
}

extern "C" unsigned ivl_scope_inst_array_count(ivl_scope_t net,
						unsigned idx)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      return arr ? static_cast<unsigned>(arr->elements.size()) : 0;
}

extern "C" void ivl_scope_inst_array_range(ivl_scope_t net, unsigned idx,
						unsigned range,
						long*left, long*right)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      if (!arr) return;
      if (!arr->ranges.empty()) {
	    if (range >= arr->ranges.size()) return;
	    if (left) *left = arr->ranges[range].first;
	    if (right) *right = arr->ranges[range].second;
      } else if (range == 0) {
	    if (left) *left = arr->left;
	    if (right) *right = arr->right;
      }
}

extern "C" ivl_scope_t ivl_scope_inst_array_element(ivl_scope_t net,
						    unsigned idx,
						    unsigned elem)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      return arr && elem < arr->elements.size() ? arr->elements[elem] : 0;
}

extern "C" unsigned ivl_scope_inst_array_conns(ivl_scope_t net, unsigned idx)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      return arr ? static_cast<unsigned>(arr->conns.size()) : 0;
}

extern "C" ivl_expr_t ivl_scope_inst_array_conn(ivl_scope_t net,
						unsigned idx, unsigned conn)
{
      const ivl_inst_array_s*arr = inst_array_(net, idx);
      return arr && conn < arr->conns.size() ? arr->conns[conn] : 0;
}

extern "C" const char *ivl_scope_mod_module_port_name(ivl_scope_t net, unsigned idx )
{
      assert(net);
      assert(net->type_ == IVL_SCT_MODULE );
      assert(net->net_);
      const vector<PortInfo>&ports = net->net_->module_port_info();
      assert(idx < ports.size());

      return ports[idx].name;
}

extern "C" ivl_signal_port_t ivl_scope_mod_module_port_type(ivl_scope_t net, unsigned idx )
{
      assert(net);
      assert(net->net_);
      const vector<PortInfo>&ports = net->net_->module_port_info();
      assert(idx < ports.size());
      switch( ports[idx].type )
      {
      case PortType::PINPUT : return IVL_SIP_INPUT;
      case PortType::POUTPUT : return IVL_SIP_OUTPUT;
      case PortType::PINOUT : return IVL_SIP_INOUT;
      default : return IVL_SIP_NONE;
      }
}

extern "C" int ivl_scope_mod_module_port_vpi_type(ivl_scope_t net, unsigned idx )
{
      assert(net);
      assert(net->type_ == IVL_SCT_MODULE );
      assert(net->net_);
      const vector<PortInfo>&ports = net->net_->module_port_info();
      assert(idx < ports.size());
      return static_cast<int>(ports[idx].vpi_type);
}

extern "C" unsigned ivl_scope_mod_module_port_width(ivl_scope_t net, unsigned idx )
{
    assert(net);
    assert(net->net_);
    const vector<PortInfo>&ports = net->net_->module_port_info();
    assert(idx < ports.size());
    return ports[idx].width;
}

extern "C" ivl_net_logic_t ivl_scope_mod_module_port_buffer(ivl_scope_t net, unsigned idx )
{
    assert(net);
    assert(net->net_);
    const vector<PortInfo>&ports = net->net_->module_port_info();
    assert(idx < ports.size());
    return ports[idx].buffer;
}

extern "C" unsigned ivl_scope_ports(ivl_scope_t net)
{
      assert(net);
      if (net->type_ == IVL_SCT_MODULE ||
          net->type_ == IVL_SCT_FUNCTION ||
          net->type_ == IVL_SCT_TASK) {
	    ivl_scope_proc_s*proc = net->proc_();
	    return proc ? proc->ports : 0;
      }
      return 0;
}

extern "C" ivl_signal_t ivl_scope_port(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_SCT_FUNCTION ||
             net->type_ == IVL_SCT_TASK);
      ivl_scope_proc_s*proc = net->proc_();
      assert(proc && idx < proc->ports);
      return proc->u_.port[idx];
}

extern "C" ivl_nexus_t ivl_scope_mod_port(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_SCT_MODULE);
      ivl_scope_proc_s*proc = net->proc_();
      assert(proc && idx < proc->ports);
      return proc->u_.nex[idx];
}

extern "C" unsigned ivl_scope_sigs(ivl_scope_t net)
{
      assert(net);
      return net->sigs_.size();
}

extern "C" ivl_signal_t ivl_scope_sig(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->sigs_.size());
      return net->sigs_[idx];
}

extern "C" unsigned ivl_path_delay_exprs(ivl_delaypath_t net)
{
      assert(net);
      return net->exprs.size();
}

extern "C" unsigned ivl_path_delay_expr_tokens(ivl_delaypath_t net,
					       unsigned expr)
{
      assert(net && expr < net->exprs.size());
      return net->exprs[expr].size();
}

extern "C" int ivl_path_delay_expr_token(ivl_delaypath_t net, unsigned expr,
					 unsigned idx, double*value,
					 ivl_signal_t*sig)
{
      assert(net && expr < net->exprs.size() && idx < net->exprs[expr].size());
      const ivl_delaypath_s::token_s&tok = net->exprs[expr][idx];
      if (value) *value = tok.value;
      if (sig) *sig = tok.sig;
      return tok.kind;
}

extern "C" unsigned ivl_scope_tchks(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->tchks ? net->aux_->tchks->size() : 0;
}

extern "C" ivl_tchk_t ivl_scope_tchk(ivl_scope_t net, unsigned idx)
{
      assert(idx < ivl_scope_tchks(net));
      return (*net->aux_->tchks)[idx];
}

extern "C" int ivl_tchk_type(ivl_tchk_t net)
{
      assert(net);
      return net->type;
}

extern "C" const char* ivl_tchk_file(ivl_tchk_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_tchk_lineno(ivl_tchk_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_signal_t ivl_tchk_term_sig(ivl_tchk_t net, unsigned term)
{
      assert(net && term < 2);
      return net->term[term].sig;
}

extern "C" int ivl_tchk_term_bit(ivl_tchk_t net, unsigned term, long*bit)
{
      assert(net && term < 2 && bit);
      *bit = net->term[term].bit;
      return net->term[term].has_bit;
}

extern "C" unsigned ivl_tchk_term_edge(ivl_tchk_t net, unsigned term)
{
      assert(net && term < 2);
      return net->term[term].edge;
}

extern "C" ivl_signal_t ivl_tchk_term_condit(ivl_tchk_t net, unsigned term)
{
      assert(net && term < 2);
      return net->term[term].condit;
}

extern "C" const char* ivl_tchk_term_condition_text(ivl_tchk_t net,
						    unsigned term)
{
      assert(net && term < 2);
      return net->term[term].condition_text;
}

extern "C" unsigned ivl_tchk_limits(ivl_tchk_t net)
{
      assert(net);
      return net->limits.size();
}

extern "C" ivl_signal_t ivl_tchk_limit_sig(ivl_tchk_t net, unsigned idx)
{
      assert(net && idx < net->limit_sigs.size());
      return net->limit_sigs[idx];
}

extern "C" double ivl_tchk_limit(ivl_tchk_t net, unsigned idx)
{
      assert(net && idx < net->limits.size());
      return net->limits[idx];
}

extern "C" double ivl_tchk_limit_shift(ivl_tchk_t net, unsigned idx)
{
      assert(net && idx < net->limits.size());
      return idx < net->shifts.size() ? net->shifts[idx] : 0.0;
}

extern "C" ivl_signal_t ivl_tchk_notifier(ivl_tchk_t net)
{
      assert(net);
      return net->notifier;
}

extern "C" unsigned ivl_scope_alias_stmts(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->alias_stmts
	   ? net->aux_->alias_stmts->size() : 0;
}

extern "C" ivl_alias_stmt_t ivl_scope_alias_stmt(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(idx < ivl_scope_alias_stmts(net));
      return &(*net->aux_->alias_stmts)[idx];
}

extern "C" unsigned ivl_alias_stmt_operands(ivl_alias_stmt_t net)
{
      assert(net);
      return net->operands.size();
}

extern "C" ivl_signal_t ivl_alias_stmt_operand(ivl_alias_stmt_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->operands.size());
      return net->operands[idx].signal;
}

extern "C" ivl_expr_t ivl_alias_stmt_operand_expr(ivl_alias_stmt_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->operands.size());
      return net->operands[idx].value;
}

extern "C" unsigned ivl_alias_stmt_operand_selects(ivl_alias_stmt_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->operands.size());
      return net->operands[idx].selects.size();
}

extern "C" ivl_alias_select_t ivl_alias_stmt_operand_select(ivl_alias_stmt_t net,
							    unsigned idx, unsigned sel)
{
      assert(net);
      assert(idx < net->operands.size());
      assert(sel < net->operands[idx].selects.size());
      return net->operands[idx].selects[sel];
}

extern "C" const char* ivl_alias_stmt_operand_parent(ivl_alias_stmt_t net,
						     unsigned idx)
{
      assert(net);
      assert(idx < net->operands.size());
      return net->operands[idx].unpacked_parent.empty()
	    ? nullptr : net->operands[idx].unpacked_parent.c_str();
}

extern "C" ivl_alias_operand_t ivl_alias_stmt_operand_handle(
      ivl_alias_stmt_t net, unsigned idx)
{
      assert(net);
      assert(idx < net->operands.size());
      return &net->operands[idx];
}

extern "C" ivl_expr_t ivl_alias_operand_expr(ivl_alias_operand_t operand)
{
      assert(operand);
      return operand->value;
}

extern "C" ivl_signal_t ivl_alias_operand_signal(ivl_alias_operand_t operand)
{
      assert(operand);
      return operand->signal;
}

extern "C" int ivl_alias_operand_is_pattern(ivl_alias_operand_t operand)
{
      assert(operand);
      return operand->is_pattern ? 1 : 0;
}

extern "C" unsigned ivl_alias_operand_selects(ivl_alias_operand_t operand)
{
      assert(operand);
      return operand->selects.size();
}

extern "C" ivl_alias_select_t ivl_alias_operand_select(
      ivl_alias_operand_t operand, unsigned sel)
{
      assert(operand);
      assert(sel < operand->selects.size());
      return operand->selects[sel];
}

extern "C" const char* ivl_alias_operand_parent(ivl_alias_operand_t operand)
{
      assert(operand);
      return operand->unpacked_parent.empty()
	    ? nullptr : operand->unpacked_parent.c_str();
}

extern "C" unsigned ivl_alias_operand_children(ivl_alias_operand_t operand)
{
      assert(operand);
      return operand->children.size();
}

extern "C" ivl_alias_operand_t ivl_alias_operand_child(
      ivl_alias_operand_t operand, unsigned idx)
{
      assert(operand);
      assert(idx < operand->children.size());
      return &operand->children[idx];
}

extern "C" const char* ivl_alias_stmt_file(ivl_alias_stmt_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_alias_stmt_lineno(ivl_alias_stmt_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" unsigned ivl_scope_defparams(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->defparams
	   ? net->aux_->defparams->size() : 0;
}

extern "C" ivl_defparam_t ivl_scope_defparam(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(idx < ivl_scope_defparams(net));
      return &(*net->aux_->defparams)[idx];
}

extern "C" ivl_parameter_t ivl_defparam_parameter(ivl_defparam_t net)
{
      assert(net);
      return net->param;
}

extern "C" ivl_expr_t ivl_defparam_rhs(ivl_defparam_t net)
{
      assert(net);
      return net->rhs;
}

extern "C" const char* ivl_defparam_file(ivl_defparam_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_defparam_lineno(ivl_defparam_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" unsigned ivl_scope_contassigns(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->contassigns
	   ? net->aux_->contassigns->size() : 0;
}

extern "C" unsigned ivl_scope_fsm_states(ivl_scope_t net)
{
      return net->aux_ && net->aux_->fsm_states
	   ? net->aux_->fsm_states->size() : 0;
}

extern "C" const char* ivl_scope_fsm_state(ivl_scope_t net, unsigned idx,
                                          ivl_signal_t*signal, int*has_initializer)
{
      assert(idx < ivl_scope_fsm_states(net));
      const auto&fsm = (*net->aux_->fsm_states)[idx];
      *signal = fsm.signal;
      *has_initializer = fsm.has_initializer;
      return fsm.encodings.c_str();
}

extern "C" ivl_contassign_t ivl_scope_contassign(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(idx < ivl_scope_contassigns(net));
      return &(*net->aux_->contassigns)[idx];
}

extern "C" ivl_expr_t ivl_contassign_lval(ivl_contassign_t net)
{
      assert(net);
      return net->lval;
}

extern "C" ivl_expr_t ivl_contassign_rval(ivl_contassign_t net)
{
      assert(net);
      return net->rval;
}

extern "C" const char* ivl_contassign_driver(ivl_contassign_t net)
{
      assert(net);
      return net->driver.nil() ? 0 : net->driver.str();
}

extern "C" ivl_drive_t ivl_contassign_drive0(ivl_contassign_t net)
{
      assert(net);
      return net->drive0;
}

extern "C" ivl_drive_t ivl_contassign_drive1(ivl_contassign_t net)
{
      assert(net);
      return net->drive1;
}

extern "C" unsigned ivl_contassign_delays(ivl_contassign_t net)
{
      assert(net);
      return static_cast<unsigned>(net->delays.size());
}

extern "C" ivl_expr_t ivl_contassign_delay(ivl_contassign_t net, unsigned idx)
{
      assert(net);
      return idx < net->delays.size() ? net->delays[idx] : 0;
}

extern "C" int ivl_contassign_net_decl(ivl_contassign_t net)
{
      assert(net);
      return net->net_decl;
}

extern "C" const char* ivl_contassign_file(ivl_contassign_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_contassign_lineno(ivl_contassign_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" unsigned ivl_scope_switches(ivl_scope_t net)
{
      assert(net);
      return net->aux_ && net->aux_->switches
	   ? net->aux_->switches->size() : 0;
}

extern "C" ivl_switch_t ivl_scope_switch(ivl_scope_t net, unsigned idx)
{
      assert(net);
      assert(net->aux_ && net->aux_->switches);
      assert(idx < net->aux_->switches->size());
      return (*net->aux_->switches)[idx];
}

extern "C" int ivl_scope_time_precision(ivl_scope_t net)
{
      assert(net);
      return net->time_precision;
}

extern "C" int ivl_scope_time_units(ivl_scope_t net)
{
      assert(net);
      return net->time_units;
}

extern "C" ivl_scope_type_t ivl_scope_type(ivl_scope_t net)
{
      assert(net);
      return net->type_;
}

extern "C" const char* ivl_scope_tname(ivl_scope_t net)
{
      assert(net);
      return net->tname_;
}

extern "C" const char* ivl_scope_library(ivl_scope_t net)
{
      assert(net);
      return net->net_->module_library().str();
}

extern "C" const char* ivl_scope_config(ivl_scope_t net)
{
      assert(net);
      const PConfig*cfg = config_scope_binding(net->net_);
      if (!cfg)
	    return nullptr;

      std::string name = std::string(cfg->library.str()) + "." + cfg->name.str();
      return api_strings.add(name.c_str());
}

extern "C" int ivl_signal_array_base(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return dll_target_signal_array_base(net->net_);
}

extern "C" unsigned ivl_signal_array_count(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return dll_target_signal_array_words(net->net_);
}

extern "C" unsigned ivl_signal_array_addr_swapped(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return dll_target_signal_array_addr_swapped(net->net_)? 1 : 0;
}

extern "C" unsigned ivl_signal_dimensions(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->unpacked_dimensions();
}

extern "C" int ivl_signal_array_dim_msb(ivl_signal_t net, unsigned dim)
{
      assert(net);
      assert(net->net_);
      const netranges_t& dims = net->net_->unpacked_dims();
      if (dim >= dims.size())
	    return 0;
      return dims[dim].get_msb();
}

extern "C" int ivl_signal_array_dim_lsb(ivl_signal_t net, unsigned dim)
{
      assert(net);
      assert(net->net_);
      const netranges_t& dims = net->net_->unpacked_dims();
      if (dim >= dims.size())
	    return 0;
      return dims[dim].get_lsb();
}

extern "C" ivl_discipline_t ivl_signal_discipline(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_discipline();
}

extern "C" const char* ivl_signal_attr(ivl_signal_t net, const char*key)
{
      assert(net);
      assert(net->net_);
      unsigned nattr = net->net_->attr_cnt();
      if (nattr == 0)
	    return 0;
      assert(net->aux_);
      assert(net->aux_->attr);

      for (unsigned idx = 0 ;  idx < nattr ;  idx += 1)

	    if (strcmp(key, net->aux_->attr[idx].key) == 0)
		  return net->aux_->attr[idx].type == IVL_ATT_STR
			? net->aux_->attr[idx].val.str
			: 0;

      return 0;
}

extern "C" unsigned ivl_signal_attr_cnt(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->attr_cnt();
}

extern "C" ivl_attribute_t ivl_signal_attr_val(ivl_signal_t net, unsigned idx)
{
      assert(net);
      assert(net->net_);
      assert(idx < net->net_->attr_cnt());
      assert(net->aux_);
      assert(net->aux_->attr);
      return net->aux_->attr + idx;
}

extern "C" const ivl_decl_attr_s* ivl_signal_decl_attr(ivl_signal_t net,
						     unsigned idx)
{
      assert(net);
      if (!net->aux_ || idx >= net->aux_->decl_attr_count)
	    return nullptr;
      return net->aux_->decl_attrs + idx;
}

extern "C" const char* ivl_signal_basename(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->name().str();
}

extern "C" const char* ivl_signal_name(ivl_signal_t net)
{
      assert(net);
      static char*name_buffer = 0;
      static unsigned name_size = 0;

      assert(net->net_);
      ivl_scope_t scope = net->net_->scope()->target_scope();
      const char*basename = net->net_->name().str();
      unsigned needlen = scope_name_len(scope);
      needlen += strlen(basename) + 2;

      if (name_size < needlen) {
	    name_buffer = static_cast<char*>(realloc(name_buffer, needlen));
	    name_size = needlen;
      }

      push_scope_basename(scope, name_buffer);
      strcat(name_buffer, ".");
      strcat(name_buffer, basename);

      return name_buffer;
}

extern "C" ivl_nexus_t ivl_signal_nex(ivl_signal_t net, unsigned word)
{
      assert(net);
      assert(net->net_);
      unsigned array_words = dll_target_signal_array_words(net->net_);
      assert(word < array_words);
      if (array_words > 1) {
	    if (net->pins) {
		return net->pins[word];
	    } else {
		// net->pins can be NULL for a virtualized reg array.
		assert(net->type_ == IVL_SIT_REG);
		return NULL;
	    }
      } else {
	    return net->pin;
      }
}

extern "C" unsigned ivl_signal_packed_dimensions(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->packed_dims().size();
}

extern "C" int ivl_signal_packed_msb(ivl_signal_t net, unsigned dim)
{
      assert(net);
      assert(net->net_);
      const netranges_t& dims = net->net_->packed_dims();
      assert(dim < dims.size());
      return dims[dim].get_msb();
}

extern "C" int ivl_signal_packed_lsb(ivl_signal_t net, unsigned dim)
{
      assert(net);
      assert(net->net_);
      const netranges_t& dims = net->net_->packed_dims();
      assert(dim < dims.size());
      return dims[dim].get_lsb();
}

extern "C" int ivl_signal_msb(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      const netranges_t& dims = net->net_->packed_dims();
      if (dims.empty())
	    return 0;

      assert(dims.size() == 1);
      return dims[0].get_msb();
}

extern "C" int ivl_signal_lsb(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      const netranges_t& dims = net->net_->packed_dims();
      if (dims.empty())
	    return 0;

      assert(dims.size() == 1);
      return dims[0].get_lsb();
}

extern "C" ivl_scope_t ivl_signal_scope(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->scope()->target_scope();
}

extern "C" unsigned ivl_signal_width(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      assert(net->net_->net_type());
      return net->net_->net_type()->packed_width();
}

extern "C" ivl_signal_port_t ivl_signal_port(ivl_signal_t net)
{
      assert(net);
      return static_cast<ivl_signal_port_t>(net->port_);
}

extern "C" int ivl_signal_const(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_const() ? 1 : 0;
}

extern "C" int ivl_signal_ref_static(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_ref_static() ? 1 : 0;
}

extern "C" int ivl_signal_module_port_index(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_module_port_index();
}

extern "C" int ivl_signal_local(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->local_flag()? 1 : 0;
}

extern "C" int ivl_signal_decl_init(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->decl_init()? 1 : 0;
}

extern "C" int ivl_signal_comb_driven(ivl_signal_t net)
{
      assert(net);
      return net->net_ && net->net_->comb_written()? 1 : 0;
}

extern "C" int ivl_signal_declared_net_type(ivl_signal_t net)
{
      return net ? (int)net->declared_kind_ : 1;
}

extern "C" ivl_drive_t ivl_signal_charge_strength(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->declared_charge_strength();
}

extern "C" ivl_lifetime_t ivl_signal_lifetime(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->lifetime_override();
}

extern "C" int ivl_signal_signed(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      assert(net->net_->net_type());
      return net->net_->net_type()->get_signed()? 1 : 0;
}

extern "C" unsigned ivl_signal_forced_net(ivl_signal_t net)
{
      assert(net);
      return net->forced_net_;
}

extern "C" const char* ivl_signal_file(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_file().str();
}

extern "C" unsigned ivl_signal_lineno(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->get_lineno();
}

extern "C" int ivl_signal_integer(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      ivl_type_t net_type = net->net_->net_type();
      if (const netvector_t*vec = dynamic_cast<const netvector_t*> (net_type))
	    return vec->get_isint()? 1 : 0;
      else if (const netenum_t*enm = dynamic_cast<const netenum_t*> (net_type))
	    return enm->get_isint()? 1 : 0;
      else
	    return 0;
}

extern "C" int ivl_signal_is_time(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->net_type() == &netvector_t::time_signed
	  || net->net_->net_type() == &netvector_t::time_unsigned;
}

extern "C" ivl_variable_type_t ivl_signal_data_type(ivl_signal_t net)
{
      if (!net) {
	    fprintf(stderr, "Warning: ivl_signal_data_type called with null signal; returning NO_TYPE\n");
	    return IVL_VT_NO_TYPE;
      }
      assert(net->net_);
      ivl_type_t net_type = net->net_->net_type();
      if (!net_type) return IVL_VT_NO_TYPE;
      // Guard against corrupted type objects (e.g. compile-progress placeholder
      // signals whose net_type was allocated but never properly constructed).
      // A valid C++ vtable pointer on x86_64 must be non-zero, above the first
      // page, and naturally aligned (8 bytes). Anything else is a corrupt object.
      { const uintptr_t vtbl = *reinterpret_cast<const uintptr_t* const>(net_type);
	if (!vtbl || vtbl < 0x10000UL || (vtbl & (sizeof(void*)-1)) != 0)
	      return IVL_VT_NO_TYPE;
      }
      return net_type->base_type();
}

extern "C" ivl_type_t ivl_signal_net_type(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->net_type();
}

extern "C" int ivl_signal_is_interconnect(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->is_interconnect();
}

extern "C" int ivl_signal_is_user_nettype(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->user_nettype() != 0;
}

static const netstruct_t* builtin_struct_net_record_(ivl_signal_t net)
{
      if (!net || !net->net_)
	    return 0;
      const netstruct_t*record = net->net_->struct_type();
      if (!record || record->packed() || record->union_flag())
	    return 0;
      if (record->members().empty()
	  || !net->net_->resolve_builtin_net_struct_member(0))
	    return 0;
      return record;
}

extern "C" unsigned ivl_signal_unpacked_struct_member_count(ivl_signal_t net)
{
      const netstruct_t*record = builtin_struct_net_record_(net);
      return record ? record->members().size() : 0;
}

extern "C" ivl_signal_t ivl_signal_unpacked_struct_member(ivl_signal_t net,
                                                             unsigned idx)
{
      if (!builtin_struct_net_record_(net))
	    return 0;
      NetNet*member = net->net_->resolve_builtin_net_struct_member(idx);
      return member ? member->target_signal() : 0;
}

extern "C" const char* ivl_signal_unpacked_struct_member_name(ivl_signal_t net,
                                                                unsigned idx)
{
      const netstruct_t*record = builtin_struct_net_record_(net);
      if (!record || idx >= record->members().size())
	    return 0;
      return record->members()[idx].name;
}

extern "C" int ivl_signal_interconnect_declared_shape(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->interconnect_declared_shape();
}

extern "C" unsigned ivl_signal_interconnect_packed_rank(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->interconnect_packed_rank();
}

extern "C" void ivl_signal_interconnect_packed_bounds(ivl_signal_t net,
                    unsigned dim, int*left, int*right)
{
      assert(net);
      assert(net->net_);
      const netrange_t&range = net->net_->interconnect_packed_dim(dim);
      *left = range.get_msb();
      *right = range.get_lsb();
}

extern "C" unsigned ivl_signal_interconnect_leaf_types(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->interconnect_leaf_type_count();
}

extern "C" void ivl_signal_interconnect_leaf_position(ivl_signal_t net,
                    unsigned idx, unsigned*word, unsigned*bit)
{
      assert(net);
      assert(net->net_);
      unsigned long w = 0, b = 0;
      ivl_type_t type = 0;
      const std::vector<perm_string>*aliases = 0;
      if (!net->net_->interconnect_leaf_type_at(idx, w, b, type, aliases))
            return;
      if (word) *word = static_cast<unsigned>(w);
      if (bit) *bit = static_cast<unsigned>(b);
}

extern "C" ivl_type_t ivl_signal_interconnect_leaf_type(ivl_signal_t net,
                    unsigned idx)
{
      assert(net);
      assert(net->net_);
      unsigned long w = 0, b = 0;
      ivl_type_t type = 0;
      const std::vector<perm_string>*aliases = 0;
      if (!net->net_->interconnect_leaf_type_at(idx, w, b, type, aliases))
            return 0;
      return type;
}

extern "C" unsigned ivl_signal_interconnect_leaf_typedef_aliases(
      ivl_signal_t net, unsigned idx)
{
      assert(net);
      assert(net->net_);
      unsigned long w = 0, b = 0;
      ivl_type_t type = 0;
      const std::vector<perm_string>*aliases = 0;
      if (!net->net_->interconnect_leaf_type_at(idx, w, b, type, aliases))
            return 0;
      return static_cast<unsigned>(aliases->size());
}

extern "C" const char* ivl_signal_interconnect_leaf_typedef_alias(
      ivl_signal_t net, unsigned idx, unsigned adx)
{
      assert(net);
      assert(net->net_);
      unsigned long w = 0, b = 0;
      ivl_type_t type = 0;
      const std::vector<perm_string>*aliases = 0;
      if (!net->net_->interconnect_leaf_type_at(idx, w, b, type, aliases)
          || adx >= aliases->size())
            return 0;
      return (*aliases)[adx].str();
}

extern "C" ivl_scope_t ivl_signal_resolution_function(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      if (const NetNetType*user_type = net->net_->user_nettype()) {
	    if (const NetFuncDef*resolver = user_type->resolution_function())
		  return resolver->scope()->target_scope();
      }
      return 0;
}

extern "C" unsigned ivl_signal_npath(ivl_signal_t net)
{
      assert(net);
      return net->aux_ ? net->aux_->npath : 0;
}

extern "C" ivl_delaypath_t ivl_signal_path(ivl_signal_t net, unsigned idx)
{
      assert(net);
      assert(net->aux_);
      assert(idx < net->aux_->npath);
      return net->aux_->path + idx;
}

extern "C" int ivl_signal_coerced_to_uwire(ivl_signal_t net)
{
      return net->net_->coerced_to_uwire();
}

extern "C" int ivl_signal_word_bit_driven(ivl_signal_t net, unsigned word,
                                         unsigned bit)
{
      assert(word < ivl_signal_array_count(net));
      assert(bit < ivl_signal_width(net));
      return net->net_->test_part_driven(bit, bit, word);
}

extern "C" ivl_signal_type_t ivl_signal_type(ivl_signal_t net)
{
      if (!net) {
	    fprintf(stderr, "ivl internal error: ivl_signal_type called with null signal\n");
# ifdef HAVE_EXECINFO_H
	    void*frames[32];
	    int depth = backtrace(frames, 32);
	    backtrace_symbols_fd(frames, depth, 2);
# endif
	    abort();
      }
      return static_cast<ivl_signal_type_t>(net->type_);
}

extern "C" ivl_statement_type_t ivl_statement_type(ivl_statement_t net)
{
      assert(net);
      return net->type_;
}

extern "C" const char* ivl_stmt_file(ivl_statement_t net)
{
      assert(net);
      return net->file.str();
}

extern "C" unsigned ivl_stmt_lineno(ivl_statement_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" unsigned ivl_stmt_coverage_ordinal(ivl_statement_t net, unsigned index)
{
      assert(net);
      const unsigned count = net->statement_coverage_enclosing_count_;
      if (index < count)
	    return net->statement_coverage_enclosing_[count - index - 1];
      index -= count;
      return index == 0 ? net->statement_coverage_ordinal_ : 0;
}

extern "C" ivl_scope_t ivl_stmt_block_scope(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_BLOCK:
	  case IVL_ST_FORK:
	  case IVL_ST_FORK_JOIN_ANY:
	  case IVL_ST_FORK_JOIN_NONE:
	    return net->u_.block_.scope;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_scope_t ivl_stmt_block_event_scope(ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_BLOCK)
	    return 0;
      return net->u_.block_.block_event_scope;
}

extern "C" ivl_randsequence_block_t
ivl_stmt_block_randsequence(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_BLOCK:
	  case IVL_ST_FORK:
	  case IVL_ST_FORK_JOIN_ANY:
	  case IVL_ST_FORK_JOIN_NONE:
	    return net->u_.block_.randsequence;
	  default:
	    assert(0);
	    return IVL_RANDSEQ_BLOCK_NONE;
      }
}

extern "C" int ivl_stmt_is_expect(ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_BLOCK)
	    return 0;
      return net->u_.block_.expect;
}

extern "C" const char* ivl_stmt_expect_label(ivl_statement_t net)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      return net->u_.block_.expect_info->label;
}

extern "C" ivl_statement_t ivl_stmt_expect_action(ivl_statement_t net, int pass)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      const auto*expect = net->u_.block_.expect_info;
      return pass ? expect->pass : expect->fail;
}

extern "C" ivl_expr_t ivl_stmt_expect_spec_expr(ivl_statement_t net)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      return net->u_.block_.expect_info->spec_expr;
}

extern "C" unsigned ivl_stmt_expect_spec_clock_count(ivl_statement_t net)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      return net->u_.block_.expect_info->spec_clock_count;
}

extern "C" int ivl_stmt_expect_spec_clock_edge(ivl_statement_t net,
						 unsigned idx)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      assert(idx < net->u_.block_.expect_info->spec_clock_count);
      return net->u_.block_.expect_info->spec_clock[idx].edge;
}

extern "C" ivl_expr_t ivl_stmt_expect_spec_clock_expr(ivl_statement_t net,
							unsigned idx)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      assert(idx < net->u_.block_.expect_info->spec_clock_count);
      return net->u_.block_.expect_info->spec_clock[idx].expr;
}

extern "C" ivl_expr_t ivl_stmt_expect_spec_clock_guard(ivl_statement_t net,
							 unsigned idx)
{
      assert(ivl_stmt_is_expect(net));
      assert(net->u_.block_.expect_info);
      assert(idx < net->u_.block_.expect_info->spec_clock_count);
      return net->u_.block_.expect_info->spec_clock[idx].guard;
}

extern "C" ivl_statement_t ivl_stmt_block_vpi_source(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_BLOCK);
      return net->u_.block_.vpi_source;
}

extern "C" ivl_flow_control_t ivl_stmt_break_kind(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_BREAK);
      return net->u_.flow_.kind;
}

extern "C" unsigned ivl_stmt_block_count(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_BLOCK:
	  case IVL_ST_FORK:
	  case IVL_ST_FORK_JOIN_ANY:
	  case IVL_ST_FORK_JOIN_NONE:
	    return net->u_.block_.nstmt_;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_statement_t ivl_stmt_block_source_event_body(
      ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_BLOCK
	  || !net->u_.block_.source_event_control)
	    return 0;
      return net->u_.block_.source_event_body;
}

extern "C" ivl_statement_t ivl_stmt_block_source_wait_body(
      ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_BLOCK
	  || !net->vpi_source_wait_condition_)
	    return 0;
      return net->u_.block_.source_wait_body;
}

extern "C" ivl_statement_t ivl_stmt_block_stmt(ivl_statement_t net,
					       unsigned i)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_BLOCK:
	  case IVL_ST_FORK:
	  case IVL_ST_FORK_JOIN_ANY:
	  case IVL_ST_FORK_JOIN_NONE:
	    return net->u_.block_.stmt_ + i;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_scope_t ivl_stmt_call(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ALLOC:
	    return net->u_.alloc_.scope;

	  case IVL_ST_DISABLE:
	    return net->u_.disable_.scope;

	  case IVL_ST_FREE:
	    return net->u_.free_.scope;

	  case IVL_ST_UTASK:
	    return net->u_.utask_.def;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_lane_slot(ivl_statement_t net)
{
      assert(net->type_ == IVL_ST_ALLOC || net->type_ == IVL_ST_FREE);
      return net->type_ == IVL_ST_ALLOC
	    ? net->u_.alloc_.lane_slot : net->u_.free_.lane_slot;
}

extern "C" unsigned ivl_stmt_is_super_call(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_UTASK);
      return net->u_.utask_.super_call;
}

extern "C" bool ivl_stmt_flow_control(ivl_statement_t net)
{
      return net->u_.disable_.flow_control;
}

extern "C" unsigned ivl_stmt_case_count(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    return net->u_.case_.ncase;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_stmt_case_cond(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    return net->u_.case_.cond;

	  default:
	    assert(0);
      }

      return 0;
}

extern "C" ivl_expr_t ivl_stmt_case_expr(ivl_statement_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    assert(idx < net->u_.case_.ncase);
	    return net->u_.case_.case_ex[idx];

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_case_quality_t ivl_stmt_case_quality(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    return static_cast<ivl_case_quality_t>(net->u_.case_.quality);

	  default:
	    assert(0);
	    return IVL_CASE_QUALITY_BASIC;
      }
}

extern "C" unsigned ivl_stmt_case_is_quality_if(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    return net->u_.case_.quality_if;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_statement_t ivl_stmt_case_stmt(ivl_statement_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    assert(idx < net->u_.case_.ncase);
	    return net->u_.case_.case_st + idx;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_case_group(ivl_statement_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    assert(idx < net->u_.case_.ncase);
	    return net->u_.case_.case_group[idx];

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_stmt_cond_expr(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ASSIGN_NB:
	    return net->u_.assign_.aux_? net->u_.assign_.aux_->count : 0;

	  case IVL_ST_CONDIT:
	    return net->u_.condit_.cond_;

	  case IVL_ST_CASE:
	  case IVL_ST_CASER:
	  case IVL_ST_CASEX:
	  case IVL_ST_CASEZ:
	    return net->u_.case_.cond;

	  case IVL_ST_DO_WHILE:
	  case IVL_ST_REPEAT:
	  case IVL_ST_WHILE:
	    return net->u_.while_.cond_;

	  case IVL_ST_FORLOOP:
	    return net->u_.forloop_.condition;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_is_clocking_drive(ivl_statement_t net)
{
      assert(net);
      return net->type_ == IVL_ST_ASSIGN_NB
	    && net->u_.assign_.aux_
	    && net->u_.assign_.aux_->clocking_drive;
}

extern "C" ivl_statement_t ivl_stmt_cond_false(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_CONDIT);
      if (net->u_.condit_.stmt_[1].type_ == IVL_ST_NONE)
	    return 0;
      else
	    return net->u_.condit_.stmt_ + 1;
}

extern "C" ivl_statement_t ivl_stmt_cond_true(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_CONDIT);
      if (net->u_.condit_.stmt_[0].type_ == IVL_ST_NONE)
	    return 0;
      else
	    return net->u_.condit_.stmt_ + 0;
}

extern "C" unsigned ivl_stmt_is_immediate_assertion(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_CONDIT);
      return net->u_.condit_.immediate_assertion;
}

extern "C" ivl_if_kind_t ivl_stmt_if_kind(ivl_statement_t net)
{
      assert(net && net->type_ == IVL_ST_CONDIT);
      return net->u_.condit_.source_if_kind;
}

extern "C" ivl_expr_t ivl_stmt_if_source_expr(ivl_statement_t net)
{
      assert(net && net->type_ == IVL_ST_CONDIT);
      return net->u_.condit_.source_expr;
}

extern "C" unsigned ivl_stmt_if_is_folded(ivl_statement_t net)
{
      assert(net && net->type_ == IVL_ST_CONDIT);
      return net->u_.condit_.folded;
}

extern "C" ivl_expr_t ivl_stmt_delay_expr(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ASSIGN:
	  case IVL_ST_ASSIGN_NB:
	    return net->u_.assign_.aux_? net->u_.assign_.aux_->delay : 0;

	  case IVL_ST_DELAYX:
	    return net->u_.delayx_.expr;

	  case IVL_ST_NB_TRIGGER:
	    return net->u_.wait_.delay;

	  case IVL_ST_NB_TRIGGER_OBJ:
	    return net->u_.evobj_.delay;

	  case IVL_ST_NB_TRIGGER_ARR:
	    return net->u_.evarr_.delay;

	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_stmt_evobj_expr(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_TRIGGER_OBJ:
	  case IVL_ST_NB_TRIGGER_OBJ:
	  case IVL_ST_WAIT_OBJ:
	    return net->u_.evobj_.obj;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_evobj_slot(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_TRIGGER_OBJ:
	  case IVL_ST_NB_TRIGGER_OBJ:
	  case IVL_ST_WAIT_OBJ:
	    return net->u_.evobj_.ev_slot;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" int ivl_stmt_evobj_is_handle(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_TRIGGER_OBJ:
	  case IVL_ST_NB_TRIGGER_OBJ:
	  case IVL_ST_WAIT_OBJ:
	    return net->u_.evobj_.event_handle;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" ivl_expr_t ivl_stmt_evarr_index(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_TRIGGER_ARR:
	  case IVL_ST_NB_TRIGGER_ARR:
	  case IVL_ST_WAIT_ARR:
	    return net->u_.evarr_.index;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_evarr_base(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_TRIGGER_ARR:
	  case IVL_ST_NB_TRIGGER_ARR:
	  case IVL_ST_WAIT_ARR:
	    return net->u_.evarr_.base_slot;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_evarr_count(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_TRIGGER_ARR:
	  case IVL_ST_NB_TRIGGER_ARR:
	  case IVL_ST_WAIT_ARR:
	    return net->u_.evarr_.count;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" uint64_t ivl_stmt_delay_val(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_DELAY);
      return net->u_.delay_.value;
}

extern "C" ivl_statement_t ivl_stmt_init_stmt(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_FORLOOP:
	    return net->u_.forloop_.init_stmt;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_needs_t0_trigger(ivl_statement_t net)
{
      assert(net);
      if (net->type_ == IVL_ST_WAIT) {
	    return net->u_.wait_.needs_t0_trigger;
      } else {
	    return 0;
      }
}

extern "C" unsigned ivl_stmt_nevent(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ASSIGN_NB:
	    return net->u_.assign_.aux_? net->u_.assign_.aux_->nevent : 0;

	  case IVL_ST_NB_TRIGGER:
	    return 1;

	  case IVL_ST_TRIGGER:
	    return 1;

	  case IVL_ST_WAIT:
	  case IVL_ST_WAIT_ORDER:
	    return net->u_.wait_.nevent;

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_event_t ivl_stmt_events(ivl_statement_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ASSIGN_NB:
	    assert(net->u_.assign_.aux_);
	    assert(idx < net->u_.assign_.aux_->nevent);
	    if (net->u_.assign_.aux_->nevent == 1)
		  return net->u_.assign_.aux_->event;
	    else
		  return net->u_.assign_.aux_->events[idx];

	  case IVL_ST_NB_TRIGGER:
	    assert(idx == 0);
	    return net->u_.wait_.event;

	  case IVL_ST_TRIGGER:
	    assert(idx == 0);
	    return net->u_.wait_.event;

	  case IVL_ST_WAIT:
	  case IVL_ST_WAIT_ORDER:
	    assert(idx < net->u_.wait_.nevent);
	    if (net->u_.wait_.nevent == 1)
		  return net->u_.wait_.event;
	    else
		  return net->u_.wait_.events[idx];

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_expr_t ivl_stmt_lexp(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_CONTRIB:
	    return net->u_.contrib_.lval;
	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_lval_t ivl_stmt_lval(ivl_statement_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    assert(idx < net->u_.stask_.ref_lval_count_);
	    return net->u_.stask_.ref_lval_ + idx;

	  case IVL_ST_ASSIGN:
	  case IVL_ST_ASSIGN_NB:
	  case IVL_ST_CASSIGN:
	  case IVL_ST_DEASSIGN:
	  case IVL_ST_FORCE:
	  case IVL_ST_RELEASE:
	    assert(idx < net->u_.assign_.lvals_);
	    return net->u_.assign_.lval_ + idx;

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" unsigned ivl_stmt_lvals(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    return net->u_.stask_.ref_lval_count_;

	  case IVL_ST_ASSIGN:
	  case IVL_ST_ASSIGN_NB:
	  case IVL_ST_CASSIGN:
	  case IVL_ST_DEASSIGN:
	  case IVL_ST_FORCE:
	  case IVL_ST_RELEASE:
	    return net->u_.assign_.lvals_;

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_force_lhs_t ivl_stmt_force_lhs(ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_FORCE && net->type_ != IVL_ST_RELEASE)
	    return 0;
      return net->u_.assign_.force_lhs_;
}

extern "C" ivl_lval_t ivl_force_lhs_lval(ivl_force_lhs_t net)
{
      assert(net);
      return net->lval;
}

extern "C" unsigned ivl_force_lhs_children(ivl_force_lhs_t net)
{
      assert(net);
      return net->nchildren;
}

extern "C" ivl_force_lhs_t ivl_force_lhs_child(ivl_force_lhs_t net,
					      unsigned idx)
{
      assert(net);
      assert(idx < net->nchildren);
      return net->children[idx];
}

extern "C" unsigned ivl_stmt_lwidth(ivl_statement_t net)
{
      assert(net);
      assert((net->type_ == IVL_ST_ASSIGN)
	     || (net->type_ == IVL_ST_ASSIGN_NB)
	     || (net->type_ == IVL_ST_CASSIGN)
	     || (net->type_ == IVL_ST_DEASSIGN)
	     || (net->type_ == IVL_ST_FORCE)
	     || (net->type_ == IVL_ST_RELEASE));

      unsigned sum = 0;

      unsigned nlvals;
      struct ivl_lval_s*lvals;
      nlvals = net->u_.assign_.lvals_;
      lvals  = net->u_.assign_.lval_;

      for (unsigned idx = 0 ;  idx < nlvals ;  idx += 1) {
	    ivl_lval_t cur = lvals + idx;
	    switch(cur->type_) {
		case IVL_LVAL_REG:
		case IVL_LVAL_ARR:
		case IVL_LVAL_LVAL:
		  sum += ivl_lval_width(cur);
		  break;
		default:
		  assert(0);
	    }
      }

      return sum;
}

extern "C" const char* ivl_stmt_name(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    return net->u_.stask_.name_;
	  default:
	    assert(0);
      }

      return 0;
}

extern "C" const char* ivl_stmt_display_roles(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    return net->u_.stask_.display_roles_;
	  default:
	    assert(0);
      }

      return 0;
}

extern "C" char ivl_stmt_opcode(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ASSIGN:
	    return net->u_.assign_.oper;
	  case IVL_ST_ASSIGN_NB:
	    return 0;
	  default:
	    assert(0);
      }
      return 0;
}

extern "C" int ivl_stmt_is_assoc_rmw(ivl_statement_t net)
{
      assert(net);
      return net->type_ == IVL_ST_ASSIGN && net->u_.assign_.assoc_rmw;
}

extern "C" ivl_expr_t ivl_stmt_parm(ivl_statement_t net, unsigned idx)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    assert(idx < net->u_.stask_.nparm_);
	    return net->u_.stask_.parms_[idx];

	  default:
	    assert(0);
      }
      return 0;
}

extern "C" unsigned ivl_stmt_parm_count(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    return net->u_.stask_.nparm_;
	  default:
	    assert(0);
      }
      return 0;
}

extern "C" ivl_lval_t ivl_stmt_ref_lval(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_STASK);
      assert(net->u_.stask_.ref_lval_count_ <= 1);
      return net->u_.stask_.ref_lval_;
}

extern "C" unsigned ivl_stmt_ref_lval_arg(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_STASK);
      return net->u_.stask_.ref_lval_arg_;
}

extern "C" ivl_event_t ivl_stmt_pla_probe(ivl_statement_t net, unsigned arg)
{
      assert(net && net->type_ == IVL_ST_STASK && arg < 2);
      return net->u_.stask_.pla_probe_[arg];
}

extern "C" ivl_scope_t ivl_stmt_vif_method(ivl_statement_t net,
					      unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_STASK);
      assert(idx < net->u_.stask_.vif_methods_);
      return net->u_.stask_.vif_method_[idx];
}

extern "C" unsigned ivl_stmt_vif_methods(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_STASK);
      return net->u_.stask_.vif_methods_;
}

extern "C" ivl_expr_t ivl_stmt_rval(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_ASSIGN:
	  case IVL_ST_ASSIGN_NB:
	  case IVL_ST_CASSIGN:
	  case IVL_ST_FORCE:
	    return net->u_.assign_.rval_;
	  case IVL_ST_CONTRIB:
	    return net->u_.contrib_.rval;
	  default:
	    assert(0);
      }

      return 0;
}

extern "C" ivl_expr_t ivl_stmt_force_link_rval(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_FORCE);
      return net->u_.assign_.force_link_rval_
	   ? net->u_.assign_.force_link_rval_
	   : net->u_.assign_.rval_;
}

extern "C" ivl_expr_t ivl_stmt_force_vpi_rhs(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_FORCE);
      return net->u_.assign_.force_vpi_rhs_;
}

extern "C" ivl_expr_t ivl_stmt_cassign_link_rval(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_CASSIGN);
      return net->u_.assign_.force_link_rval_
	   ? net->u_.assign_.force_link_rval_
	   : net->u_.assign_.rval_;
}

extern "C" ivl_signal_t ivl_stmt_proc_cont_previous(ivl_statement_t net)
{
      assert(net->type_ == IVL_ST_ASSIGN || net->type_ == IVL_ST_CASSIGN
	  || net->type_ == IVL_ST_FORCE);
      return net->u_.assign_.proc_cont_previous_;
}

extern "C" ivl_sfunc_as_task_t ivl_stmt_sfunc_as_task(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_STASK:
	    return net->u_.stask_.sfunc_as_task_;
	  default:
	    assert(0);
      }

      return IVL_SFUNC_AS_TASK_ERROR;
}

extern "C" ivl_statement_t ivl_stmt_step_stmt(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_FORLOOP:
	    return net->u_.forloop_.step;
	  default:
	    assert(0);
	    return 0;
      }
}

extern "C" int ivl_stmt_source_wait(ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_WAIT) return 0;
      return net->u_.wait_.source_wait ? 1 : 0;
}

extern "C" int ivl_stmt_source_event_control(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_WAIT:
	    return net->u_.wait_.source_event_control ? 1 : 0;
	  case IVL_ST_WAIT_OBJ:
	    return net->u_.evobj_.source_event_control ? 1 : 0;
	  case IVL_ST_WAIT_ARR:
	    return net->u_.evarr_.source_event_control ? 1 : 0;
	  case IVL_ST_BLOCK:
	    return net->u_.block_.source_event_control ? 1 : 0;
	  default:
	    return 0;
      }
}

extern "C" int ivl_stmt_source_delay(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_DELAY:
	    return net->u_.delay_.source_delay ? 1 : 0;
	  case IVL_ST_DELAYX:
	    return net->u_.delayx_.source_delay ? 1 : 0;
	  default:
	    return 0;
      }
}

extern "C" int ivl_stmt_source_for(ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_FORLOOP) return 0;
      return net->u_.forloop_.source_for ? 1 : 0;
}

extern "C" ivl_scope_t ivl_stmt_for_scope(ivl_statement_t net)
{
      assert(net);
      if (net->type_ != IVL_ST_FORLOOP) return 0;
      return net->u_.forloop_.for_scope;
}

extern "C" unsigned ivl_stmt_vpi_begin_wrappers(ivl_statement_t net)
{
      assert(net);
      return net->vpi_source_begin_wrappers_;
}

extern "C" int ivl_stmt_vpi_source_assign(ivl_statement_t net)
{
      assert(net);
      return net->vpi_source_assign_ ? 1 : 0;
}

extern "C" unsigned ivl_stmt_vpi_source_lvals(ivl_statement_t net)
{
      assert(net);
      return net->vpi_source_assign_ ? net->vpi_source_lvals_ : 0;
}

extern "C" ivl_lval_t ivl_stmt_vpi_source_lval(ivl_statement_t net,
						 unsigned idx)
{
      assert(net && net->vpi_source_assign_);
      assert(idx < net->vpi_source_lvals_);
      return net->vpi_source_lval_ + idx;
}

extern "C" ivl_expr_t ivl_stmt_vpi_source_rval(ivl_statement_t net)
{
      assert(net && net->vpi_source_assign_);
      return net->vpi_source_rval_;
}

extern "C" ivl_expr_t ivl_stmt_vpi_lhs_expr(ivl_statement_t net)
{
      assert(net);
      return net->vpi_lhs_expr_;
}

extern "C" ivl_expr_t ivl_stmt_vpi_source_lhs_expr(ivl_statement_t net)
{
      assert(net);
      return net->vpi_source_assign_ ? net->vpi_source_lhs_expr_ : 0;
}

extern "C" ivl_expr_t ivl_stmt_vpi_source_repeat_count(ivl_statement_t net)
{
      assert(net);
      return net->vpi_source_assign_ ? net->vpi_source_repeat_count_ : 0;
}

extern "C" ivl_expr_t ivl_stmt_nb_repeat_control(ivl_statement_t net,
						 unsigned*repeat_file, unsigned*repeat_line,
						 unsigned*event_file, unsigned*event_line)
{
      assert(net);
      const auto*src = net->source_repeat_;
      if (!src && net->type_ == IVL_ST_ASSIGN_NB
	  && net->u_.assign_.aux_)
	    src = net->u_.assign_.aux_->source_repeat;
      if (!src) return nullptr;
      *repeat_file = ivl_file_table_index(src->repeat_file);
      *repeat_line = src->repeat_line;
      *event_file = ivl_file_table_index(src->event_file);
      *event_line = src->event_line;
      return src->count;
}

extern "C" ivl_expr_t ivl_stmt_vpi_source_wait_condition(ivl_statement_t net)
{
      assert(net);
      return net->type_ == IVL_ST_BLOCK ? net->vpi_source_wait_condition_ : 0;
}

extern "C" ivl_statement_t ivl_stmt_sub_stmt(ivl_statement_t net)
{
      assert(net);
      switch (net->type_) {
	  case IVL_ST_DELAY:
	    return net->u_.delay_.stmt_;
	  case IVL_ST_DELAYX:
	    return net->u_.delayx_.stmt_;
	  case IVL_ST_FOREVER:
	    return net->u_.forever_.stmt_;
	  case IVL_ST_FORLOOP:
	    return net->u_.forloop_.stmt;
	  case IVL_ST_WAIT:
	  case IVL_ST_WAIT_ORDER:
	    return net->u_.wait_.stmt_;
	  case IVL_ST_WAIT_OBJ:
	    return net->u_.evobj_.stmt_;
	  case IVL_ST_WAIT_ARR:
	    return net->u_.evarr_.stmt_;
	  case IVL_ST_DO_WHILE:
	  case IVL_ST_REPEAT:
	  case IVL_ST_WHILE:
	    return net->u_.while_.stmt_;
	  default:
	    assert(0);
      }

      return 0;
}

extern "C" unsigned ivl_stmt_wait_order_item_count(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      return net->u_.wait_.order_count;
}

extern "C" int ivl_stmt_wait_order_item_is_expr(ivl_statement_t net,
					       unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      return net->u_.wait_.order_is_expr[idx];
}

extern "C" int ivl_stmt_wait_order_item_is_array(ivl_statement_t net,
						 unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      return net->u_.wait_.order_is_array[idx];
}

extern "C" int ivl_stmt_wait_order_item_is_class_obj(
      ivl_statement_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      return net->u_.wait_.order_is_class_obj[idx];
}

extern "C" ivl_event_t ivl_stmt_wait_order_item_event(ivl_statement_t net,
						    unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      assert(! net->u_.wait_.order_is_expr[idx]);
      return net->u_.wait_.order_events[idx];
}

extern "C" ivl_expr_t ivl_stmt_wait_order_item_expr(ivl_statement_t net,
						   unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      assert(net->u_.wait_.order_is_expr[idx]);
      return net->u_.wait_.order_exprs[idx];
}

extern "C" ivl_event_t ivl_stmt_wait_order_item_array_event(
      ivl_statement_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      assert(net->u_.wait_.order_is_array[idx]);
      return net->u_.wait_.order_array_events[idx];
}

extern "C" ivl_expr_t ivl_stmt_wait_order_item_array_index(
      ivl_statement_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      assert(net->u_.wait_.order_is_array[idx]);
      return net->u_.wait_.order_array_indices[idx];
}

extern "C" ivl_expr_t ivl_stmt_wait_order_item_class_object(
      ivl_statement_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      assert(net->u_.wait_.order_is_class_obj[idx]);
      return net->u_.wait_.order_class_objects[idx];
}

extern "C" unsigned ivl_stmt_wait_order_item_class_slot(
      ivl_statement_t net, unsigned idx)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      assert(idx < net->u_.wait_.order_count);
      assert(net->u_.wait_.order_is_class_obj[idx]);
      return net->u_.wait_.order_class_slots[idx];
}

extern "C" ivl_statement_t ivl_stmt_wait_order_fail_stmt(ivl_statement_t net)
{
      assert(net);
      assert(net->type_ == IVL_ST_WAIT_ORDER);
      return net->u_.wait_.failure_stmt_;
}

extern "C" const char*ivl_switch_basename(ivl_switch_t net)
{
      assert(net);
      return net->name;
}

extern "C" ivl_scope_t ivl_switch_scope(ivl_switch_t net)
{
      assert(net);
      return net->scope;
}

extern "C" ivl_switch_type_t ivl_switch_type(ivl_switch_t net)
{
      assert(net);
      return net->type;
}

extern "C" int ivl_switch_is_primitive(ivl_switch_t net)
{
      assert(net);
      return net->is_primitive;
}

extern "C" ivl_nexus_t ivl_switch_a(ivl_switch_t net)
{
      assert(net);
      return net->pins[0];
}

extern "C" ivl_nexus_t ivl_switch_b(ivl_switch_t net)
{
      assert(net);
      return net->pins[1];
}

extern "C" ivl_nexus_t ivl_switch_enable(ivl_switch_t net)
{
      assert(net);
      return net->pins[2];
}

extern "C" unsigned ivl_switch_width(ivl_switch_t net)
{
      assert(net);
      return net->width;
}

extern "C" unsigned ivl_switch_part(ivl_switch_t net)
{
      assert(net);
      return net->part;
}

extern "C" unsigned ivl_switch_offset(ivl_switch_t net)
{
      assert(net);
      return net->offset;
}

extern "C" int ivl_switch_port_index(ivl_switch_t net)
{
      assert(net);
      return net->port_info_index;
}

extern "C" int ivl_switch_port_component(ivl_switch_t net)
{
      assert(net);
      return net->port_component_index;
}

extern "C" ivl_expr_t ivl_switch_delay(ivl_switch_t net, unsigned transition)
{
      assert(net);
      assert(transition < 3);
      return net->delay[transition];
}

extern "C" const char* ivl_switch_file(ivl_switch_t net)
{
      assert(net);
      return net->file;
}

extern "C" ivl_island_t ivl_switch_island(ivl_switch_t net)
{
      assert(net);
      return net->island;
}

extern "C" unsigned ivl_switch_lineno(ivl_switch_t net)
{
      assert(net);
      return net->lineno;
}

extern "C" ivl_variable_type_t ivl_type_base(ivl_type_t net)
{
      if (net == 0) return IVL_VT_NO_TYPE;
      else return net->base_type();
}

extern "C" ivl_type_t ivl_type_element(ivl_type_t net)
{
      if (const netarray_t*da = dynamic_cast<const netarray_t*> (net))
	    return da->element_type();

      // Some compile-progress fallback paths can query element type on
      // non-array types. Return null instead of aborting the compiler.
      return 0;
}

extern "C" ivl_type_t ivl_signal_declared_array_type(ivl_signal_t net)
{
      assert(net);
      assert(net->net_);
      return net->net_->declared_array_type();
}

extern "C" unsigned ivl_type_static_array_dimensions(ivl_type_t net)
{
      const netuarray_t*array = dynamic_cast<const netuarray_t*>(net);
      return array ? array->static_dimensions().size() : 0;
}

extern "C" int ivl_type_static_array_dim_msb(ivl_type_t net, unsigned dim)
{
      const netuarray_t*array = dynamic_cast<const netuarray_t*>(net);
      if (!array || dim >= array->static_dimensions().size()) return 0;
      return array->static_dimensions()[dim].get_msb();
}

extern "C" int ivl_type_static_array_dim_lsb(ivl_type_t net, unsigned dim)
{
      const netuarray_t*array = dynamic_cast<const netuarray_t*>(net);
      if (!array || dim >= array->static_dimensions().size()) return 0;
      return array->static_dimensions()[dim].get_lsb();
}

extern "C" ivl_type_t ivl_type_assoc_index(ivl_type_t net)
{
      const netqueue_t*queue_type = dynamic_cast<const netqueue_t*>(net);
      if (!queue_type || !queue_type->assoc_compat())
	    return 0;

      return queue_type->assoc_index_type();
}

extern "C" int ivl_type_assoc_wildcard(ivl_type_t net)
{
      const netqueue_t*queue_type = dynamic_cast<const netqueue_t*>(net);
      return queue_type && queue_type->assoc_compat()
	    && queue_type->assoc_wildcard();
}

extern "C" unsigned ivl_type_packed_width(ivl_type_t net)
{
      if (net == 0)
	    return 0;
      return net->packed_width();
}

extern "C" unsigned ivl_type_packed_dimensions(ivl_type_t net)
{
      assert(net);
      netranges_t slice = net->slice_dimensions();
      return slice.size();
}

extern "C" int ivl_type_is_packed_vector(ivl_type_t net)
{
      if (!net)
	    return 0;

	/* An enum has exactly the DPI representation of its base type. */
      const netenum_t*en = dynamic_cast<const netenum_t*>(net);
      if (en)
	    return ivl_type_is_packed_vector(en->base_type_obj());

	/* A typedef can add packed dimensions around another type. These
	   dimensions are represented by netparray_t, not netvector_t. */
      if (dynamic_cast<const netparray_t*>(net))
	    return 1;

      const netstruct_t*rec = dynamic_cast<const netstruct_t*>(net);
      if (rec)
	    return rec->packed() ? 1 : 0;

      const netvector_t*vec = dynamic_cast<const netvector_t*>(net);
      if (!vec || vec->packed_dims().empty())
	    return 0;

	/* The elaborated representation intentionally shares netvector_t
	   between explicit bit/logic vectors and the built-in atom types.
	   IEEE 1800 Annex H gives byte/shortint/int/longint scalar C ABIs,
	   while integer and time retain the canonical packed-vector ABI. */
      if (vec == &netvector_t::atom2s64
	  || vec == &netvector_t::atom2u64
	  || vec == &netvector_t::atom2s32
	  || vec == &netvector_t::atom2u32
	  || vec == &netvector_t::atom2s16
	  || vec == &netvector_t::atom2u16
	  || vec == &netvector_t::atom2s8
	  || vec == &netvector_t::atom2u8
	  || vec == &netvector_t::chandle_type)
	    return 0;

      return 1;
}

extern "C" ivl_enumtype_t ivl_type_enum(ivl_type_t net)
{
      return dynamic_cast<const netenum_t*>(net);
}

extern "C" int ivl_type_is_union(ivl_type_t net)
{
      const netstruct_t*record = dynamic_cast<const netstruct_t*>(net);
      return record && record->union_flag();
}

extern "C" int ivl_type_is_tagged_union(ivl_type_t net)
{
      const netstruct_t*record = dynamic_cast<const netstruct_t*>(net);
      return record && record->union_flag() && record->tagged_flag();
}

extern "C" int ivl_type_is_soft_union(ivl_type_t net)
{
      const netstruct_t*record = dynamic_cast<const netstruct_t*>(net);
      return record && record->union_flag() && record->soft_union_flag();
}

extern "C" int ivl_type_is_chandle(ivl_type_t net)
{
      return net == &netvector_t::chandle_type;
}

extern "C" int ivl_type_is_shortreal(ivl_type_t net)
{
      return net == &netreal_t::type_shortreal;
}

extern "C" int ivl_type_packed_lsb(ivl_type_t net, unsigned dim)
{
      assert(net);
      netranges_t slice = net->slice_dimensions();
      assert(dim < slice.size());
      return slice[dim].get_lsb();
}

extern "C" int ivl_type_packed_msb(ivl_type_t net, unsigned dim)
{
      assert(net);
      netranges_t slice = net->slice_dimensions();
      assert(dim < slice.size());
      return slice[dim].get_msb();
}

extern "C" int ivl_type_is_packed_array(ivl_type_t net)
{
      return dynamic_cast<const netparray_t*>(net) ? 1 : 0;
}

extern "C" unsigned ivl_type_packed_array_dimensions(ivl_type_t net)
{
      const netparray_t*array = dynamic_cast<const netparray_t*>(net);
      return array ? array->static_dimensions().size() : 0;
}

extern "C" int ivl_type_packed_array_msb(ivl_type_t net, unsigned dim)
{
      const netparray_t*array = dynamic_cast<const netparray_t*>(net);
      if (!array || dim >= array->static_dimensions().size()) return 0;
      return array->static_dimensions()[dim].get_msb();
}

extern "C" int ivl_type_packed_array_lsb(ivl_type_t net, unsigned dim)
{
      const netparray_t*array = dynamic_cast<const netparray_t*>(net);
      if (!array || dim >= array->static_dimensions().size()) return 0;
      return array->static_dimensions()[dim].get_lsb();
}

extern "C" const char* ivl_type_name(ivl_type_t net)
{
      if (const netclass_t*class_type = dynamic_cast<const netclass_t*>(net))
	    return class_type->get_name();

      return 0;
}

extern "C" unsigned ivl_signal_typedef_aliases(ivl_signal_t net)
{
      assert(net);
      return net->net_
	    ? static_cast<unsigned>(net->net_->typedef_aliases().size()) : 0;
}

extern "C" const char* ivl_signal_typedef_alias(ivl_signal_t net, unsigned idx)
{
      assert(net);
      if (!net->net_ || idx >= net->net_->typedef_aliases().size()) return 0;
      return net->net_->typedef_aliases()[idx].str();
}

extern "C" const char* ivl_type_typedef_name(ivl_type_t net)
{
      const std::string*name = 0;
      if (const netstruct_t*st = dynamic_cast<const netstruct_t*>(net))
	    name = &st->typedef_type_name();
      else if (const netenum_t*en = dynamic_cast<const netenum_t*>(net))
	    name = &en->typedef_type_name();
      else if (const netparray_t*array = dynamic_cast<const netparray_t*>(net))
	    name = &array->typedef_type_name();
      else if (const netuarray_t*array = dynamic_cast<const netuarray_t*>(net))
	    name = &array->typedef_type_name();
      else if (const netdarray_t*array = dynamic_cast<const netdarray_t*>(net))
	    name = &array->typedef_type_name();
      else if (const netvector_t*vector = dynamic_cast<const netvector_t*>(net))
	    name = &vector->typedef_type_name();
      if (!name || name->empty()) return 0;
	/* The compiler keeps the scope-qualified spelling ($typename);
	   the typedef name itself is the last component. */
      size_t cut = name->find_last_of(".:");
      return name->c_str() + (cut == std::string::npos ? 0 : cut + 1);
}

extern "C" unsigned ivl_type_element_typedef_aliases(ivl_type_t net)
{
      if (const netuarray_t*array = dynamic_cast<const netuarray_t*>(net))
	    return static_cast<unsigned>(array->element_typedef_aliases().size());
      if (const netparray_t*array = dynamic_cast<const netparray_t*>(net))
	    return static_cast<unsigned>(array->element_typedef_aliases().size());
      return 0;
}

extern "C" const char* ivl_type_element_typedef_alias(ivl_type_t net,
                                                      unsigned idx)
{
      if (const netuarray_t*array = dynamic_cast<const netuarray_t*>(net)) {
	    if (idx >= array->element_typedef_aliases().size()) return 0;
	    return array->element_typedef_aliases()[idx].c_str();
      }
      if (const netparray_t*array = dynamic_cast<const netparray_t*>(net)) {
	    if (idx >= array->element_typedef_aliases().size()) return 0;
	    return array->element_typedef_aliases()[idx].c_str();
      }
      return 0;
}

extern "C" int ivl_type_static_array_declarator_root(ivl_type_t net)
{
      const netuarray_t*array = dynamic_cast<const netuarray_t*>(net);
      return array && array->is_declarator_outer();
}

static const std::vector<perm_string>*prop_typedef_aliases_(ivl_type_t net,
                                                             int idx)
{
      const netstruct_t*st = dynamic_cast<const netstruct_t*>(net);
      if (!st || idx < 0 || (size_t)idx >= st->members().size()) return 0;
      return &st->members()[idx].typedef_aliases;
}

extern "C" unsigned ivl_type_prop_typedef_aliases(ivl_type_t net, int idx)
{
      const std::vector<perm_string>*names = prop_typedef_aliases_(net, idx);
      return names ? static_cast<unsigned>(names->size()) : 0;
}

extern "C" const char* ivl_type_prop_typedef_alias(ivl_type_t net, int idx,
                                                   unsigned adx)
{
      const std::vector<perm_string>*names = prop_typedef_aliases_(net, idx);
      if (!names || adx >= names->size()) return 0;
      return (*names)[adx].str();
}

extern "C" ivl_type_t ivl_type_super(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type)
            return 0;

      return const_cast<netclass_t*>(class_type->get_super());
}

extern "C" unsigned ivl_type_interface_count(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? (unsigned)class_type->interface_types().size() : 0;
}

extern "C" ivl_type_t ivl_type_interface(ivl_type_t net, unsigned idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type || idx >= class_type->interface_types().size())
	    return 0;

      return const_cast<netclass_t*>(class_type->interface_types()[idx]);
}

extern "C" int ivl_type_is_interface(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type && class_type->is_interface() ? 1 : 0;
}

extern "C" int ivl_type_typedef_vpi_type(ivl_type_t net)
{
      if (ivl_type_is_chandle(net)) return vpiChandleTypespec;
      if (ivl_type_is_shortreal(net)) return vpiShortRealTypespec;
      if (const netclass_t*class_type = dynamic_cast<const netclass_t*>(net))
	    return class_type->is_interface()
		  ? vpiInterfaceTypespec : vpiClassTypespec;
      if (dynamic_cast<const netenum_t*>(net)) return vpiEnumTypespec;
      if (const netstruct_t*record = dynamic_cast<const netstruct_t*>(net))
	    return record->union_flag() ? vpiUnionTypespec : vpiStructTypespec;
      if (net == &netvector_t::atom2s64 || net == &netvector_t::atom2u64)
	    return vpiLongIntTypespec;
      if (net == &netvector_t::atom2s32 || net == &netvector_t::atom2u32)
	    return vpiIntTypespec;
      if (net == &netvector_t::atom2s16 || net == &netvector_t::atom2u16)
	    return vpiShortIntTypespec;
      if (net == &netvector_t::atom2s8 || net == &netvector_t::atom2u8)
	    return vpiByteTypespec;
      if (net == &netvector_t::time_signed || net == &netvector_t::time_unsigned)
	    return vpiTimeTypespec;
      if (const netvector_t*vector = dynamic_cast<const netvector_t*>(net)) {
	    if (vector->get_isint()) return vpiIntegerTypespec;
	    if (ivl_type_base(net) == IVL_VT_BOOL) return vpiBitTypespec;
	    if (ivl_type_base(net) == IVL_VT_LOGIC) return vpiLogicTypespec;
	    if (ivl_type_base(net) == IVL_VT_REAL) return vpiRealTypespec;
      }
      if (ivl_type_base(net) == IVL_VT_REAL) return vpiRealTypespec;
      if (ivl_type_base(net) == IVL_VT_STRING) return vpiStringTypespec;
      if (ivl_type_is_chandle(net)) return vpiChandleTypespec;
      return vpiArrayTypespec;
}

extern "C" int ivl_type_vpi_variable(ivl_type_t net, unsigned*packed_ranges,
				      int*shape)
{
      *packed_ranges = 0;
      *shape = 0;
      if (ivl_type_is_chandle(net)) return vpiChandleVar;
      if (ivl_type_is_shortreal(net)) return vpiShortRealVar;

      if (const auto*array = dynamic_cast<const netparray_t*>(net)) {
	    ivl_type_t element = array->element_type();
	    while (const auto*nested = dynamic_cast<const netparray_t*>(element))
		  element = nested->element_type();
	    *packed_ranges = ivl_type_packed_dimensions(net);
	    *shape = 2;
	    if (dynamic_cast<const netenum_t*>(element)
		|| dynamic_cast<const netstruct_t*>(element)) {
		  *packed_ranges -= ivl_type_packed_dimensions(element);
		  return vpiPackedArrayVar;
	    }
	    return net->base_type() == IVL_VT_BOOL ? vpiBitVar : vpiLogicVar;
      }

      int kind = ivl_type_typedef_vpi_type(net);
      switch (kind) {
	  case vpiClassTypespec:     return vpiClassVar;
	  case vpiInterfaceTypespec: return vpiVirtualInterfaceVar;
	  case vpiStringTypespec:    return vpiStringVar;
	  case vpiRealTypespec:      return vpiRealVar;
	  case vpiStructTypespec:
	  case vpiUnionTypespec:
	    *shape = net->packed() ? 2 : 0;
	    return kind == vpiStructTypespec ? vpiStructVar : vpiUnionVar;
	  case vpiEnumTypespec:
	    ivl_type_vpi_variable(static_cast<const netenum_t*>(net)->base_type_obj(),
				  packed_ranges, shape);
	    *packed_ranges = 0;
	    return vpiEnumVar;
	  case vpiBitTypespec:
	  case vpiLogicTypespec:
	    *packed_ranges = ivl_type_packed_dimensions(net);
	    *shape = *packed_ranges ? 2 : 1;
	    return kind == vpiBitTypespec ? vpiBitVar : vpiLogicVar;
	  case vpiIntTypespec:      *shape = 2; return vpiIntVar;
	  case vpiLongIntTypespec:  *shape = 2; return vpiLongIntVar;
	  case vpiShortIntTypespec: *shape = 2; return vpiShortIntVar;
	  case vpiByteTypespec:     *shape = 2; return vpiByteVar;
	  case vpiIntegerTypespec:  *shape = 2; return vpiIntegerVar;
	  case vpiTimeTypespec:     *shape = 2; return vpiTimeVar;
	  default:                 return vpiUndefined;
      }
}

extern "C" const char* ivl_type_interface_modport(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type || !class_type->is_interface()
	  || class_type->interface_modport().nil())
	    return 0;
      return class_type->interface_modport().str();
}

extern "C" const char* ivl_type_interface_defname(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type || !class_type->is_interface()
	  || !class_type->interface_definition())
	    return 0;
      return class_type->interface_definition()->mod_name().str();
}

extern "C" const char* ivl_type_method_prefix(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type)
	    return 0;

      const NetScope*class_scope = class_type->class_scope();
      if (!class_scope)
	    return 0;

      std::ostringstream tmp;
      tmp << scope_path(class_scope);
      return api_strings.add(tmp.str().c_str());
}

extern "C" int ivl_type_queue_assoc_compat(ivl_type_t net)
{
      const netqueue_t*queue_type = dynamic_cast<const netqueue_t*>(net);
      if (!queue_type)
	    return 0;

      return queue_type->assoc_compat() ? 1 : 0;
}

extern "C" uint64_t ivl_type_queue_max_size(ivl_type_t net)
{
      const netqueue_t*queue_type = dynamic_cast<const netqueue_t*>(net);
      if (!queue_type || queue_type->max_idx() < 0)
	    return 0;

      return (uint64_t)queue_type->max_idx() + 1;
}

extern "C" int ivl_type_properties(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
            return class_type->get_properties();

      const netstruct_t*struct_type = dynamic_cast<const netstruct_t*>(net);
      if (struct_type)
            return struct_type->members().size();

      return 0;
}

extern "C" const char* ivl_type_prop_name(ivl_type_t net, int idx)
{
      if (idx < 0) return 0;
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
            return class_type->get_prop_name(idx);

      const netstruct_t*struct_type = dynamic_cast<const netstruct_t*>(net);
      if (struct_type) {
            if ((size_t)idx >= struct_type->members().size())
                  return 0;
            return struct_type->members()[idx].name.str();
      }

      return 0;
}

extern "C" ivl_type_t ivl_type_prop_type(ivl_type_t net, int idx)
{
      if (idx < 0) return 0;
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
            return class_type->get_prop_type(idx);

      const netstruct_t*struct_type = dynamic_cast<const netstruct_t*>(net);
      if (struct_type) {
            if ((size_t)idx >= struct_type->members().size())
                  return 0;
            return struct_type->members()[idx].net_type;
      }

      return 0;
}

extern "C" ivl_signal_t ivl_type_prop_signal(ivl_type_t net, int idx)
{
      if (idx < 0) return 0;
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type || (size_t)idx >= class_type->get_properties())
	    return 0;

      return class_type->get_prop_static_target((size_t)idx);
}

extern "C" int ivl_type_prop_qual(ivl_type_t net, int idx)
{
      if (idx < 0) return 0;
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
            return class_type->get_prop_qual(idx).mask();
      const netstruct_t*struct_type = dynamic_cast<const netstruct_t*>(net);
      if (struct_type && (size_t)idx < struct_type->members().size())
	    return struct_type->members()[(size_t)idx].qualifier.mask();
      return 0;
}

extern "C" ivl_expr_t ivl_type_prop_default_expr(ivl_type_t net, int idx)
{
      if (idx < 0) return 0;
      const netstruct_t*struct_type = dynamic_cast<const netstruct_t*>(net);
      if (!struct_type || (size_t)idx >= struct_type->members().size())
	    return 0;
      const NetExpr*expr = struct_type->members()[(size_t)idx].default_expr;
      if (!expr) return 0;

      ivl_expr_t saved = dll_target_obj.expr_;
      dll_target_obj.expr_ = 0;
      expr->expr_scan(&dll_target_obj);
      ivl_expr_t result = dll_target_obj.expr_;
      dll_target_obj.expr_ = saved;
      return result;
}

extern "C" int ivl_type_constraints(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
	    return (int)class_type->constraint_ir_count();
      return 0;
}

extern "C" const char* ivl_type_constraint_name(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->constraint_ir_name((size_t)idx).c_str();
      return "";
}

extern "C" const char* ivl_type_constraint_ir(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->constraint_ir_str((size_t)idx).c_str();
      return "";
}

extern "C" int ivl_type_constraint_static(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type && idx >= 0
	    ? class_type->constraint_ir_is_static((size_t)idx) : 0;
}

extern "C" int ivl_type_constraint_state_calls(ivl_type_t net)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type ? (int)type->constraint_state_call_count() : 0;
}

extern "C" int ivl_type_constraint_state_call_constraint(ivl_type_t net, int idx)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type && idx >= 0
	    ? (int)type->constraint_state_call((size_t)idx).constraint_index : -1;
}

extern "C" const char* ivl_type_constraint_state_call_scope_name(ivl_type_t net, int idx)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type && idx >= 0
	    ? type->constraint_state_call((size_t)idx).method_scope_name.c_str() : "";
}

extern "C" int ivl_type_constraint_state_call_virtual(ivl_type_t net, int idx)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type && idx >= 0 && type->constraint_state_call((size_t)idx).is_virtual;
}

extern "C" unsigned ivl_type_constraint_state_call_width(ivl_type_t net, int idx)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type && idx >= 0 ? type->constraint_state_call((size_t)idx).width : 0;
}

extern "C" int ivl_type_constraint_state_call_signed(ivl_type_t net, int idx)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type && idx >= 0 && type->constraint_state_call((size_t)idx).is_signed;
}

extern "C" unsigned ivl_type_constraint_state_call_deps(ivl_type_t net, int idx)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type->constraint_state_call(idx).argument_dependencies.size();
}

extern "C" unsigned ivl_type_constraint_state_call_dep(ivl_type_t net, int idx,
      unsigned dep)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type->constraint_state_call(idx).argument_dependencies.at(dep).property;
}

extern "C" unsigned ivl_type_constraint_state_call_dep_kind(ivl_type_t net, int idx,
      unsigned dep)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type->constraint_state_call(idx).argument_dependencies.at(dep).kind;
}

extern "C" unsigned ivl_type_constraint_state_call_dep_leaf(ivl_type_t net, int idx,
      unsigned dep)
{
      const netclass_t*type = dynamic_cast<const netclass_t*>(net);
      return type->constraint_state_call(idx).argument_dependencies.at(dep).leaf;
}

extern "C" int ivl_type_covgrp_bins(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && class_type->is_covergroup())
	    return (int)class_type->covgrp_bin_count();
      return 0;
}

extern "C" int ivl_type_covgrp_ncoverpoints(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && class_type->is_covergroup())
	    return (int)class_type->covgrp_ncoverpoints();
      return 0;
}

extern "C" int ivl_type_covgrp_wide_ranges(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && class_type->is_covergroup())
	    return (int)class_type->covgrp_wide_range_count();
      return 0;
}

extern "C" unsigned ivl_type_covgrp_wide_range_width(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_wide_range_count())
	    return class_type->covgrp_wide_range((size_t)idx).width;
      return 0;
}

extern "C" uint64_t ivl_type_covgrp_wide_range_low(ivl_type_t net, int idx,
							  unsigned word)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_wide_range_count()) {
	    const netclass_t::covgrp_wide_range_t&range =
		  class_type->covgrp_wide_range((size_t)idx);
	    if (word < range.low.size()) return range.low[word];
      }
      return 0;
}

extern "C" uint64_t ivl_type_covgrp_wide_range_high(ivl_type_t net, int idx,
							   unsigned word)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_wide_range_count()) {
	    const netclass_t::covgrp_wide_range_t&range =
		  class_type->covgrp_wide_range((size_t)idx);
	    if (word < range.high.size()) return range.high[word];
      }
      return 0;
}

extern "C" unsigned ivl_type_covgrp_bin_cp(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).cp_idx;
      return 0;
}

extern "C" unsigned ivl_type_covgrp_bin_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).prop_idx;
      return 0;
}

extern "C" uint64_t ivl_type_covgrp_bin_lo(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).lo;
      return 0;
}

extern "C" uint64_t ivl_type_covgrp_bin_hi(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).hi;
      return 0;
}

extern "C" unsigned ivl_type_covgrp_bin_kind(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).kind;
      return 0;
}

extern "C" unsigned ivl_type_covgrp_bin_tuple(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).tuple;
      return 0;
}

extern "C" unsigned ivl_type_covgrp_bin_item(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	      if (class_type && idx >= 0
		  && (size_t)idx < class_type->covgrp_bin_count())
		    return class_type->covgrp_bin((size_t)idx).item_idx;
      return 0;
}

#define IVL_COV_BIN_UINT_API(NAME, FIELD) \
extern "C" unsigned NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && idx >= 0 && (size_t)idx < ct->covgrp_bin_count()) \
       ? ct->covgrp_bin((size_t)idx).FIELD : 0; }

#define IVL_COV_BIN_U64_API(NAME, FIELD) \
extern "C" uint64_t NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && idx >= 0 && (size_t)idx < ct->covgrp_bin_count()) \
       ? ct->covgrp_bin((size_t)idx).FIELD : 0; }

IVL_COV_BIN_UINT_API(ivl_type_covgrp_bin_trans_repeat, trans_repeat)
IVL_COV_BIN_U64_API(ivl_type_covgrp_bin_trans_min, trans_min)
IVL_COV_BIN_U64_API(ivl_type_covgrp_bin_trans_max, trans_max)
IVL_COV_BIN_UINT_API(ivl_type_covgrp_bin_trans_alt, trans_alt)
IVL_COV_BIN_UINT_API(ivl_type_covgrp_bin_trans_alt_count, trans_alt_count)
IVL_COV_BIN_UINT_API(ivl_type_covgrp_bin_trans_family, trans_family)
IVL_COV_BIN_U64_API(ivl_type_covgrp_bin_trans_base, trans_base)
IVL_COV_BIN_UINT_API(ivl_type_covgrp_bin_guard, guard_idx)

#undef IVL_COV_BIN_UINT_API
#undef IVL_COV_BIN_U64_API

extern "C" int ivl_type_covgrp_dyn_bins(ivl_type_t net)
{
      const netclass_t*ct = dynamic_cast<const netclass_t*>(net);
      return ct ? (int)ct->covgrp_dyn_bin_count() : 0;
}

#define IVL_DYN_BIN_UINT_API(NAME, FIELD) \
extern "C" unsigned NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && idx >= 0 && (size_t)idx < ct->covgrp_dyn_bin_count()) \
       ? ct->covgrp_dyn_bin((size_t)idx).FIELD : 0; }

IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_cp, cp_idx)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_item, item_idx)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_kind, kind)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_family, family)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_value_width, value_width)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_value_signed, value_signed)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_guard, guard_idx)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_trans_seq, trans_seq)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_trans_term, trans_term)
IVL_DYN_BIN_UINT_API(ivl_type_covgrp_dyn_bin_trans_repeat, trans_repeat)
#undef IVL_DYN_BIN_UINT_API

#define IVL_DYN_BIN_U64_API(NAME, FIELD) \
extern "C" uint64_t NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && idx >= 0 && (size_t)idx < ct->covgrp_dyn_bin_count()) \
       ? ct->covgrp_dyn_bin((size_t)idx).FIELD : 0; }
IVL_DYN_BIN_U64_API(ivl_type_covgrp_dyn_bin_trans_min, trans_min)
IVL_DYN_BIN_U64_API(ivl_type_covgrp_dyn_bin_trans_max, trans_max)
#undef IVL_DYN_BIN_U64_API

extern "C" uint64_t ivl_type_covgrp_dyn_bin_array_size(ivl_type_t net, int idx)
{
      const netclass_t*ct = dynamic_cast<const netclass_t*>(net);
	      return (ct && idx >= 0 && (size_t)idx < ct->covgrp_dyn_bin_count())
		   ? ct->covgrp_dyn_bin((size_t)idx).array_size : 0;
}

#define IVL_DYN_BIN_STR_API(NAME, FIELD) \
extern "C" const char* NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && idx >= 0 && (size_t)idx < ct->covgrp_dyn_bin_count()) \
       ? ct->covgrp_dyn_bin((size_t)idx).FIELD.c_str() : ""; }

IVL_DYN_BIN_STR_API(ivl_type_covgrp_dyn_bin_name, name)
IVL_DYN_BIN_STR_API(ivl_type_covgrp_dyn_bin_lo_ir, lo_ir)
IVL_DYN_BIN_STR_API(ivl_type_covgrp_dyn_bin_hi_ir, hi_ir)
#undef IVL_DYN_BIN_STR_API

extern "C" int ivl_type_covgrp_crosses(ivl_type_t net)
{
      const netclass_t*ct = dynamic_cast<const netclass_t*>(net);
      return ct && ct->is_covergroup() ? (int)ct->covgrp_cross_count() : 0;
}

#define IVL_CROSS_UINT_API(NAME, FIELD) \
extern "C" unsigned NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && ct->is_covergroup() && idx >= 0 \
          && (size_t)idx < ct->covgrp_cross_count()) \
       ? ct->covgrp_cross((size_t)idx).FIELD : 0; }

IVL_CROSS_UINT_API(ivl_type_covgrp_cross_family, family)
IVL_CROSS_UINT_API(ivl_type_covgrp_cross_item, item_idx)
IVL_CROSS_UINT_API(ivl_type_covgrp_cross_n_dims, n_dims)
IVL_CROSS_UINT_API(ivl_type_covgrp_cross_retain_auto, retain_auto)
#undef IVL_CROSS_UINT_API

extern "C" int ivl_type_covgrp_cross_terms(ivl_type_t net)
{
      const netclass_t*ct = dynamic_cast<const netclass_t*>(net);
      return ct && ct->is_covergroup() ? (int)ct->covgrp_cross_term_count() : 0;
}

#define IVL_CROSS_TERM_UINT_API(NAME, FIELD) \
extern "C" unsigned NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && ct->is_covergroup() && idx >= 0 \
          && (size_t)idx < ct->covgrp_cross_term_count()) \
       ? ct->covgrp_cross_term((size_t)idx).FIELD : 0; }

IVL_CROSS_TERM_UINT_API(ivl_type_covgrp_cross_term_family, family)
IVL_CROSS_TERM_UINT_API(ivl_type_covgrp_cross_term_dim, dim)
IVL_CROSS_TERM_UINT_API(ivl_type_covgrp_cross_term_index, term_idx)
IVL_CROSS_TERM_UINT_API(ivl_type_covgrp_cross_term_kind, kind)
IVL_CROSS_TERM_UINT_API(ivl_type_covgrp_cross_term_source_id, source_id)
IVL_CROSS_TERM_UINT_API(ivl_type_covgrp_cross_term_source_aux, source_aux)
#undef IVL_CROSS_TERM_UINT_API

extern "C" int ivl_type_covgrp_cross_bins(ivl_type_t net)
{
      const netclass_t*ct = dynamic_cast<const netclass_t*>(net);
      return ct && ct->is_covergroup() ? (int)ct->covgrp_cross_bin_count() : 0;
}

#define IVL_CROSS_BIN_UINT_API(NAME, FIELD) \
extern "C" unsigned NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && ct->is_covergroup() && idx >= 0 \
          && (size_t)idx < ct->covgrp_cross_bin_count()) \
       ? ct->covgrp_cross_bin((size_t)idx).FIELD : 0; }

IVL_CROSS_BIN_UINT_API(ivl_type_covgrp_cross_bin_family, family)
IVL_CROSS_BIN_UINT_API(ivl_type_covgrp_cross_bin_kind, kind)
IVL_CROSS_BIN_UINT_API(ivl_type_covgrp_cross_bin_target, target)
IVL_CROSS_BIN_UINT_API(ivl_type_covgrp_cross_bin_guard, guard_idx)
#undef IVL_CROSS_BIN_UINT_API

#define IVL_CROSS_BIN_STR_API(NAME, FIELD) \
extern "C" const char* NAME(ivl_type_t net, int idx) \
{ const netclass_t*ct = dynamic_cast<const netclass_t*>(net); \
  return (ct && ct->is_covergroup() && idx >= 0 \
          && (size_t)idx < ct->covgrp_cross_bin_count()) \
       ? ct->covgrp_cross_bin((size_t)idx).FIELD.c_str() : ""; }

IVL_CROSS_BIN_STR_API(ivl_type_covgrp_cross_bin_name, name)
IVL_CROSS_BIN_STR_API(ivl_type_covgrp_cross_bin_select_ir, select_ir)
#undef IVL_CROSS_BIN_STR_API

extern "C" int ivl_type_covgrp_items(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
	    return (int)class_type->covgrp_item_count();
      return 0;
}

extern "C" unsigned ivl_type_covgrp_item_at_least(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->covgrp_item((size_t)idx).at_least;
      return 1;
}

extern "C" unsigned ivl_type_covgrp_merge_instances(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().merge_instances : 0;
}

extern "C" unsigned ivl_type_covgrp_type_weight(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().type_weight : 1;
}

extern "C" unsigned ivl_type_covgrp_weight(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().weight : 1;
}

extern "C" unsigned ivl_type_covgrp_get_inst_coverage(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().get_inst_coverage : 0;
}

extern "C" unsigned ivl_type_covgrp_per_instance(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().per_instance : 0;
}

extern "C" int ivl_type_covgrp_weight_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().weight_prop : -1;
}

extern "C" int ivl_type_covgrp_get_inst_coverage_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().get_inst_coverage_prop : -1;
}

extern "C" int ivl_type_covgrp_per_instance_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().per_instance_prop : -1;
}

extern "C" unsigned ivl_type_covgrp_goal(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().goal : 100;
}

extern "C" int ivl_type_covgrp_goal_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().goal_prop : -1;
}

extern "C" const char* ivl_type_covgrp_comment(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (!class_type) return "";
	  return class_type->covgrp_options().comment.c_str();
}

extern "C" const char* ivl_type_covgrp_name(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().name.c_str() : "";
}

extern "C" const char* ivl_type_covgrp_type_comment(ivl_type_t net)
{
	  const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	  return class_type ? class_type->covgrp_options().type_comment.c_str() : "";
}

extern "C" int ivl_type_covgrp_comment_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().comment_prop : -1;
}

extern "C" int ivl_type_covgrp_name_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type ? class_type->covgrp_options().name_prop : -1;
}

extern "C" unsigned ivl_type_covgrp_item_weight(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->covgrp_item((size_t)idx).weight;
      return 1;
}

extern "C" unsigned ivl_type_covgrp_item_type_weight(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0 && (size_t)idx < class_type->covgrp_item_count())
            return class_type->covgrp_item((size_t)idx).type_weight;
      return 1;
}

extern "C" int ivl_type_covgrp_item_type_weight_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      return class_type && idx >= 0
	    ? class_type->covgrp_item_type_weight_prop((size_t)idx) : -1;
}

extern "C" const char* ivl_type_covgrp_item_weight_ir(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).weight_ir.c_str();
      return "";
}

extern "C" unsigned ivl_type_covgrp_item_goal(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).goal;
      return 100;
}

extern "C" unsigned ivl_type_covgrp_item_cross_num_print_missing(
	ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).cross_num_print_missing;
      return 0;
}

extern "C" int ivl_type_covgrp_item_goal_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).goal_prop;
      return -1;
}

extern "C" const char* ivl_type_covgrp_item_comment(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).comment.c_str();
      return "";
}

extern "C" const char* ivl_type_covgrp_item_type_comment(ivl_type_t net, int idx)
{
	  const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
	  if (class_type && idx >= 0
	      && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).type_comment.c_str();
	  return "";
}

extern "C" int ivl_type_covgrp_item_comment_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).comment_prop;
      return -1;
}

extern "C" int ivl_type_covgrp_item_at_least_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).at_least_prop;
      return -1;
}

extern "C" const char* ivl_type_covgrp_item_at_least_ir(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).at_least_ir.c_str();
      return "";
}

extern "C" int ivl_type_covgrp_item_weight_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).weight_prop;
      return -1;
}

extern "C" int ivl_type_covgrp_item_auto_bin_max_prop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).auto_bin_max_prop;
      return -1;
}

extern "C" const char* ivl_type_covgrp_item_auto_bin_max_ir(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item((size_t)idx).auto_bin_max_ir.c_str();
      return "";
}

extern "C" int ivl_type_covgrp_item_is_cross(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->covgrp_item((size_t)idx).is_cross ? 1 : 0;
      return 0;
}

/* M12-7: coverpoint/cross label of a coverage item (may be nil). */
extern "C" const char* ivl_type_covgrp_item_name(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count()) {
	    perm_string nm = class_type->covgrp_item((size_t)idx).name;
	    return nm.nil() ? "" : nm.str();
      }
      return "";
}

extern "C" int ivl_type_covgrp_item_guardsrc(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item_guardsrc((size_t)idx);
      return -1;
}

extern "C" int ivl_type_covgrp_item_has_guard(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0
	  && (size_t)idx < class_type->covgrp_item_count())
	    return class_type->covgrp_item_guard((size_t)idx) ? 1 : 0;
      return 0;
}

/* M11-3: event-driven sampling metadata for class-embedded
 * covergroups. */
extern "C" int ivl_type_covgrp_parent_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
	    return class_type->covgrp_parent_prop();
      return -1;
}

extern "C" int ivl_type_covgrp_event_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
	    return class_type->covgrp_event_prop();
      return -1;
}

extern "C" int ivl_type_covgrp_event_edge(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
	    return class_type->covgrp_event_edge();
      return 0;
}

extern "C" int ivl_type_covgrp_owner_prop(ivl_type_t net)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type)
	    return class_type->covgrp_owner_prop();
      return -1;
}

extern "C" int ivl_type_covgrp_srcprop(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->covgrp_cp_srcprop((unsigned)idx);
      return -1;
}

extern "C" int ivl_type_covgrp_guardsrc(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->covgrp_cp_guardsrc((unsigned)idx);
      return -1;
}

extern "C" const char* ivl_type_covgrp_sample_ir(ivl_type_t net, int idx)
{
      const netclass_t*class_type = dynamic_cast<const netclass_t*>(net);
      if (class_type && idx >= 0)
	    return class_type->covgrp_cp_sample_ir((unsigned)idx).c_str();
      return "";
}

extern "C" int ivl_type_signed(ivl_type_t net)
{
      assert(net);
      return net->get_signed()? 1 : 0;
}
