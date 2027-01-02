/*
 * Copyright (c) 2000-2025 Stephen Williams (steve@icarus.com)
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
# include "compiler.h"

# include  "netlist.h"
# include  "netclass.h"
# include  "netenum.h"
# include  "netmisc.h"
# include  "netparray.h"
# include  "netqueue.h"
# include  "netvector.h"
# include  "PExpr.h"
# include  "Module.h"
# include  "PGenerate.h"
# include  "PConfig.h"
# include  <sstream>
# include  "PPackage.h"
# include  "PTask.h"
# include  "PWire.h"
# include  "pform_types.h"
# include  <cstring>
# include  <cstdlib>
# include  <sstream>
# include  "ivl_assert.h"

using namespace std;

class PExpr;

Definitions::Definitions()
{
}

Definitions::~Definitions()
{
}

void Definitions::add_enumeration_set(const enum_type_t*key, netenum_t*enum_set)
{
      netenum_t*&tmp = enum_sets_[key];
      assert(tmp == 0);
      tmp = enum_set;
      enum_sets_order_.push_back(enum_set);
}

bool Definitions::add_enumeration_name(const netenum_t*enum_set, perm_string name)
{
      netenum_t::iterator enum_val = enum_set->find_name(name);
      assert(enum_val != enum_set->end_name());

      NetEConstEnum*val = new NetEConstEnum(name, enum_set, enum_val->second);

      pair<map<perm_string,NetEConstEnum*>::iterator, bool> cur;
      cur = enum_names_.insert(make_pair(name,val));

	// Return TRUE if the name is added (i.e. is NOT a duplicate.)
      return cur.second;
}

netenum_t* Definitions::enumeration_for_key(const enum_type_t*key) const
{
      map<const enum_type_t*,netenum_t*>::const_iterator cur;

      cur = enum_sets_.find(key);
      if (cur != enum_sets_.end())
	    return cur->second;
      else
	    return 0;
}

/*
 * This locates the VALUE for the given enumeration literal.
 */
const NetExpr* Definitions::enumeration_expr(perm_string key)
{
      map<perm_string,NetEConstEnum*>::const_iterator eidx;

      eidx = enum_names_.find(key);
      if (eidx != enum_names_.end()) {
	    return eidx->second;
      } else {
	    return 0;
      }
}

void Definitions::add_class(netclass_t*net_class)
{
      classes_[net_class->get_name()] = net_class;
      class_definitions_changed_();
}

void Definitions::class_definitions_changed_()
{
}

/*
 * The NetScope class keeps a scope tree organized. Each node of the
 * scope tree points to its parent, its right sibling and its leftmost
 * child. The root node has no parent or siblings. The node stores the
 * name of the scope. The complete hierarchical name of the scope is
 * formed by appending the path of scopes from the root to the scope
 * in question.
 */

NetScope::NetScope(NetScope*up, const hname_t&n, NetScope::TYPE t, NetScope*in_unit,
		   bool nest, bool program, bool interface, bool compilation_unit)
: type_(t), name_(n), nested_module_(nest), program_block_(program),
  is_interface_(interface), is_unit_(compilation_unit),
  module_definition_(0), generate_definition_(0), is_bind_instance_(false),
  unit_(in_unit), up_(up), target_scope_(0)
{
      imports_ = 0;
      events_ = 0;
      lcounter_ = 0;
      is_auto_ = false;
      is_disable_target_ = false;
      auto_frame_ = true;
      is_cell_ = false;
      calls_stask_ = false;
      in_final_ = false;

      if (compilation_unit)
	    unit_ = this;

      if (up) {
            need_const_func_ = up->need_const_func_;
            is_const_func_ = up->is_const_func_;
            time_unit_ = up->time_unit();
            time_prec_ = up->time_precision();
            time_from_timescale_ = up->time_from_timescale();
              // Need to check for duplicate names?
            up_->children_[name_] = this;
            if (unit_ == 0)
                  unit_ = up_->unit_;
      } else {
	    need_const_func_ = false;
	    is_const_func_ = false;
            time_unit_ = 0;
            time_prec_ = 0;
            time_from_timescale_ = false;
      }

        // A caller's constant-evaluation state is meaningful for nested
        // procedural blocks, not for newly declared symbols. Package/class
        // scopes and task/function scopes may be materialized on demand while
        // some unrelated caller is in a constant context; inheriting that
        // transient state causes ordinary runtime methods to elaborate as
        // constant functions.
      switch (t) {
          case NetScope::MODULE:
          case NetScope::PACKAGE:
          case NetScope::CLASS:
          case NetScope::TASK:
          case NetScope::FUNC:
            need_const_func_ = false;
            is_const_func_ = false;
            break;
          default:
            break;
      }

      var_init_ = 0;
      switch (t) {
	  case NetScope::TASK:
	    task_ = 0;
	    break;
	  case NetScope::FUNC:
	    func_ = 0;
	    break;
	  case NetScope::MODULE:
	  case NetScope::PACKAGE:
	    module_name_ = perm_string();
	    break;
	  case NetScope::CLASS:
	    class_def_ = 0;
	    break;
	  default:  /* BEGIN_END and FORK_JOIN, do nothing */
	    break;
      }
      func_pform_ = 0;
      task_pform_ = 0;
      class_pform_ = 0;
      elab_stage_ = 1;
      lineno_ = 0;
      def_lineno_ = 0;
      genvar_tmp_val = 0;
      loop_index_net_tmp = 0;
      tie_hi_ = 0;
      tie_lo_ = 0;
}

const PGModule* NetScope::reserve_bind_instance_name(
      perm_string name, const PGModule*gate)
{
      pair<map<perm_string,const PGModule*>::iterator,bool> result
            = bind_instance_names_.insert(make_pair(name, gate));
      return result.first->second;
}

NetScope::~NetScope()
{
      lcounter_ = 0;

	/* name_ and module_name_ are perm-allocated. */
}

void NetScope::set_line(const LineInfo*info)
{
      file_ = info->get_file();
      def_file_ = file_;
      lineno_ = info->get_lineno();
      def_lineno_ = lineno_;
}

void NetScope::set_line(perm_string file, unsigned lineno)
{
      file_ = file;
      def_file_ = file;
      lineno_ = lineno;
      def_lineno_ = lineno;
}

string NetScope::get_fileline() const
{
      ostringstream buf;
      buf << (file_? file_ : "") << ":" << lineno_;
      string res = buf.str();
      return res;
}

string NetScope::get_def_fileline() const
{
      ostringstream buf;
      buf << (def_file_? def_file_ : "") << ":" << def_lineno_;
      string res = buf.str();
      return res;
}

void NetScope::set_line(perm_string file, perm_string def_file,
                        unsigned lineno, unsigned def_lineno)
{
      file_ = file;
      def_file_ = def_file;
      lineno_ = lineno;
      def_lineno_ = def_lineno;
}

void NetScope::add_imports(const map<perm_string,PPackage*>*imports)
{
      if (!imports->empty())
	    imports_ = imports;
      clear_lookup_caches_(true, true);
}

void NetScope::add_property_decls(
      const std::vector<perm_string>*names,
      const std::vector<std::vector<perm_string> >*formals,
      const std::vector<std::vector<sva_property_formal_type_t> >*types)
{
      property_decl_direct_count_ = names->size();
      if (names->empty()) return;
      property_decls_ = *names;
      property_decl_clocking_owner_.assign(names->size(), -1);
      property_decl_formals_.assign(names->size(),
				    std::vector<perm_string>());
      property_decl_formal_types_.assign(names->size(),
					 std::vector<ivl_type_t>());
      property_decl_formal_kinds_.assign(names->size(),
					 std::vector<int>());
      property_decl_formal_defaults_.assign(names->size(),
					    std::vector<PExpr*>());
      property_decl_formal_default_nets_.assign(names->size(),
						std::vector<NetExpr*>());
      property_decl_formal_event_terms_.assign(names->size(),
						std::vector<std::vector<clocking_event_term_t> >());
      const size_t count = formals && formals->size() < names->size()
	    ? formals->size() : names->size();
      for (size_t idx = 0 ; idx < count ; idx += 1) {
	    if (formals) property_decl_formals_[idx] = (*formals)[idx];
	    size_t nformal = property_decl_formals_[idx].size();
	    property_decl_formal_types_[idx].assign(nformal, 0);
	    property_decl_formal_kinds_[idx].assign(nformal, 0);
	    property_decl_formal_defaults_[idx].assign(nformal, 0);
	    property_decl_formal_default_nets_[idx].assign(nformal, 0);
	    property_decl_formal_event_terms_[idx].resize(nformal);
	    if (types && idx < types->size()) {
		  size_t nt = (*types)[idx].size() < nformal
			? (*types)[idx].size() : nformal;
		  for (size_t fidx = 0 ; fidx < nt ; fidx += 1)
			property_decl_formal_kinds_[idx][fidx] =
			      (*types)[idx][fidx].kind;
	    }
      }
}

void NetScope::add_class_method(perm_string name, bool is_task, bool is_static)
{
	// An out-of-body definition completes an extern declaration, so the
	// same method name is recorded only once.
      for (const class_method_t&cur : class_methods_)
	    if (cur.name == name)
		  return;
      class_methods_.push_back(class_method_t{name, is_task, is_static});
}

void NetScope::add_clocking_decls(const std::vector<clocking_decl_t>*decls)
{
      if (!decls->empty()) {
	    clocking_decls_ = *decls;
	    clocking_event_terms_.resize(clocking_decls_.size());
	    clocking_property_decl_indices_.assign(clocking_decls_.size(),
						  std::vector<unsigned>());
	    for (size_t cb = 0; cb < clocking_decls_.size(); cb += 1) {
		  const clocking_decl_t&decl = clocking_decls_[cb];
		  for (size_t prop = 0; prop < decl.property_decls.size();
		       prop += 1) {
			unsigned idx = property_decls_.size();
			clocking_property_decl_indices_[cb].push_back(idx);
			property_decls_.push_back(decl.property_decls[prop]);
			property_decl_clocking_owner_.push_back((int)cb);
			std::vector<perm_string> formals;
			if (prop < decl.property_decl_formals.size())
			      formals = decl.property_decl_formals[prop];
			property_decl_formals_.push_back(formals);
			size_t nformal = formals.size();
			property_decl_formal_types_.push_back(
			      std::vector<ivl_type_t>(nformal, 0));
			property_decl_formal_kinds_.push_back(
			      std::vector<int>(nformal, 0));
			property_decl_formal_defaults_.push_back(
			      std::vector<PExpr*>(nformal, 0));
			property_decl_formal_default_nets_.push_back(
			      std::vector<NetExpr*>(nformal, 0));
			property_decl_formal_event_terms_.push_back(
			      std::vector<std::vector<clocking_event_term_t> >(nformal));
			if (prop < decl.property_decl_formal_types.size()) {
			      const std::vector<sva_property_formal_type_t>&types =
				    decl.property_decl_formal_types[prop];
			      size_t nt = types.size() < nformal ? types.size()
							 : nformal;
			      for (size_t fidx = 0; fidx < nt; fidx += 1)
				    property_decl_formal_kinds_[idx][fidx] =
					  types[fidx].kind;
			}
		  }
	    }
      }
}

void NetScope::set_clocking_event_terms(unsigned cb_idx,
					std::vector<clocking_event_term_t>*terms)
{
      if (cb_idx >= clocking_decls_.size()) return;
      if (clocking_event_terms_.size() < clocking_decls_.size())
	    clocking_event_terms_.resize(clocking_decls_.size());
      clocking_event_terms_[cb_idx] = *terms;
}

NetScope*NetScope::find_import(const Design*des, perm_string name)
{
      if (imports_ == 0)
	    return 0;

      map<perm_string,PPackage*>::const_iterator cur = imports_->find(name);
      if (cur != imports_->end()) {
            NetScope*package = des->find_package(cur->second->pscope_name());
            if (package)
                  used_imports_[cur->first] = cur->second;
            return package;
      } else
            return 0;
}

const char*NetScope::import_name(unsigned idx) const
{
      assert(idx < used_imports_.size());
      map<perm_string,PPackage*>::const_iterator cur = used_imports_.begin();
      while (idx--) ++cur;
      return cur->first.str();
}

const char*NetScope::import_package(unsigned idx) const
{
      assert(idx < used_imports_.size());
      map<perm_string,PPackage*>::const_iterator cur = used_imports_.begin();
      while (idx--) ++cur;
      return cur->second->pscope_name().str();
}

void NetScope::add_typedefs(const map<perm_string,typedef_t*>*typedefs)
{
	if (!typedefs->empty())
	    typedefs_ = *typedefs;
      clear_lookup_caches_(true, false);
}

void NetScope::elaborate_typedef_types(Design*des)
{
      for (map<perm_string,typedef_t*>::const_iterator cur = typedefs_.begin();
	   cur != typedefs_.end(); ++cur) {
	    typedef_t*decl = cur->second;
	    if (!decl || !decl->is_explicit_typedef()
		|| (!decl->get_data_type()
		    && decl->get_basic_type() == typedef_t::ANY))
		  continue;
	    ivl_type_t type = decl->elaborate_type(des, this);
	    if (type) typedef_types_[cur->first] = type;
      }
      for (map<hname_t,NetScope*>::const_iterator cur = children_.begin();
	   cur != children_.end(); ++cur)
	    if (cur->second) cur->second->elaborate_typedef_types(des);
}

void NetScope::class_definitions_changed_()
{
      clear_lookup_caches_(false, true);
}

void NetScope::clear_lookup_caches_(bool clear_typedefs, bool clear_classes)
{
      if (clear_typedefs)
	    typedef_search_cache_.clear();
      if (clear_classes)
	    class_search_cache_.clear();

      for (map<hname_t,NetScope*>::iterator cur = children_.begin()
		 ; cur != children_.end() ; ++cur) {
	    if (cur->second)
		  cur->second->clear_lookup_caches_(clear_typedefs, clear_classes);
      }
}

void NetScope::release_elaboration_caches()
{
      typedef_search_cache_.clear();
      class_search_cache_.clear();

	/* These maps only index borrowed parse-form declarations. Every signal,
	 * let expansion, post-elaboration functor and netlist dump is complete at
	 * this terminal boundary; target callbacks consume elaborated Net* objects
	 * and never consult these source-name indexes. */
      signal_placeholders_.clear();
      lets_.clear();

      if (type_ == FUNC && func_)
	    func_->release_port_defaults();
      if (type_ == TASK && task_)
	    task_->release_port_defaults();

      for (map<hname_t,NetScope*>::iterator cur = children_.begin()
		 ; cur != children_.end() ; ++cur) {
	    if (cur->second)
		  cur->second->release_elaboration_caches();
      }
}

size_t NetScope::release_signal_connectivity()
{
      size_t released = 0;
      for (signals_map_iter_t cur = signals_map_.begin()
                 ; cur != signals_map_.end() ; ++cur) {
            if (cur->second)
                  released += cur->second->release_terminal_connectivity();
      }

      for (map<hname_t,NetScope*>::iterator cur = children_.begin()
                 ; cur != children_.end() ; ++cur) {
            if (cur->second)
                  released += cur->second->release_signal_connectivity();
      }
      return released;
}

NetScope*NetScope::find_typedef_scope(const Design*des, const typedef_t*type,
				    bool allow_name_fallback)
{
      ivl_assert(*this, type);

      auto find_in_super_chain = [type](NetScope*scope) -> NetScope* {
	    if (!scope || scope->type() != NetScope::CLASS)
		  return 0;
	    const netclass_t*cls = scope->class_def();
	    if (!cls)
		  return 0;
	    for (const netclass_t*sup = cls->get_super(); sup; sup = sup->get_super()) {
		  const NetScope*sup_scope_const = sup->class_scope();
		  NetScope*sup_scope = const_cast<NetScope*>(sup_scope_const);
		  if (!sup_scope)
			continue;
		  auto it = sup_scope->typedefs_.find(type->name);
		  if (it != sup_scope->typedefs_.end() && it->second == type)
			return sup_scope;
	    }
	    return 0;
      };

      auto find_in_interface_graph = [type](NetScope*scope) -> NetScope* {
	    if (!scope || scope->type() != NetScope::CLASS)
		  return 0;
	    const netclass_t*cls = scope->class_def();
	    if (!cls || !cls->is_interface_class())
		  return 0;

	    std::vector<const netclass_t*>pending(cls->interface_types());
	    std::set<const netclass_t*>seen;
	    while (!pending.empty()) {
		  const netclass_t*parent = pending.back();
		  pending.pop_back();
		  if (!parent || !seen.insert(parent).second)
			continue;
		  NetScope*parent_scope =
			const_cast<NetScope*>(parent->class_scope());
		  if (parent_scope) {
			auto it = parent_scope->typedefs_.find(type->name);
			if (it != parent_scope->typedefs_.end()
			    && it->second == type)
			      return parent_scope;
		  }
		  pending.insert(pending.end(), parent->interface_types().begin(),
				 parent->interface_types().end());
	    }
	    return 0;
      };

      NetScope *cur_scope = this;
	/* A scope whose wildcard import resolves the name back to a scope
	   already searched (std::weak_reference when the package itself
	   holds no typedef for it) would otherwise be followed forever:
	   follow each import only once, then fall back to the parent. */
      std::set<const NetScope*> followed_imports;
      while (cur_scope) {
	    auto it = cur_scope->typedefs_.find(type->name);
	    if (it != cur_scope->typedefs_.end() && it->second == type)
		  return cur_scope;
	    if (NetScope*sup_scope = find_in_super_chain(cur_scope))
		  return sup_scope;
	    if (NetScope*interface_scope = find_in_interface_graph(cur_scope))
		  return interface_scope;
	    NetScope*import_scope = cur_scope->find_import(des, type->name);
	    if (import_scope && followed_imports.insert(import_scope).second)
		  cur_scope = import_scope;
	    else if (cur_scope == unit_)
		  break;
	    else
		  cur_scope = cur_scope->parent();

	    if (cur_scope == 0)
		  cur_scope = unit_;
      }

      /* A package-qualified type does not need to be imported into the
	 consuming scope. The caller nevertheless has the exact typedef_t that
	 owns a borrowed declaration expression (for example an unpacked-struct
	 member default), so locate that definition directly in a package. Keep
	 this pointer-identity search ahead of, and separate from, the visible
	 name-only recovery below: an unrelated package typedef with the same
	 name must never change ordinary lookup or shadowing semantics. */
      for (NetScope*package_scope : des->find_package_scopes()) {
	    auto it = package_scope->typedefs_.find(type->name);
	    if (it != package_scope->typedefs_.end() && it->second == type)
		  return package_scope;
      }

      // Some SV paths synthesize equivalent typedef_t wrappers (not pointer
      // identical to the scope entry). Fall back to the nearest visible name.
      if (!allow_name_fallback)
	    return nullptr;
      cur_scope = this;
      followed_imports.clear();
      while (cur_scope) {
	    auto it = cur_scope->typedefs_.find(type->name);
	    if (it != cur_scope->typedefs_.end())
		  return cur_scope;
	    if (cur_scope->type() == NetScope::CLASS) {
		  const netclass_t*cls = cur_scope->class_def();
		  for (const netclass_t*sup = cls ? cls->get_super() : 0;
		       sup; sup = sup->get_super()) {
			const NetScope*sup_scope_const = sup->class_scope();
			NetScope*sup_scope = const_cast<NetScope*>(sup_scope_const);
			if (!sup_scope)
			      continue;
			auto sup_it = sup_scope->typedefs_.find(type->name);
			if (sup_it != sup_scope->typedefs_.end())
			      return sup_scope;
		  }
		  if (cls && cls->is_interface_class()) {
			std::vector<const netclass_t*>pending(cls->interface_types());
			std::set<const netclass_t*>seen;
			while (!pending.empty()) {
			      const netclass_t*parent = pending.back();
			      pending.pop_back();
			      if (!parent || !seen.insert(parent).second)
				    continue;
			      NetScope*parent_scope = const_cast<NetScope*>(
				    parent->class_scope());
			      if (parent_scope) {
				    auto parent_it = parent_scope->typedefs_.find(type->name);
				    if (parent_it != parent_scope->typedefs_.end())
					  return parent_scope;
			      }
			      pending.insert(pending.end(),
				    parent->interface_types().begin(),
				    parent->interface_types().end());
			}
		  }
	    }
	    NetScope*import_scope = cur_scope->find_import(des, type->name);
	    if (import_scope && followed_imports.insert(import_scope).second)
		  cur_scope = import_scope;
	    else if (cur_scope == unit_)
		  return 0;
	    else
		  cur_scope = cur_scope->parent();

	    if (cur_scope == 0)
		  cur_scope = unit_;
      }

      return 0;
}

/*
 * Attach to the a parameter name in the scope a value and a type. The value
 * (val_expr) is the PExpr form that is not yet elaborated. Later, when
 * elaboration happens, val_expr is elaborated and written to val, then
 * cleared. source_expr retains the borrowed parse form for provenance-only
 * uses such as parameterized-class specialization identity.
 */
void NetScope::set_parameter(perm_string key, bool is_annotatable,
			     const LexicalScope::param_expr_t &param,
			     NetScope::range_t *range_list)
{
      param_expr_t&ref = parameters[key];
      ref.is_annotatable = is_annotatable;
      ref.val_expr = param.expr;
      ref.source_expr = param.expr;
      ref.default_expr = param.expr;
      ref.val_type = param.data_type;
      ref.val_scope = this;
      ref.source_scope = this;
      ref.local_flag = param.local_flag;
      ref.overridable = param.overridable;
      ref.type_flag = param.type_flag;
      ref.lexical_pos = param.lexical_pos;
      ref.is_array_param = (param.udims != nullptr && !param.udims->empty());
      ref.is_assoc_param = false;
	if (param.udims) {
	      for (std::list<pform_range_t>::const_iterator cur = param.udims->begin()
			 ; cur != param.udims->end() ; ++cur) {
		    if (dynamic_cast<const PEAssocType*>(cur->first)) {
			  ref.is_assoc_param = true;
			  break;
		    }
	      }
	}
	ref.array_type = nullptr;
      ref.udims = param.udims;
      ivl_assert(param, !ref.range);
      ref.range = range_list;
      ref.val = 0;
      ref.assign_rhs = 0;
      ref.is_overridden = false;
      ref.ivl_type = 0;
      ref.set_line(param);
}

/*
 * This is a simplified version of set_parameter, for use when the
 * parameter value is already known. It is currently only used to
 * add a genvar to the parameter list.
 */
void NetScope::set_parameter(perm_string key, NetExpr*val,
			     const LineInfo&file_line)
{
      param_expr_t&ref = parameters[key];
      ref.is_annotatable = false;
      ref.val_expr = 0;
      ref.source_expr = 0;
      ref.val_type = 0;
      ref.val_scope = this;
      ref.source_scope = this;
      ref.ivl_type = netvector_t::integer_type();
      ivl_assert(file_line, ref.ivl_type);
      ref.val = val;
      ref.assign_rhs = 0;
      ref.is_overridden = false;
      ref.set_line(file_line);
}

void NetScope::release_parameters()
{
      for (map<perm_string,param_expr_t>::iterator cur = parameters.begin()
		 ; cur != parameters.end() ; ++cur) {
	    param_expr_t&param = cur->second;
	    delete param.val;
	    delete param.assign_rhs;

	    range_t*range = param.range;
	    while (range) {
		  range_t*next = range->next;
		  if (range->high_expr != range->low_expr)
			delete range->high_expr;
		  delete range->low_expr;
		  delete range;
		  range = next;
	    }
	}

	/* Clearing the records releases their map nodes and array-dimension
	 * vectors. val_expr, source_expr, val_type, udims and ivl_type are
	 * deliberately not deleted: they are borrowed pform or shared
	 * elaborated-type pointers. */
      parameters.clear();
}

bool NetScope::auto_name(const char*prefix, char pad, const char* suffix)
{
	// Find the current reference to myself in the parent scope.
      map<hname_t,NetScope*>::iterator self = up_->children_.find(name_);
      ivl_assert(*this, self != up_->children_.end());
      ivl_assert(*this, self->second == this);

	// This is to keep the pad attempts from being stuck in some
	// sort of infinite loop. This should not be a practical
	// limit, but an extreme one.
      const size_t max_pad_attempts = 32 + strlen(prefix);

      string use_prefix = prefix;

	// Try a variety of potential new names. Make sure the new
	// name is not in the parent scope. Keep looking until we are
	// sure we have a unique name, or we run out of names to try.
      while (use_prefix.size() <= max_pad_attempts) {
	      // Try this name...
	    string tmp = use_prefix + suffix;
	    perm_string base_name = lex_strings.make(tmp.c_str());
	    hname_t new_name(base_name, name_.peek_numbers());
	    if (!up_->child(new_name) && !up_->symbol_exists(base_name)) {
		    // Ah, this name is unique. Rename myself, and
		    // change my name in the parent scope.
		  name_ = new_name;
		  up_->children_.erase(self);
		  up_->children_[name_] = this;
		  return true;
	    }

	      // Name collides, so try a different name.
	    use_prefix = use_prefix + pad;
      }
      return false;
}

/*
 * Return false if the parameter does not already exist.
 * A parameter is not automatically created.
 */
static bool defparam_targets_other_genblock_instance(const NetScope*src,
						     const NetScope*targ)
{
      // Check all enclosing generate scopes so nested loops include their
      // outer iterations.
      for (const NetScope*gen = src;
	   gen && gen->type() == NetScope::GENBLOCK;
	   gen = gen->parent()) {
	    const NetScope*parent = gen->parent();
	    if (!parent) break;

	    const hname_t&gen_name = gen->fullname();
	    if (gen_name.has_numbers() == 0) continue;

	    for (const NetScope*ancestor = targ;
		 ancestor && ancestor->parent();
		 ancestor = ancestor->parent()) {
		  if (ancestor->parent() != parent) continue;

		  const hname_t&target_name = ancestor->fullname();
		  if (ancestor != gen
		      && target_name.peek_name() == gen_name.peek_name()
		      && target_name.has_numbers() != 0
		      && target_name.peek_numbers() != gen_name.peek_numbers())
			return true;
		  break;
	    }
      }

      return false;
}

void NetScope::replace_parameter(Design *des, perm_string key, PExpr*val,
			         NetScope*scope, bool defparam)
{
	// IEEE 1800 33.4.3: a parameter override of a config takes
	// precedence over a defparam for the same parameter.
      if (defparam && config_param_locked(this, key))
	    return;

      if (parameters.find(key) == parameters.end()) {
	    cerr << val->get_fileline() << ": error: parameter `"
	         << key << "` not found in `"
	         << scope_path(this) << "`." << endl;
	    des->errors++;
	    return;
      }

      if (defparam && defparam_targets_other_genblock_instance(scope, this)) {
	    cerr << val->get_fileline() << ": error: defparam in generate block `"
		 << scope_path(scope) << "` cannot target parameter `" << key
		 << "` in `" << scope_path(this)
		 << "`, which is in another instance of the same generate block "
		    "(IEEE 1800-2017/2023 23.10.1)." << endl;
	    des->errors++;
	    return;
      }

      param_expr_t&ref = parameters[key];
      if (ref.local_flag) {
	    cerr << val->get_fileline() << ": error: "
	         << "Cannot override localparam `" << key << "` in `"
	         << scope_path(this) << "`." << endl;
	    des->errors++;
	    return;
      }
      if (!ref.overridable) {
	    cerr << val->get_fileline() << ": error: "
		 << "Cannot override parameter `" << key << "` in `"
		 << scope_path(this) << "`. Parameter cannot be overridden "
		 << "in the scope it has been declared in."
		 << endl;
	    des->errors++;
	    return;
      }

      if (ref.type_flag && defparam) {
	    cerr << val->get_fileline() << ": error: "
		 << "Cannot override type parameter `" << key << "` in `"
		 << scope_path(this) << "`. It is not allowed to override type"
		 << " parameters using a defparam statement."
		 << endl;
	    des->errors++;
	    return;
      }

      ref.val_expr = val;
      ref.val_scope = scope;
      ref.source_expr = val;
      ref.source_scope = scope;
      ref.is_overridden = true;
      if (defparam)
	    ref.defparam_source_scopes.insert(scope);
}

bool NetScope::make_parameter_unannotatable(perm_string key)
{
      bool flag = false;

      if (parameters.find(key) != parameters.end()) {
	    param_expr_t&ref = parameters[key];
	    flag = ref.is_annotatable;
	    ref.is_annotatable = false;
      }

      return flag;
}

bool NetScope::parameter_is_specparam(perm_string key) const
{
      map<perm_string,param_expr_t>::const_iterator cur = parameters.find(key);
      return cur != parameters.end() && cur->second.is_annotatable;
}

/*
 * NOTE: This method takes a const char* as a key to lookup a
 * parameter, because we don't save that pointer. However, due to the
 * way the map<> template works, we need to *cheat* and use the
 * perm_string::literal method to fake the compiler into doing the
 * compare without actually creating a perm_string.
 */
const NetExpr* NetScope::get_parameter(Design*des, const char* key,
				       ivl_type_t&ivl_type)
{
      return get_parameter(des, perm_string::literal(key), ivl_type);
}

const NetExpr* NetScope::get_parameter(Design*des, perm_string key,
				       ivl_type_t&ivl_type)
{
      map<perm_string,param_expr_t>::iterator idx;

      idx = parameters.find(key);
      if (idx != parameters.end()) {
            if (idx->second.val_expr)
                  evaluate_parameter_(des, idx);

	    ivl_type = idx->second.ivl_type;
	    return idx->second.val;
      }

      ivl_type = 0;
      const NetExpr*tmp = enumeration_expr(key);
      return tmp;
}

LineInfo NetScope::get_parameter_line_info(perm_string key) const
{
      map<perm_string,param_expr_t>::const_iterator idx;

      idx = parameters.find(key);
      if (idx != parameters.end()) return idx->second;

	// To get here the parameter must already exist, so we should
	// never get here.
      assert(0);
	// But return something to avoid a compiler warning.
      return LineInfo();
}

bool NetScope::is_array_parameter(perm_string key) const
{
      map<perm_string,param_expr_t>::const_iterator idx = parameters.find(key);
      if (idx == parameters.end()) return false;
      return idx->second.is_array_param;
}

unsigned NetScope::get_parameter_lexical_pos(perm_string key) const
{
      map<perm_string,param_expr_t>::const_iterator idx;

      idx = parameters.find(key);
      if (idx != parameters.end()) return idx->second.lexical_pos;

	// If we get here, assume an enumeration value.
      return 0;
}

void NetScope::print_type(ostream&stream) const
{
      switch (type_) {
	case BEGIN_END:
	    stream << "sequential block";
	    break;
	case FORK_JOIN:
	    stream << "parallel block";
	    break;
	case FUNC:
	    stream << "function";
	    break;
	case MODULE:
	    stream << "module <" << module_name_ << "> instance";
	    break;
	case TASK:
	    stream << "task";
	    break;
	case GENBLOCK:
	    stream << "generate block";
	    break;
	case PACKAGE:
	    stream << "package " << module_name_;
	    break;
	case CLASS:
	    stream << "class";
	    break;
      }
}

void NetScope::set_task_def(NetTaskDef*def)
{
      ivl_assert(*this, type_ == TASK);
      ivl_assert(*this, task_ == nullptr);
      task_ = def;
}

NetTaskDef* NetScope::task_def()
{
      ivl_assert(*this, type_ == TASK);
      return task_;
}

const NetTaskDef* NetScope::task_def() const
{
      ivl_assert(*this, type_ == TASK);
      return task_;
}

void NetScope::set_func_def(NetFuncDef*def)
{
      ivl_assert(*this, type_ == FUNC);
      ivl_assert(*this, func_ == nullptr);
      func_ = def;
}

NetFuncDef* NetScope::func_def()
{
      ivl_assert(*this, type_ == FUNC);
      return func_;
}

bool NetScope::in_func() const
{
      if (type_ == FUNC) return true;

      // A named sequential block in a generated void function retains
      // the production's timing restrictions. A fork child can suspend.
      const NetScope*scope = this;
      while (scope && scope->type() == BEGIN_END)
	    scope = scope->parent();
      return scope && scope->type() == FUNC && scope->is_randsequence_production();
}

const NetFuncDef* NetScope::func_def() const
{
      ivl_assert(*this, type_ == FUNC);
      return func_;
}

void NetScope::set_class_def(netclass_t*def)
{
      ivl_assert(*this, type_ == CLASS);
      ivl_assert(*this, class_def_ == nullptr);
      class_def_ = def;
}

const netclass_t* NetScope::class_def(void) const
{
      if (type_==CLASS)
	    return class_def_;
      else
	    return 0;
}

void NetScope::set_module_name(perm_string n)
{
      ivl_assert(*this, type_==MODULE || type_==PACKAGE);
      module_name_ = n;
}

perm_string NetScope::module_name() const
{
      ivl_assert(*this, type_==MODULE || type_==PACKAGE);
      return module_name_;
}

void NetScope::set_module_definition(const Module*def)
{
      module_definition_ = def;
	/* Parsed module definitions are released before target emission. */
      module_library_ = def ? def->library : perm_string();
      module_definition_key_ = perm_string();
      if (!def) return;

      std::vector<perm_string> path;
      for (const LexicalScope*scope = def->parent_scope(); scope; scope = scope->parent_scope()) {
	    if (auto*mod = dynamic_cast<const Module*>(scope))
		  path.push_back(mod->mod_name());
	    else if (auto*gen = dynamic_cast<const PGenerate*>(scope)) {
		  if (!gen->directly_nested && !gen->scope_name.nil())
			path.push_back(gen->scope_name);
	    }
      }
      auto needs_escape = [](const char*name) {
	    return strchr(name, '.') || strchr(name, '\\') || strcmp(name, "$root") == 0;
      };
      const char*library = def->library.nil() ? "" : def->library.str();
      bool has_library = library[0] && strcmp(library, "work") != 0;
      if (path.empty() && !has_library && !needs_escape(def->mod_name().str())) return;

      std::string key;
      auto append = [&](const char*name) {
	      // Preserve identifier boundaries if an escaped name has a dot.
	    if (needs_escape(name)) key += '\\';
	    key += name;
	    if (needs_escape(name)) key += ' ';
      };
      if (has_library) {
	    append(library);
	    key += '.';
      }
      for (auto it = path.rbegin(); it != path.rend(); ++it) {
	    append(it->str());
	    key += '.';
      }
      append(def->mod_name().str());
      module_definition_key_ = lex_strings.make(key.c_str());
}

void NetScope::set_num_ports(unsigned int num_ports)
{
    ivl_assert(*this, type_ == MODULE);
    ivl_assert(*this, ports_.empty());
    ports_.resize( num_ports );
}

void NetScope::add_module_port_net(NetNet*subport)
{
      ivl_assert(*this, type_ == MODULE);
      port_nets.push_back(subport);
}


void NetScope::add_module_port_info( unsigned idx, perm_string name, PortType::Enum ptype,
                                unsigned long width,
                                PortInfo::ModulePortVpiType vpi_type )
{
      ivl_assert(*this, type_ == MODULE);
      ivl_assert(*this, ports_.size() > idx);
      PortInfo &info = ports_[idx];
      info.name = name;
      info.type = ptype;
      info.width = width;
      info.buffer = nullptr;
      info.vpi_type = vpi_type;
}

PortInfo* NetScope::get_module_port_info( unsigned idx )
{
      ivl_assert(*this, type_ == MODULE);
      ivl_assert(*this, ports_.size() > idx);
      return &ports_[idx];
}

unsigned NetScope::module_port_nets() const
{
      ivl_assert(*this, type_ == MODULE);
      return port_nets.size();
}


const std::vector<PortInfo> & NetScope::module_port_info() const
{
      ivl_assert(*this, type_ == MODULE);
      return ports_;
}



NetNet* NetScope::module_port_net(unsigned idx) const
{
      ivl_assert(*this, type_ == MODULE);
      ivl_assert(*this, idx < port_nets.size());
      return port_nets[idx];
}

void NetScope::time_unit(int val)
{
      time_unit_ = val;
}

void NetScope::time_precision(int val)
{
      time_prec_ = val;
}

void NetScope::time_from_timescale(bool val)
{
      time_from_timescale_ = val;
}

int NetScope::time_unit() const
{
      return time_unit_;
}

int NetScope::time_precision() const
{
      return time_prec_;
}

bool NetScope::time_from_timescale() const
{
      return time_from_timescale_;
}

perm_string NetScope::basename() const
{
      return name_.peek_name();
}

void NetScope::add_event(NetEvent*ev)
{
      ivl_assert(*this, ev->scope_ == nullptr);
      ev->scope_ = this;
      ev->snext_ = events_;
      events_ = ev;
}

void NetScope::rem_event(NetEvent*ev)
{
      ivl_assert(*this, ev->scope_ == this);
      ev->scope_ = 0;
      if (events_ == ev) {
	    events_ = ev->snext_;

      } else {
	    NetEvent*cur = events_;
	    while (cur->snext_ != ev) {
		  ivl_assert(*this, cur->snext_);
		  cur = cur->snext_;
	    }
	    cur->snext_ = ev->snext_;
      }

      ev->snext_ = 0;
}


NetEvent* NetScope::find_event(perm_string name)
{
      for (NetEvent*cur = events_;  cur ;  cur = cur->snext_)
	    if (cur->name() == name)
		  return cur;

      return 0;
}

void NetScope::add_genvar(perm_string name, LineInfo *li)
{
      ivl_assert(*li, (type_ == MODULE) || (type_ == GENBLOCK));
      genvars_[name] = li;
}

LineInfo* NetScope::find_genvar(perm_string name)
{
      map<perm_string,LineInfo*>::iterator it = genvars_.find(name);
      return it != genvars_.end()? it->second : 0;
}

void NetScope::add_signal_placeholder(PWire*wire)
{
      signal_placeholders_[wire->basename()] = wire;
}

void NetScope::rem_signal_placeholder(const PWire*wire)
{
      signal_placeholders_.erase(wire->basename());
}

// I2 (Phase 62m): post-elab signal type repair.  Walk all NetNets in
// this scope; for any NetNet whose net_type is not a class but whose
// originating PWire's data_type was a typeref to a CLASS-typedef, try
// to resolve the class type now (after all classes are visible) and
// patch the NetNet via set_net_type.  Without this, package-global
// class handles like `uvm_default_table_printer` end up with a logic
// vector type and assignments to them silently no-op at runtime.
void NetScope::repair_typed_class_signals(Design*des)
{
      if (!des) return;

      if (const netclass_t*class_type = class_def())
	    const_cast<netclass_t*>(class_type)
		  ->repair_bare_class_property_types(des);

      for (auto&kv : signals_map_) {
	    NetNet*sig = kv.second;
	    if (!sig) continue;

	    // A forward class declaration can already have produced a class
	    // placeholder, so the old logic-vector-only repair below will not
	    // see it. Reapply bare C => C#() normalization now that every class
	    // scope is registered. NetNet stores fixed unpacked dimensions
	    // separately, so this repairs scalar and fixed-array element types.
	    if (PWire*pw = find_signal_placeholder(kv.first)) {
		  /* Probe with a null stored type so an already-specialized but
		   * provisional forward element cannot short-circuit the bare-type
		   * detector.  Once confirmed, re-elaborate the complete declaration
		   * instead of rebuilding one container layer by hand; this preserves
		   * arbitrarily nested fixed/dynamic/queue/associative wrappers. */
		  ivl_type_t bare_default = specialize_bare_class_at_concrete_use(
			des, this, pw->data_type(), 0, false);
		  if (bare_default) {
			ivl_type_t repaired_type = pw->elaborate_sig_type(des, this);
			/* NetNet stores every fixed unpacked dimension separately and
			 * keeps only the first non-fixed container (or scalar) here. */
			while (const netuarray_t*fixed =
			       dynamic_cast<const netuarray_t*>(repaired_type))
			      repaired_type = fixed->element_type();
			if (repaired_type)
			      sig->set_net_type(repaired_type);
		  }
	    }

	    // Only patch logic-vector signals.  Class types, queues,
	    // strings, reals, etc. all have non-LOGIC base — the
	    // fallback netvector_t that this fix targets is specifically
	    // IVL_VT_LOGIC.
	    if (!sig->net_type()) continue;
	    if (ivl_type_base(sig->net_type()) != IVL_VT_LOGIC) continue;
	    if (sig->unpacked_dimensions() > 0) continue;

	    // Find the originating PWire to inspect its declared type.
	    PWire*pw = find_signal_placeholder(kv.first);
	    if (!pw) continue;

	    const data_type_t*dt = pw->data_type();
	    if (!dt) continue;

	    // Only repair typeref-to-class.  Other forms (atom_type_t,
	    // string_type_t, vector_type_t, etc.) are not class-handle
	    // signals and should keep their resolved type.
	    const typeref_t*tr = dynamic_cast<const typeref_t*>(dt);
	    if (!tr) continue;

	    typedef_t*td = tr->typedef_ref();
	    if (!td) continue;
	    if (td->get_basic_type() != typedef_t::CLASS) continue;

	    // Re-elaborate the exact declared type, including explicit class
	    // parameter overrides. A name-only lookup here would turn a late
	    // C#(4) handle into generic C and silently lose its specialization.
	    ivl_type_t repaired_type = pw->elaborate_sig_type(des, this);
	    while (const netuarray_t*fixed =
		   dynamic_cast<const netuarray_t*>(repaired_type))
		  repaired_type = fixed->element_type();
	    if (repaired_type)
		  sig->set_net_type(repaired_type);
      }

      // Recurse into children.  Class scopes contain their own static
      // properties; module scopes contain instance signals.
      for (auto&ch : children_) {
	    if (ch.second)
		  ch.second->repair_typed_class_signals(des);
      }
}

PWire* NetScope::find_signal_placeholder(perm_string name)
{
      map<perm_string,PWire*>::iterator it = signal_placeholders_.find(name);
      return it != signal_placeholders_.end()? it->second : 0;
}

void NetScope::add_signal(NetNet*net)
{
      signals_map_[net->name()]=net;
}

void NetScope::rem_signal(NetNet*net)
{
      ivl_assert(*this, net->scope() == this);
      signals_map_.erase(net->name());
}

/*
 * This method looks for a signal within the current scope. The name
 * is assumed to be the base name of the signal, so no sub-scopes are
 * searched.
 */
NetNet* NetScope::find_signal(perm_string key)
{
      map<perm_string,NetNet*>::iterator it = signals_map_.find(key);
      return it != signals_map_.end()? it->second : 0;
}

NetNet* NetScope::set_signal_alias(perm_string name, NetNet*net)
{
      NetNet*prev = find_signal(name);
      signals_map_[name] = net;
	// The symbol_search() cache assumes ordinary declarations, which
	// are stable once found; this alias is deliberately transient
	// (see the comment at the declaration), so any cached resolution
	// of this name is now stale.
      symbol_search_cache_clear();
      return prev;
}

void NetScope::restore_signal_alias(perm_string name, NetNet*prev)
{
      if (prev)
	    signals_map_[name] = prev;
      else
	    signals_map_.erase(name);
	// Undoes the alias installed above; the cache may again hold
	// resolutions computed while it was in effect.
      symbol_search_cache_clear();
}

bool NetScope::record_alias_pair(const NetNet*left, const NetNet*right)
{
      for (const auto&pair : alias_pairs_)
	    if ((pair.first == left && pair.second == right)
		|| (pair.first == right && pair.second == left))
		  return false;
      alias_pairs_.push_back(std::make_pair(left, right));
      return true;
}

typedef_t* NetScope::find_typedef(const Design*des, perm_string name)
{
      map<perm_string,typedef_t*>::const_iterator cache_td = typedef_search_cache_.find(name);
      if (cache_td != typedef_search_cache_.end())
	    return cache_td->second;

      struct typedef_search_guard_t {
	    explicit typedef_search_guard_t(std::set<perm_string>&active, perm_string key)
	    : active_(active), key_(key), owner_(active_.insert(key_).second) { }
	    ~typedef_search_guard_t()
	    {
		  if (owner_)
			active_.erase(key_);
	    }
	    bool owner() const { return owner_; }
	  private:
	    std::set<perm_string>&active_;
	    perm_string key_;
	    bool owner_;
      } search_guard(typedef_search_active_, name);

      if (!search_guard.owner())
	    return 0;

      map<perm_string,typedef_t*>::const_iterator td = typedefs_.find(name);
      if (td != typedefs_.end()) {
	    typedef_search_cache_[name] = td->second;
	    return td->second;
      }

      typedef_t*res = 0;

      if (type_ == CLASS && class_def_ && class_def_->get_super()) {
	    const NetScope*sup_scope = class_def_->get_super()->class_scope();
	    if (sup_scope) {
		  typedef_t*sup_td = const_cast<NetScope*>(sup_scope)->find_typedef(des, name);
		  if (sup_td)
			res = sup_td;
	    }
      }

      if (!res && type_ == CLASS && class_def_
	  && class_def_->is_interface_class()) {
	    std::vector<const netclass_t*>pending(class_def_->interface_types());
	    std::set<const netclass_t*>seen;
	    while (!pending.empty() && !res) {
		  const netclass_t*parent = pending.back();
		  pending.pop_back();
		  if (!parent || !seen.insert(parent).second)
			continue;
		  NetScope*parent_scope = const_cast<NetScope*>(
			parent->class_scope());
		  if (parent_scope) {
			auto local = parent_scope->typedefs_.find(name);
			if (local != parent_scope->typedefs_.end())
			      res = local->second;
		  }
		  pending.insert(pending.end(), parent->interface_types().begin(),
				 parent->interface_types().end());
	    }
      }

      if (!res) {
	      // Try the imports.
	    NetScope*import_scope = find_import(des, name);
	    if (import_scope)
		  res = import_scope->find_typedef(des, name);
      }

      if (!res && up_==0 && type_==CLASS) {
	    ivl_assert(*this, class_def_);

	    NetScope*def_parent = class_def_->definition_scope();
	    res = def_parent->find_typedef(des, name);
      }

	// Try looking up for the typedef.
      if (!res && up_!=0 && type_!=MODULE) {
	    res = up_->find_typedef(des, name);
      }

	// Try the compilation unit.
      if (!res && unit_ != 0 && this != unit_) {
	    res = unit_->find_typedef(des, name);
      }

      typedef_search_cache_[name] = res;
      return res;
}

netclass_t*NetScope::find_class(const Design*des, perm_string name)
{
      map<perm_string,netclass_t*>::const_iterator cache_it = class_search_cache_.find(name);
      if (cache_it != class_search_cache_.end())
	    return cache_it->second;

      struct class_search_guard_t {
	    explicit class_search_guard_t(std::set<perm_string>&active, perm_string key)
	    : active_(active), key_(key), owner_(active_.insert(key_).second) { }
	    ~class_search_guard_t()
	    {
		  if (owner_)
			active_.erase(key_);
	    }
	    bool owner() const { return owner_; }
	  private:
	    std::set<perm_string>&active_;
	    perm_string key_;
	    bool owner_;
      } search_guard(class_search_active_, name);

      if (!search_guard.owner())
	    return 0;

	// Special case: The scope itself is the class that we are
	// looking for. This may happen for example when elaborating
	// methods within the class.
      if (type_==CLASS && class_def_) {
	    if (name_==hname_t(name) || class_def_->get_name() == name) {
		  class_search_cache_[name] = class_def_;
		  return class_def_;
	    }
      }

	// Look for the class directly within this scope.
      map<perm_string,netclass_t*>::const_iterator cur = classes_.find(name);
      if (cur != classes_.end()) {
	    class_search_cache_[name] = cur->second;
	    return cur->second;
      }

	// A class-typed parameter/type-parameter can also be used as a class name.
      ivl_type_t param_type = 0;
      (void) get_parameter(const_cast<Design*>(des), name, param_type);
      if (const netclass_t*param_class = dynamic_cast<const netclass_t*>(param_type)) {
	    class_search_cache_[name] = const_cast<netclass_t*>(param_class);
	    return const_cast<netclass_t*>(param_class);
      }

        // Try the imports.
      NetScope*import_scope = find_import(des, name);
      if (import_scope) {
            netclass_t*res = import_scope->find_class(des, name);
            class_search_cache_[name] = res;
            return res;
      }

      if (up_==0 && type_==CLASS) {
	    ivl_assert(*this, class_def_);

	    NetScope*def_parent = class_def_->definition_scope();
	    netclass_t*res = def_parent->find_class(des, name);
	    class_search_cache_[name] = res;
	    return res;
      }

	// Try looking up for the class.
      if (up_!=0 && type_!=MODULE) {
	    netclass_t*res = up_->find_class(des, name);
	    class_search_cache_[name] = res;
	    return res;
      }

	// Try the compilation unit.
      if (unit_ != 0 && this != unit_) {
	    netclass_t*res = unit_->find_class(des, name);
	    class_search_cache_[name] = res;
	    return res;
      }

	// The classes of the std package are visible everywhere without an
	// import, after everything else (IEEE 1800-2023 8.30.1, 26.7).
      if (NetScope*std_scope = des->find_package(perm_string::literal("std"))) {
	    if (std_scope != this) {
		  netclass_t*res = std_scope->find_class(des, name);
		  class_search_cache_[name] = res;
		  return res;
	    }
      }

	// Nowhere left to try...
      class_search_cache_[name] = 0;
      return 0;
}

/*
 * This method locates a child scope by name. The name is the simple
 * name of the child, no hierarchy is searched.
 */
NetScope* NetScope::child(const hname_t&name)
{
      map<hname_t,NetScope*>::iterator cur = children_.find(name);
      if (cur == children_.end())
	    return 0;
      else
	    return cur->second;
}

const NetScope* NetScope::child(const hname_t&name) const
{
      map<hname_t,NetScope*>::const_iterator cur = children_.find(name);
      if (cur == children_.end())
	    return 0;
      else
	    return cur->second;
}

/* Helper function to see if the given scope is defined in a class and if
 * so return the class scope. */
const NetScope* NetScope::get_class_scope() const
{
      const NetScope*scope = this;
      while (scope) {
	    switch(scope->type()) {
		case NetScope::CLASS:
		  return scope;
		case NetScope::TASK:
		case NetScope::FUNC:
		case NetScope::BEGIN_END:
		case NetScope::FORK_JOIN:
		  break;
		case NetScope::MODULE:
		case NetScope::GENBLOCK:
		case NetScope::PACKAGE:
		  return 0;
		default:
		  ivl_assert(*this, 0);
	    }
	    scope = scope->parent();
      }
      return scope;
}

const NetScope* NetScope::child_byname(perm_string name) const
{
      hname_t hname (name);
      map<hname_t,NetScope*>::const_iterator cur = children_.lower_bound(hname);

      if (cur == children_.end())
	    return 0;

      if (cur->first.peek_name() == name)
	    return cur->second;

      return 0;
}


bool NetScope::symbol_exists(perm_string sym)
{
      if (signals_map_.find(sym) != signals_map_.end())
            return true;
      if (parameters.find(sym) != parameters.end())
            return true;
      if (genvars_.find(sym) != genvars_.end())
            return true;
      if (classes_.find(sym) != classes_.end())
          return true;
      if (typedefs_.find(sym) != typedefs_.end())
          return true;
      if (find_event(sym))
          return true;

      return false;
}

perm_string NetScope::local_symbol()
{
      perm_string sym;
      do {
	    ostringstream res;
	    res << "_ivl_" << (lcounter_++);
	    perm_string sym_tmp = lex_strings.make(res.str());

	      // If the name already exists, try again.
	    if (symbol_exists(sym_tmp))
		  continue;

	      // No collisions, this is the one.
	    sym = sym_tmp;
      } while (sym.nil());
      return sym;
}

void NetScope::add_tie_hi(Design*des)
{
      if (tie_hi_ == 0) {
	    NetNet*sig = new NetNet(this, lex_strings.make("_LOGIC1"),
				    NetNet::WIRE, &netvector_t::scalar_logic);
	    sig->local_flag(true);

	    tie_hi_ = new NetLogic(this, local_symbol(),
				   1, NetLogic::PULLUP, 1);
	    des->add_node(tie_hi_);

	    connect(sig->pin(0), tie_hi_->pin(0));
      }
}

void NetScope::add_tie_lo(Design*des)
{
      if (tie_lo_ == 0) {
	    NetNet*sig = new NetNet(this, lex_strings.make("_LOGIC0"),
				    NetNet::WIRE, &netvector_t::scalar_logic);
	    sig->local_flag(true);

	    tie_lo_ = new NetLogic(this, local_symbol(),
				   1, NetLogic::PULLDOWN, 1);
	    des->add_node(tie_lo_);

	    connect(sig->pin(0), tie_lo_->pin(0));
      }
}

/* M13: let lookup — search local and imported declarations before walking
   lexical parents. Continue past the design-element scope only to its
   compilation-unit scope; never cross into a containing module instance. */
PLet* NetScope::find_let(const Design*des, perm_string name,
		       unsigned lexical_pos, const NetScope**owner) const
{
      const NetScope*cur = this;
      for (;;) {
	    std::map<perm_string,PLet*>::const_iterator it
		  = cur->lets_.find(name);
	    if (it != cur->lets_.end() &&
		(lexical_pos == UINT_MAX ||
		 it->second->lexical_pos() <= lexical_pos)) {
		  *owner = cur;
		  return it->second;
	    }
	    NetScope*import_scope = const_cast<NetScope*>(cur)->find_import(des, name);
	    if (import_scope) {
		  std::map<perm_string,PLet*>::const_iterator imported
			= import_scope->lets_.find(name);
		  if (imported != import_scope->lets_.end() &&
		      (lexical_pos == UINT_MAX ||
		       imported->second->lexical_pos() <= lexical_pos)) {
			*owner = import_scope;
			return imported->second;
		  }
	    }
	    if (cur->type() == MODULE && cur->parent() &&
		cur->parent()->type() == MODULE) return 0;
	    cur = cur->parent();
	    if (cur == 0) return 0;
      }
}

/*
 * Elaborate PE in SCOPE as VPI's view of a source expression: its own
 * width, no constant folding. The source compiled already in its own
 * place, so any diagnostic this raises is swallowed and the expression
 * dropped: keeping it can never change what a design compiles to.
 */
NetExpr* elaborate_for_vpi(Design*des, NetScope*scope, PExpr*pe,
			   unsigned context_width)
{
      std::ostringstream sink;
      std::streambuf*saved = cerr.rdbuf(sink.rdbuf());
      unsigned errors = des->errors;
      PExpr::width_mode_t mode = PExpr::SIZED;
      pe->test_width(des, scope, mode);
      unsigned width = pe->expr_width();
	/* An unbased unsized fill literal takes the aggregate port width that
	   selected the physical instance-array mapping. */
      PENumber*number = dynamic_cast<PENumber*>(pe);
      if (context_width && number && number->value().is_single())
	    width = context_width;
      NetExpr*tmp = pe->elaborate_expr(des, scope, width, PExpr::NO_FLAGS);
      cerr.rdbuf(saved);
      if (des->errors != errors) {
	    des->errors = errors;
	    delete tmp;
	    return 0;
      }
      return tmp;
}

/* A simple name used as a sequence formal default refers to a named
   sequence when one is visible through the declaring scope's generate
   chain and module/package scope (IEEE 1800-2017 16.8). Do not walk out
   of the declaring module or package into the caller. */
static NetESequenceRef* elaborate_sequence_default_ref_(NetScope*scope,
							PExpr*pe)
{
      PEIdent*ident = dynamic_cast<PEIdent*>(pe);
      if (!ident) return 0;
      const pform_scoped_name_t&path = ident->path();
      if (path.package || path.name.size() != 1
	  || !path.name.front().index.empty())
	    return 0;
      perm_string name = path.name.front().name;
      for (NetScope*cur = scope; cur; ) {
	    const std::vector<perm_string>&names = cur->sequence_decls();
	    for (size_t idx = 0; idx < names.size(); idx += 1)
		  if (names[idx] == name)
			return new NetESequenceRef(cur, (unsigned)idx);
	    if (cur->type() != NetScope::GENBLOCK) break;
	    cur = cur->parent();
      }
      return 0;
}

/* True when the default is the plain constant the parameter ended up
   with, so vvp can describe it from the value alone. */
/* A declaration-side inferred intrinsic is metadata, not a live call. */
static NetExpr*elaborate_inferred_intrinsic_(PExpr*pe)
{
      const pform_scoped_name_t*path = 0;
      if (PECallFunction*call = dynamic_cast<PECallFunction*>(pe)) {
	    if (!call->get_parms().empty()) return 0;
	    path = &call->path();
      } else if (PEIdent*ident = dynamic_cast<PEIdent*>(pe)) {
	    path = &ident->path();
      } else {
	    return 0;
      }
      if (!path || path->package || path->name.size() != 1
	  || !path->name.front().index.empty())
	    return 0;
      perm_string name = path->name.front().name;
      if (name != "$inferred_clock" && name != "$inferred_disable"
	  && name != "$inferred_restart")
	    return 0;
      return new NetESFunc(name.str(), IVL_VT_BOOL, 1, 0);
}

static bool elaborate_event_default_terms_(Design*des, NetScope*scope,
					   PExpr*pe,
					   std::vector<clocking_event_term_t>&terms)
{
      std::vector<const PEEvent*> events;
      if (const PEEventList*list = dynamic_cast<const PEEventList*>(pe)) {
	    for (PEEvent*ev : list->events()) events.push_back(ev);
      } else if (const PEEvent*ev = dynamic_cast<const PEEvent*>(pe)) {
	    events.push_back(ev);
      } else {
	    NetExpr*tmp = elaborate_inferred_intrinsic_(pe);
	    if (!tmp) return false;
	    clocking_event_term_t term;
	    term.edge = 0;
	    term.named = false;
	    term.expr = tmp;
	    term.guard = 0;
	    terms.push_back(term);
	    return true;
      }
      if (events.empty()) return false;
      for (const PEEvent*ev : events) {
	    if (!ev) return false;
	    clocking_event_term_t term;
	    switch (ev->type()) {
		case PEEvent::POSEDGE: term.edge = 1; break;
		case PEEvent::NEGEDGE: term.edge = 2; break;
		case PEEvent::EDGE: term.edge = 3; break;
		case PEEvent::POSITIVE: term.edge = 4; break;
		default: term.edge = 0; break;
	    }
	    term.named = false;
	    term.expr = 0;
	    term.guard = 0;
	    if (ev->condition()) {
		  term.guard = elaborate_for_vpi(des, scope, ev->condition());
		  if (!term.guard) return false;
	    }
	    if (ev->expr())
		  term.expr = elaborate_for_vpi(des, scope, ev->expr());
	    if (!term.expr) {
		  delete term.guard;
		  return false;
	    }
	    if (term.edge == 0 && !term.guard
		&& dynamic_cast<NetEEvent*>(term.expr))
		  term.named = true;
	    terms.push_back(term);
      }
      return true;
}

static NetExpr*elaborate_named_default_ref_(NetScope*scope, PExpr*pe,
							       bool property_first,
							       int clocking_cb = -1)
{
      PEIdent*ident = dynamic_cast<PEIdent*>(pe);
      if (!ident) return 0;
      const pform_scoped_name_t&path = ident->path();
      if (path.package || path.name.size() != 1
	  || !path.name.front().index.empty())
	    return 0;
      perm_string name = path.name.front().name;
      for (NetScope*cur = scope; cur; ) {
	    if (property_first) {
	      if (cur == scope && clocking_cb >= 0) {
		unsigned nprop = cur->clocking_decl_property_count(clocking_cb);
		for (unsigned prop = 0; prop < nprop; prop += 1) {
		      const char*decl =
			    cur->clocking_decl_property_name(clocking_cb, prop);
		      if (decl && name.str() && strcmp(decl, name.str()) == 0)
			return new NetEPropertyRef(cur,
			      cur->clocking_decl_property_decl_index(clocking_cb,
								     prop));
		}
	      }
	      for (unsigned idx = 0; idx < cur->property_decl_count(); idx += 1) {
		const char*decl = cur->property_decl_name(idx);
		if (decl && name.str() && strcmp(decl, name.str()) == 0)
		      return new NetEPropertyRef(cur, idx);
	      }
	      const std::vector<perm_string>&seqs = cur->sequence_decls();
	      for (size_t idx = 0; idx < seqs.size(); idx += 1)
		if (seqs[idx] == name)
		      return new NetESequenceRef(cur, (unsigned)idx);
	    } else {
	      const std::vector<perm_string>&seqs = cur->sequence_decls();
	      for (size_t idx = 0; idx < seqs.size(); idx += 1)
		if (seqs[idx] == name)
		      return new NetESequenceRef(cur, (unsigned)idx);
	      for (unsigned idx = 0; idx < cur->property_decl_count(); idx += 1) {
		const char*decl = cur->property_decl_name(idx);
		if (decl && name.str() && strcmp(decl, name.str()) == 0)
		      return new NetEPropertyRef(cur, idx);
	      }
	    }
	    if (cur->type() != NetScope::GENBLOCK) break;
	    cur = cur->parent();
      }
      return 0;
}

static bool default_is_final_value_(const NetExpr*def, const NetExpr*val)
{
      const NetEConst*dc = dynamic_cast<const NetEConst*>(def);
      const NetEConst*vc = dynamic_cast<const NetEConst*>(val);
      if (dc && vc) {
	    const verinum&d = dc->value();
	    const verinum&v = vc->value();
	    if (dc->expr_width() != vc->expr_width()
		|| dc->has_sign() != vc->has_sign()
		|| d.is_string() != v.is_string() || d.len() != v.len())
		  return false;
	    for (unsigned idx = 0; idx < d.len(); idx += 1)
		  if (d.get(idx) != v.get(idx)) return false;
	    return true;
      }
      const NetECReal*dr = dynamic_cast<const NetECReal*>(def);
      const NetECReal*vr = dynamic_cast<const NetECReal*>(val);
      return dr && vr && dr->value().as_double() == vr->value().as_double();
}

/* A port whose formal is not simply its own name: a select, or a
   concatenation of several names (23.2.2.1). */
static PExpr* port_expression_formal_(const Module::port_t*port)
{
      if (!port || port->expr.empty()) return 0;
      if (port->expr.size() == 1) {
	    const pform_scoped_name_t&path = port->expr[0]->path();
	    if (path.size() == 1 && path.back().index.empty()
		&& path.back().name == port->name)
		  return 0;
      }
	/* The port list precedes the declarations it names, so each name is
	   looked up as if it were used after them. */
      std::list<PExpr*> parts;
      for (PEIdent*cur : port->expr) {
	    PEIdent*tmp = new PEIdent(cur->path().name, UINT_MAX);
	    tmp->set_line(*cur);
	    parts.push_back(tmp);
      }
      if (parts.size() == 1) return parts.front();
      PEConcat*cat = new PEConcat(parts);
      cat->set_line(*port->expr[0]);
      return cat;
}

void NetScope::elaborate_vpi_parameter_exprs(Design*des)
{
      if (parent() && !port_actuals.empty()) {
	    port_highconns.assign(port_actuals.size(), nullptr);
	    for (size_t idx = 0; idx < port_actuals.size(); idx += 1)
		  if (port_actuals[idx])
			port_highconns[idx] = elaborate_for_vpi(des, parent(),
							     port_actuals[idx]);
      }
	/* An interface port is a class-typed handle that elaboration has
	   bound to one interface instance. */
      if (type_ == MODULE && parent()) {
	    const std::vector<PortInfo>&ports = module_port_info();
	    for (size_t idx = 0; idx < ports.size(); idx += 1) {
		  if (ports[idx].name.nil()) continue;
		  NetNet*sig = find_signal(ports[idx].name);
		  const netclass_t*cls = sig
			? dynamic_cast<const netclass_t*>(sig->net_type()) : 0;
		  if (!cls || !cls->is_interface()
		      || sig->unpacked_dimensions() != 0)
			continue;
		  NetScope*inst = sig->resolve_interface_scope(0);
		  if (!inst) continue;
		  if (port_ifaces.empty())
			port_ifaces.assign(ports.size(),
					   std::make_pair((NetScope*)0, perm_string()));
		  port_ifaces[idx] = std::make_pair(inst, cls->interface_modport());
	    }
      }
	/* A port expression formal, elaborated where it is declared. */
      if (type_ == MODULE && parent() && module_definition()) {
	    const std::vector<Module::port_t*>&ports =
		  module_definition()->ports;
	    for (size_t idx = 0; idx < ports.size(); idx += 1) {
		  PExpr*formal = port_expression_formal_(ports[idx]);
		  if (!formal) continue;
		  if (port_lowconns.empty())
			port_lowconns.assign(ports.size(), nullptr);
		  port_lowconns[idx] = elaborate_for_vpi(des, this, formal);
	    }
      }
	/* Instance arrays declared here: their elements carry the index in
	   their names, and elaboration keeps them from the right bound to
	   the left one. Their actuals are kept on that first element. */
      for (const auto&cur : instance_arrays) {
	    auto dims = instance_array_dims.find(cur.first);
	    if (dims == instance_array_dims.end() || dims->second.empty())
		  continue;
	    const scope_vec_t&elems = cur.second;
	    if (elems.empty() || !elems.front())
		  continue;
	    vpi_inst_array_t arr;
	    arr.name = cur.first;
	    arr.left = dims->second.front().left;
	    arr.right = dims->second.front().right;
	    for (const instance_range_t&dim : dims->second)
		  arr.ranges.push_back(std::make_pair((long)dim.left, (long)dim.right));
	    arr.elements.assign(elems.rbegin(), elems.rend());
	    const std::vector<PExpr*>&actuals = elems.front()->array_actuals.empty()
		  ? elems.front()->port_actuals : elems.front()->array_actuals;
	    const std::vector<PortInfo>&ports = elems.front()->module_port_info();
	    for (size_t idx = 0; idx < actuals.size(); idx += 1) {
		  PExpr*actual = actuals[idx];
		  unsigned context_width = 0;
		  if (actual && idx < ports.size()
		      && ports[idx].type != PortType::NOT_A_PORT
		      && ports[idx].vpi_type == PortInfo::VPI_PORT
		      && ports[idx].width
		      && elems.size() <= UINT_MAX / ports[idx].width) {
			NetNet*formal = ports[idx].name.nil()
			      ? 0 : elems.front()->find_signal(ports[idx].name);
			if (formal && formal->unpacked_dimensions() == 0)
			      context_width = ports[idx].width * elems.size();
		  }
		  NetExpr*tmp = actual
			? elaborate_for_vpi(des, this, actual, context_width) : 0;
		  if (!tmp) {
			for (NetExpr*done : arr.conns) delete done;
			arr.conns.clear();
			break;
		  }
		  arr.conns.push_back(tmp);
	    }
	/* A whole actual is broadcast to every element of the array, so each
	   element's port reports that complete actual as its vpiHighConn.
	   When the actual is wider, 23.3.3.5 splits its bits across the
	   array elements: element indices advance from LSB to MSB, so each
	   element reports its own packed slice (IEEE 1800-2023 37.14
	   detail 3). */
	    if (elems.size() > 1) {
		  for (size_t idx = 0; idx < actuals.size() && idx < ports.size()
			     && idx < arr.conns.size(); idx += 1) {
			if (!actuals[idx] || !arr.conns[idx]) continue;
			if (ports[idx].type == PortType::NOT_A_PORT) continue;
			if (ports[idx].vpi_type != PortInfo::VPI_PORT) continue;
			NetNet*formal = ports[idx].name.nil()
			      ? 0 : elems.front()->find_signal(ports[idx].name);
			if (!formal || formal->unpacked_dimensions() != 0)
			      continue;
			const unsigned pwidth = ports[idx].width;
			const uint64_t ewidth = arr.conns[idx]->expr_width();
			const bool broadcast = ewidth == pwidth;
			const bool split = pwidth != 0
			      && ewidth == (uint64_t)pwidth * elems.size();
			if (!broadcast && !split) continue;
			for (size_t eidx = 0; eidx < elems.size(); eidx += 1) {
			      NetScope*elem = elems[eidx];
			      if (!elem) continue;
			      if (elem->port_highconns.size() != ports.size())
				    elem->port_highconns.resize(ports.size(), nullptr);
			      if (elem->port_highconns[idx])
				    continue;
			      if (broadcast) {
				    elem->port_highconns[idx] = elaborate_for_vpi(
					  des, this, actuals[idx]);
			      } else {
				    NetEConst*base = new NetEConst(verinum(
					  (uint64_t)eidx * pwidth, 32u));
				    elem->port_highconns[idx] = new NetESelect(
					  arr.conns[idx]->dup_expr(), base, pwidth);
			      }
			}
		  }
	    }
	    vpi_inst_arrays.push_back(arr);
      }
      for (size_t cb = 0; cb < clocking_decls_.size(); cb += 1)
	    for (size_t io = 0; io < clocking_decls_[cb].io_decls.size();
		 io += 1) {
		  clocking_io_decl_t&decl = clocking_decls_[cb].io_decls[io];
		  if (decl.alias_expr && !decl.alias_net)
			decl.alias_net = elaborate_for_vpi(des, this,
							    decl.alias_expr);
	    }
      if (type_ != TASK && type_ != FUNC) {
	    for (map<perm_string,param_expr_t>::iterator cur = parameters.begin()
		       ; cur != parameters.end() ; ++cur) {
		  param_expr_t&ref = cur->second;
		  if (!ref.default_expr || ref.type_flag || ref.is_array_param
		      || ref.is_assoc_param || ref.is_annotatable || !ref.val)
			continue;
		  NetExpr*tmp = elaborate_for_vpi(des, this, ref.default_expr);
		  if (tmp && default_is_final_value_(tmp, ref.val)) {
			delete tmp;
			tmp = 0;
		  }
		  ref.default_net = tmp;
	    }
	    for (defparam_t&cur : defparams_kept)
		  cur.rhs_net = elaborate_for_vpi(des, this, cur.rhs);
	    for (size_t idx = 0; idx < sequence_decl_formal_defaults_.size();
		 idx += 1)
		  for (size_t formal = 0;
		       formal < sequence_decl_formal_defaults_[idx].size();
		       formal += 1) {
		    PExpr*pe = sequence_decl_formal_defaults_[idx][formal];
		    if (!pe) continue;
		    int kind = formal < sequence_decl_formal_kinds_[idx].size()
			  ? sequence_decl_formal_kinds_[idx][formal] : 0;
	    NetExpr*tmp = kind == 2
			  ? elaborate_sequence_default_ref_(this, pe) : 0;
	    std::vector<clocking_event_term_t> terms;
	    if (!tmp && kind == 3
		&& elaborate_event_default_terms_(des, this, pe, terms)) {
		  set_sequence_decl_formal_event_terms(idx, (unsigned)formal, terms);
		  delete tmp;
		  continue;
	    }
	    if (!tmp) tmp = elaborate_inferred_intrinsic_(pe);
	    if (!tmp) tmp = elaborate_for_vpi(des, this, pe);
	    sequence_decl_formal_default_nets_[idx][formal] = tmp;
	  }
	    for (size_t idx = 0; idx < property_decl_formal_defaults_.size();
		 idx += 1)
		  for (size_t formal = 0;
		       formal < property_decl_formal_defaults_[idx].size();
		       formal += 1) {
		    PExpr*pe = property_decl_formal_defaults_[idx][formal];
	    if (!pe) continue;
	    int kind = formal < property_decl_formal_kinds_[idx].size()
			  ? property_decl_formal_kinds_[idx][formal] : 0;
	    NetExpr*tmp = 0;
	    int owner_cb = property_decl_clocking_owner(idx);
	    if (kind == 2)
		  tmp = elaborate_named_default_ref_(this, pe, true,
						     owner_cb);
	    else if (kind == 3)
		  tmp = elaborate_named_default_ref_(this, pe, false,
						     owner_cb);
	    std::vector<clocking_event_term_t> terms;
	    if (!tmp && kind == 4) {
		  bool evok = elaborate_event_default_terms_(des, this, pe, terms);
		  if (evok) {
		    set_property_decl_formal_event_terms(idx, (unsigned)formal, terms);
		    continue;
		  }
	    }
	    if (!tmp) tmp = elaborate_inferred_intrinsic_(pe);
	    if (!tmp) tmp = elaborate_for_vpi(des, this, pe);
	    if (tmp) property_decl_formal_default_nets_[idx][formal] = tmp;
	  }
      }
      for (map<hname_t,NetScope*>::const_iterator cur = children_.begin()
		 ; cur != children_.end() ; ++cur)
	    cur->second->elaborate_vpi_parameter_exprs(des);
}
