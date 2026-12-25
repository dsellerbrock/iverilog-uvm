/*
 * Copyright (c) 2002-2025 Stephen Williams (steve@icarus.com)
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

# include  "config.h"
# include  "util.h"
# include  "PExpr.h"
# include  "netlist.h"
# include  "netmisc.h"
# include  "netvector.h"
# include  "netenum.h"
# include  "netclass.h"
# include  <iostream>
# include  <cassert>

using namespace std;

NetExpr* evaluate_attribute(PExpr*exp, verinum&legacy_value,
			    Design*des, NetScope*scope)
{
      if (!exp) {
	    legacy_value = verinum(1);
	    return nullptr;
      }

      NetExpr*tmp = elab_and_eval(des, scope, exp, -1, true);
      if (!tmp)
	    return nullptr;

      if (const auto*ce = dynamic_cast<const NetEConst*>(tmp)) {
	    legacy_value = ce->value();
      } else if (const auto*cer = dynamic_cast<const NetECReal*>(tmp)) {
	    legacy_value = verinum(cer->value().as_long());
      } else {
	    cerr << exp->get_fileline() << ": error: ``"
		 << *exp << "'' is not a constant expression." << endl;
	    des->errors += 1;
	    delete tmp;
	    return nullptr;
      }
      return tmp;
}

/*
 * The evaluate_attributes function evaluates the attribute
 * expressions from the map, and returns a table in a form suitable
 * for passing to netlist devices.
 */

attrib_list_t* evaluate_attributes(const map<perm_string,PExpr*>&att,
				   unsigned&natt,
				   Design*des, NetScope*scope)
{
      natt = att.size();
      if (natt == 0)
	    return 0;

      attrib_list_t*table = new attrib_list_t [natt];

      unsigned idx = 0;

      typedef map<perm_string,PExpr*>::const_iterator iter_t;
      for (iter_t cur = att.begin() ;  cur != att.end() ;  ++ cur , idx += 1) {
	    table[idx].key = (*cur).first;
	    delete evaluate_attribute(cur->second, table[idx].val, des, scope);
      }

      assert(idx == natt);
      return table;
}

NetNet::decl_attribute_t evaluate_typed_decl_attribute(
      const named_pexpr_t&spec, Design*des, NetScope*scope,
      std::unique_ptr<NetExpr>&value)
{
      NetNet::decl_attribute_t attr;
      attr.name = spec.name;
      attr.set_line(spec);
      if (!spec.parm) {
	    value.reset(new NetEConst(&netvector_t::scalar_bool,
				      verinum(verinum::V1, 1)));
	    attr.integral_kind = IVL_DECL_ATTR_SCALAR;
      } else if (const auto*constant = dynamic_cast<const NetEConst*>(value.get())) {
	    ivl_type_t type = constant->net_type();
	    const auto*number = dynamic_cast<const PENumber*>(spec.parm);
	    if (const auto*cast = dynamic_cast<const PECastType*>(spec.parm)) {
		  type = cast->resolve_target_type(des, scope);
	    } else if (const auto*par = dynamic_cast<const NetEConstParam*>(constant)) {
		  const auto&params = par->scope()->parameters;
		  auto it = params.find(par->name());
		  if (it != params.end() && it->second.ivl_type)
			type = it->second.ivl_type;
	    }

	      // Unsized constant folding can trim the materialized value.
	      // Restore the self-determined width for VPI.
	    unsigned width = max(constant->expr_width(), spec.parm->expr_width());
	    const verinum&bits = constant->value();
	    const bool packed_text = bits.is_string() && type && type->packed();
	    if (packed_text || (!bits.is_string() && width > bits.len())) {
		  verinum full = cast_to_width(bits, width);
		  if (packed_text) {
			verinum packed(verinum::V0, width);
			for (unsigned i = 0; i < width; ++i)
			      packed.set(i, full.get(i));
			full = packed;
		  }
		  full.has_sign(constant->has_sign());
		  value.reset(new NetEConst(full));
	    }

	    const auto*vec = dynamic_cast<const netvector_t*>(type);
	    if (vec == &netvector_t::time_signed || vec == &netvector_t::time_unsigned)
		  attr.integral_kind = IVL_DECL_ATTR_TIME;
	    else if (type ? type->get_scalar()
		      : width == 1 && (!number || number->value().is_single()))
		  attr.integral_kind = IVL_DECL_ATTR_SCALAR;
	    else if (width <= 32 &&
		     (vec == &netvector_t::atom2s32 || vec == &netvector_t::atom2u32
		      || vec == &netvector_t::atom2s16 || vec == &netvector_t::atom2u16
		      || vec == &netvector_t::atom2s8 || vec == &netvector_t::atom2u8
		      || (vec && vec->get_isint())))
		  attr.integral_kind = IVL_DECL_ATTR_INTEGER;
      }
      if (value)
	    value->set_line(spec);
      attr.value = std::move(value);
      return attr;
}

static NetNet::decl_attribute_t copy_decl_attribute_(
      const NetNet::decl_attribute_t&src)
{
      NetNet::decl_attribute_t dst;
      dst.name = src.name;
      dst.integral_kind = src.integral_kind;
      dst.origin = src.origin;
      dst.set_line(src);
      if (src.value)
	    dst.value.reset(src.value->dup_expr());
      return dst;
}

static std::vector<NetNet::decl_attribute_t> evaluate_decl_attributes_(
      const std::map<perm_string,named_pexpr_t>&src, Design*des,
      NetScope*scope, unsigned origin)
{
      std::vector<NetNet::decl_attribute_t> attrs;
      attrs.reserve(src.size());
      for (const auto&entry : src) {
	    const named_pexpr_t&spec = entry.second;
	    if (spec.get_file().nil())
		  continue;
	    verinum legacy;
	    std::unique_ptr<NetExpr> value;
	    if (spec.parm) {
		  value.reset(evaluate_attribute(spec.parm, legacy, des, scope));
		  if (!value)
			continue;
	    } else {
		  legacy = verinum(1);
	    }
	    if (origin != 0)
		  scope->attribute(spec.name, legacy);
	    NetNet::decl_attribute_t attr =
		  evaluate_typed_decl_attribute(spec, des, scope, value);
	    attr.origin = origin;
	    attrs.push_back(std::move(attr));
      }
      return attrs;
}

/* Evaluate the definition and instantiation attributes of module scopes
   once defparams and parameters are final (IEEE 1800-2017 37.81, 2023
   37.83). */
void Design::elaborate_scope_attributes()
{
      for (NetScope*scope : scope_attr_work_list) {
	    const std::map<perm_string,named_pexpr_t>*src =
		  scope->def_attribute_source();
	    if (!src)
		  continue;
	    scope->set_def_attributes(
		  evaluate_decl_attributes_(*src, this, scope, 1));
      }
      scope_attr_work_list.clear();

	// An instantiation statement evaluates its attributes once in the
	// enclosing scope, after defparams, then each instance keeps a private
	// copy. The legacy attribute map must also wait: evaluating a parameter
	// reference here before defparams locks that parameter's default value
	// and prevents the later override from taking effect.
      for (const scope_inst_attr_job_t&job : scope_inst_attr_work_list) {
	    if (!job.eval_scope)
		  continue;
	    std::vector<NetNet::decl_attribute_t> attrs;
	    if (job.source)
		  attrs = evaluate_decl_attributes_(*job.source, this,
						   job.eval_scope, 0);
	    struct attrib_list_t*legacy = nullptr;
	    unsigned legacy_n = 0;
	    if (job.legacy_source)
		  legacy = evaluate_attributes(*job.legacy_source, legacy_n, this,
					       job.eval_scope);
	    for (NetScope*owner : job.owners) {
		  if (!owner)
			continue;
		  if (job.source) {
			std::vector<NetNet::decl_attribute_t> copy;
			copy.reserve(attrs.size());
			for (const auto&attr : attrs)
			      copy.push_back(copy_decl_attribute_(attr));
			owner->set_inst_attributes(std::move(copy));
		  }
		  for (unsigned idx = 0 ; idx < legacy_n ; idx += 1)
			owner->attribute(legacy[idx].key, legacy[idx].val);
	    }
	    delete[]legacy;
      }
      scope_inst_attr_work_list.clear();
}
