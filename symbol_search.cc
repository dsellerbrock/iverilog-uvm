/*
 * Copyright (c) 2003-2024 Stephen Williams (steve@icarus.com)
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

# include  "netlist.h"
# include  "netclass.h"
# include  "netparray.h"
# include  "netmisc.h"
# include  "compiler.h"
# include  "Module.h"
# include  "PConfig.h"
# include  "PGenerate.h"
# include  "PPackage.h"
# include  "PExpr.h"
# include  "PClass.h"
# include  "PTask.h"
# include  "PWire.h"
# include  "pform_types.h"
# include  "ivl_assert.h"

# include  <set>
# include  <sstream>

using namespace std;

// The cache key must be the CONTENT of the query, never the address of
// the AST path object: PExpr nodes are created and deleted during
// elaboration, so a later node can reuse a freed node's address and a
// pointer-keyed cache then returns a stale, unrelated result (observed
// as `obj.predict(...)` resolving to a neighboring `obj.get_access`).
// Component names are interned perm_strings, so equal text implies
// equal pointer and a vector of them is a stable value key. Paths that
// carry index expressions are not cached at all -- their results embed
// expression pointers whose lifetime the cache cannot guarantee.
struct symbol_search_cache_key_t {
      const NetScope*scope;
      bool prefix_scope;
      std::vector<perm_string> path_names;

      bool operator<(const symbol_search_cache_key_t&that) const
      {
	    if (scope != that.scope)
		  return scope < that.scope;
	    if (prefix_scope != that.prefix_scope)
		  return prefix_scope < that.prefix_scope;
	    return path_names < that.path_names;
      }
};

static std::map<symbol_search_cache_key_t,symbol_search_results>
      symbol_search_cache_;

static bool symbol_search_quiet_flag = false;

bool symbol_search_quiet_mode(bool quiet)
{
      bool old = symbol_search_quiet_flag;
      symbol_search_quiet_flag = quiet;
      return old;
}

// See the declaration in netmisc.h: NetScope::set_signal_alias() /
// restore_signal_alias() call this so a transient name rebinding
// (IEEE 1800-2017 7.12.4 array-manipulation-method iterator names)
// cannot leave a stale cached resolution behind for the next query
// under the same (scope, name) pair. Aliasing is rare relative to
// ordinary elaboration, so an unconditional full clear is cheap and
// always correct -- no need to reason about which cache entries an
// alias could have touched.
void symbol_search_cache_clear()
{
      symbol_search_cache_.clear();
}

static perm_string enclosing_package_name_(const NetScope*scope)
{
      for (; scope; scope = scope->parent()) {
	    if (scope->type() == NetScope::PACKAGE)
		  return scope->is_unit() ? perm_string() : scope->basename();

	    if (scope->type() == NetScope::MODULE) {
		  // Checker instances have a hierarchical parent, but their
		  // source uses the definition's lexical scope.
		  const Module*def = scope->module_definition();
		  if (def && def->is_checker) {
			for (const LexicalScope*parent = def->parent_scope();
			     parent; parent = parent->parent_scope()) {
			      if (const PPackage*pkg = dynamic_cast<const PPackage*>(parent))
				    return pkg->parent_scope() ? pkg->pscope_name() : perm_string();
			}
		  }
		  break;
	    }
      }
      return perm_string();
}

void check_package_unit_value(Design*des, const LineInfo&loc,
			      const NetScope*use_scope,
			      const symbol_search_results&binding)
{
      if (binding.path_head.empty()
	  || (!binding.net && !binding.par_val && !binding.eve))
	    return;
      check_package_unit_value(des, loc, use_scope, binding.scope,
			       binding.path_head.back().name);
}

bool report_package_unit_value(const LineInfo&loc,
				      perm_string package, perm_string name)
{
      /* A checker body or a property expression can be elaborated more
	 than once for one source reference. Report each reference once,
	 like check_package_unit_subroutine_call() does, so the diagnostic
	 count follows the source and not the elaboration count. */
      static set<string> reported;
      ostringstream key;
      key << loc.get_fileline() << '\x1f' << name << '\x1f' << package;
      if (!reported.insert(key.str()).second)
	    return false;

      // IEEE 1800-2017/2023 26.2. The binding survives in both modes so
      // callers can continue elaborating with the actual value.
      cerr << loc.get_fileline()
	   << (gn_commercial_unsafe_flag ? ": warning: " : ": error: ")
	   << "Package `" << package << "' refers to compilation-unit value `"
	   << name << "' (IEEE 1800-2017/2023 26.2)." << endl;
      return true;
}

void check_package_unit_value(Design*des, const LineInfo&loc,
			      const NetScope*use_scope,
			      const NetScope*def_scope, perm_string name)
{
      if (!def_scope || !def_scope->is_unit())
	    return;

      perm_string package = enclosing_package_name_(use_scope);
      if (package.nil())
	    return;

      if (report_package_unit_value(loc, package, name)
	  && !gn_commercial_unsafe_flag)
	    des->errors += 1;
}

void check_package_unit_subroutine_call(Design*des, const LineInfo&loc,
					const NetScope*caller,
					const NetScope*callee, bool&reported)
{
      const NetScope*declaration_scope = callee->parent();
      if (reported || !declaration_scope || !declaration_scope->is_unit())
	    return;

      perm_string package = enclosing_package_name_(caller);
      if (package.nil())
	    return;

      // IEEE 1800-2017/2023 26.2. Report once even if the source call is
      // elaborated in several specializations or let expansions. Keep the
      // selected binding.
      static set<string> reported_sources;
      ostringstream key;
      key << loc.get_fileline() << '\x1f' << callee->basename()
          << '\x1f' << package;
      if (!reported_sources.insert(key.str()).second) {
            reported = true;
            return;
      }
      reported = true;

      cerr << loc.get_fileline()
	   << (gn_commercial_unsafe_flag ? ": warning: " : ": error: ")
	   << "Package `" << package << "' calls compilation-unit subroutine `"
	   << callee->basename() << "' (IEEE 1800-2017/2023 26.2)." << endl;
      if (!gn_commercial_unsafe_flag)
	    des->errors += 1;
}

void check_package_unit_let(Design*des, const LineInfo&loc,
				   const NetScope*use_scope,
				   perm_string name)
{
      perm_string package = enclosing_package_name_(use_scope);
      if (package.nil())
	    return;

      // Report once per source reference even when a let is declared once
      // and expanded at several use sites.
      static set<string> reported;
      ostringstream key;
      key << loc.get_fileline() << '\x1f' << name << '\x1f' << package;
      if (!reported.insert(key.str()).second)
	    return;

      cerr << loc.get_fileline()
	   << (gn_commercial_unsafe_flag ? ": warning: " : ": error: ")
	   << "Package `" << package << "' refers to compilation-unit let `"
	   << name << "' (IEEE 1800-2017/2023 26.2)." << endl;
      if (!gn_commercial_unsafe_flag)
	    des->errors += 1;
}

void check_package_unit_class_qualifier(Design*des, const LineInfo&loc,
				       const NetScope*use_scope,
				       const NetScope*owner,
				       perm_string name, bool&reported)
{
      if (reported || !owner || !owner->is_unit())
	    return;

      perm_string package = enclosing_package_name_(use_scope);
      if (package.nil())
	    return;

      reported = true;
      cerr << loc.get_fileline()
	   << (gn_commercial_unsafe_flag ? ": warning: " : ": error: ")
	   << "Package `" << package << "' refers to compilation-unit type `"
	   << name << "' as a class qualifier (IEEE 1800-2017/2023 26.2)."
	   << endl;
      if (!gn_commercial_unsafe_flag)
	    des->errors += 1;
}

void check_package_unit_class_qualifier(Design*des, const LineInfo&loc,
				       const NetScope*use_scope,
				       const symbol_search_results&binding,
				       bool&reported)
{
      if (binding.class_qualifier_owner && !binding.path_head.empty())
	    check_package_unit_class_qualifier(des, loc, use_scope,
		  binding.class_qualifier_owner, binding.path_head.front().name,
		  reported);
}

/* find_typedef() and find_class() intentionally search out through lexical
 * parents.  That is useful for a type-name query, but it is too broad for the
 * per-scope fallback below: while resolving the first component of `a.m', a
 * class named `a' in $unit must not be selected while the ordinary lexical
 * search still has an enclosing block/function-local variable named `a' to
 * visit.  Only accept a type at the scope that owns its declaration (or at a
 * derived class scope where a base-class typedef is inherited).  Imports are
 * entered through symbol_search()'s existing find_import() transition, so
 * they reach their owning package without preempting intervening values.
 */
static bool prefix_typedef_is_local_(NetScope*scope, const NetScope*owner)
{
      if (owner == scope)
            return true;

      if (!owner || scope->type() != NetScope::CLASS)
            return false;

      const netclass_t*cls = scope->class_def();
      for (const netclass_t*super = cls ? cls->get_super() : 0;
           super; super = super->get_super()) {
            if (super->class_scope() == owner)
                  return true;
      }

      return false;
}

static bool prefix_class_is_local_(Design*des, NetScope*scope,
				   netclass_t*cls, perm_string name,
				   const NetScope*&owner)
{
      ivl_assert(*scope, cls);

      /* A class-valued parameter is declared in the current scope even when
       * its actual class type was defined elsewhere. */
      ivl_type_t parameter_type = nullptr;
      (void) scope->get_parameter(des, name, parameter_type);
      if (parameter_type == cls) {
            owner = scope;
            return true;
      }

      owner = cls->definition_scope();
      if (scope->type() == NetScope::CLASS) {
            const netclass_t*containing = scope->class_def();
            if (containing == cls)
                  return true;
            for (const netclass_t*super = containing
                       ? containing->get_super() : 0;
                 super; super = super->get_super()) {
                  if (super == cls)
                        return true;
            }
      }

      return owner == scope;
}

static const netclass_t* resolve_prefix_class_type_(Design*des,
						    NetScope*scope,
						    perm_string name,
						    const NetScope*&owner)
{
      if (!gn_system_verilog() || !scope)
	    return nullptr;

      if (typedef_t*td = scope->find_typedef(des, name)) {
	    /* Do not let an outward-searching type query jump ahead of the
	       ordinary value lookup performed one lexical scope at a time. */
	    const NetScope*typedef_owner = scope->find_typedef_scope(des, td, false);
	    if (!prefix_typedef_is_local_(scope, typedef_owner))
		  return nullptr;

	    const data_type_t*declared_type = td->get_data_type();

	    /* The parser installs a same-name class_type_t typedef for a class
	       declaration.  Preserve that direct-class path, including forward
	       declarations whose typedef has not elaborated a usable type yet. */
	    if (const class_type_t*class_pf =
		  dynamic_cast<const class_type_t*>(declared_type)) {
		  if (class_pf->name == name) {
			if (netclass_t*cls = scope->find_class(des, name)) {
			      owner = cls->definition_scope();
			      return cls;
			}
		  }
	    }

	    ivl_type_t td_type = td->elaborate_type(des, scope);
	    td_type = specialize_bare_class_at_concrete_use(
		  des, scope, declared_type, td_type, true);
	    if (const netclass_t*cls = dynamic_cast<const netclass_t*>(td_type)) {
		  owner = typedef_owner;
		  return cls;
	    }

	    /* A concrete non-class typedef hides any outer class with the same
	       spelling.  Only a null (early/forward) typedef may recover through
	       the class table below. */
	    if (td_type)
		  return nullptr;
      }

      if (netclass_t*cls = scope->find_class(des, name)) {
	    if (prefix_class_is_local_(des, scope, cls, name, owner))
		  return cls;
      }

      return nullptr;
}

/*
 * Search for the hierarchical name. The path may have multiple components. If
 * that's the case, then recursively pull the path apart until we find the
 * first item in the path, look that up, and work our way up. In most cases,
 * the path will be a string of scopes, with an object at the end. But if we
 * find an object before the end, then the tail will have to be figured out by
 * the initial caller.
 */

bool symbol_search(const LineInfo*li, Design*des, NetScope*scope,
		   pform_name_t path, unsigned lexical_pos,
		   struct symbol_search_results*res,
		   NetScope*start_scope, bool prefix_scope)
{
      assert(scope);

      if (debug_elaborate) {
	    cerr << li->get_fileline() << ": symbol_search: "
		 << "scope: " << scope_path(scope) << endl;
	    cerr << li->get_fileline() << ": symbol_search: "
		 << "path: " << path << endl;
	    if (start_scope)
		  cerr << li->get_fileline() << ": symbol_search: "
		       << "start_scope: " << scope_path(start_scope) << endl;
      }

      assert(li);
      ivl_assert(*li, ! path.empty());
      name_component_t path_tail = path.back();
      path.pop_back();
      if (path.empty())
	    res->class_qualifier_owner = nullptr;

      // If this is a recursive call, then we need to know that so
      // that we can enable the search for scopes. Set the
      // recurse_flag to true if this is a recurse.
      if (start_scope==0)
	    start_scope = scope;

      // If there are components ahead of the tail, symbol_search
      // recursively. Ideally, the result is a scope that we search
      // for the tail key, but there are other special cases as well.
      if (! path.empty()) {
	    bool flag = symbol_search(li, des, scope, path, lexical_pos,
				      res, start_scope, prefix_scope);
	    if (! flag)
		  return false;

	    // The prefix is found to be something besides a scope. Put the
	    // tail into the path_tail of the result, and return success. The
	    // caller needs to deal with that tail bit. Note that the
	    // path_tail is a single item, but we might have been called
	    // recursively, so the complete tail will be built up as we unwind.
	    if (res->is_found() && !res->is_scope()) {
		  if (!path_tail.empty())
			res->path_tail.push_back(path_tail);
		  return true;
	    }

	    // The prefix is found to be a scope, so switch to that
	    // scope, set the hier_path to turn off upwards searches,
	    // and continue our search for the tail.
	    if (res->is_scope()) {
		  scope = res->scope;
		  prefix_scope = true;

		  if (!pform_configs.empty()
		      && config_check_parameter_scope(des, li, scope)) {
			res->scope_index_error = true;
			return false;
		  }

		  if (debug_scopes || debug_elaborate) {
			cerr << li->get_fileline() << ": symbol_search: "
			     << "Prefix scope " << scope_path(scope) << endl;
		  }

		  // 6.21 permits static locals inside automatic tasks/functions.
		  // Intermediate named scopes have no variable lifetime of their own.
		  ivl_lifetime_t lifetime = IVL_VLT_INHERITED;
		  bool child_scope = false;
		  if (NetNet*net = scope->find_signal(path_tail.name))
			lifetime = net->lifetime_override();
		  else if (PWire*wire = scope->find_signal_placeholder(path_tail.name))
			lifetime = wire->lifetime_override();
		  else if (NetEvent*event = scope->find_event(path_tail.name))
			lifetime = event->lifetime_override();
		  else
			child_scope = scope->child_byname(path_tail.name);
		  bool automatic_item = lifetime == IVL_VLT_AUTOMATIC
			|| (lifetime == IVL_VLT_INHERITED && scope->is_auto());
		  if (automatic_item && !child_scope
		      && !symbol_search_quiet_flag) {
			cerr << li->get_fileline() << ": error: Hierarchical "
			      "reference to automatically allocated item "
			      "`" << path_tail.name << "' in path `" << path << "'" << endl;
			des->errors += 1;
		  }

	    } else {
		  // Prefix is present, but is NOT a scope. Fail! Actually, this
		  // should not happen, since this is the "not found" case, and we
		  // should have returned already.
		  ivl_assert(*li, 0);
		  return false;
	    }
      }

      bool passed_module_boundary = false;

      // At this point, we've stripped right-most components until the search
      // found the scope part of the path, or there is no scope part of the
      // path. For example, if the path in was s1.s2.x, we found the scope
      // s1.s2, res->is_scope() is true, and path_tail is x. We look for x
      // now. The preceeding code set prefix_scope=true to ease our test below.
      //
      // If the input was x (without prefixes) then we don't know if x is a
      // scope or item. In this case, res->is_found() is false and we may need
      // to scan upwards to find the scope or item.
      while (scope) {
	    if (debug_scopes || debug_elaborate) {
		  cerr << li->get_fileline() << ": symbol_search: "
		       << "Looking for " << path_tail
		       << " in scope " << scope_path(scope)
		       << " prefix_scope=" << prefix_scope << endl;
	    }
            if (scope->genvar_tmp.str() && path_tail.name == scope->genvar_tmp)
                  return false;

	    // These items cannot be seen outside the bounding module where
	    // the search starts. But we continue searching up because scope
	    // names can match. For example:
	    //
	    //    module top;
	    //        int not_ok;
	    //        dut foo(...);
	    //    endmodule
	    //    module dut;
	    //        ... not_ok; // <-- Should NOT match.
	    //        ... top.not_ok; // Matches.
	    //    endmodule
	    if (!passed_module_boundary) {
		  // Special case `super` keyword. Return the `this` object, but
		  // with the type of the base class.
		  if (path_tail.name == perm_string::literal(SUPER_TOKEN)) {
			// Find 'this' by walking up the scope hierarchy.
			// In task scopes 'this' lives in the parent class scope,
			// not the task scope itself.  Walk up through TASK/FUNC/BEGIN
			// scopes but stop at module/package boundaries.
			NetNet *net = nullptr;
			for (NetScope *cur = scope; cur; cur = cur->parent()) {
			      if (cur->type() == NetScope::MODULE
				  || cur->type() == NetScope::PACKAGE)
				    break;
			      if (NetNet *found = cur->find_signal(
					perm_string::literal(THIS_TOKEN))) {
				    net = found;
				    break;
			      }
			}
			if (net) {
			      const netclass_t *class_type = dynamic_cast<const netclass_t*>(net->net_type());
			      path.push_back(path_tail);
			      res->scope = scope;
			      res->net = net;
			      res->type = class_type->get_super();
			      res->path_head = path;
			      return true;
			}
			return false;
		  }

		  if (NetNet*net = scope->find_signal(path_tail.name)) {
		    /* IEEE 1800-2017/2023 13.5.3 evaluates a default argument in
		     * the scope containing its subroutine declaration. If that scope
		     * declares the same name as a formal, resolve the declaration-scope
		     * name first. Keep the formal as a fallback when the containing
		     * scope has no such name, as existing subroutine defaults may use
		     * an earlier formal. Restrict this lookup rule to the unqualified
		     * root name while elaborating a default expression. */
		    if (pform_default_argument_context && path.empty()
			&& !prefix_scope
			&& (scope->type() == NetScope::FUNC
			    || scope->type() == NetScope::TASK)
			&& net->port_type() != NetNet::NOT_A_PORT
			&& scope->parent()) {
			  pform_name_t declaration_path;
			  declaration_path.push_back(path_tail);
			  symbol_search_results declaration_result;
			  bool old_default_context = pform_default_argument_context;
			  pform_default_argument_context = false;
			  bool declaration_found = symbol_search(
				li, des, scope->parent(), declaration_path,
				lexical_pos, &declaration_result, start_scope, false);
			  pform_default_argument_context = old_default_context;
			  if (declaration_found && declaration_result.is_found()) {
				*res = declaration_result;
				return true;
			  }
		    }
			if (prefix_scope || (net->lexical_pos() <= lexical_pos)
			    || gn_commercial_unsafe_flag) {
			  if (!prefix_scope && net->lexical_pos() > lexical_pos
			      && gn_commercial_unsafe_flag
			      && !symbol_search_quiet_flag) {
			    static set<string> reported;
			    ostringstream key;
			    key << li->get_fileline() << '\x1f' << path_tail.name;
			    if (reported.insert(key.str()).second) {
			      cerr << li->get_fileline()
				   << ": warning: Unable to bind wire/reg/memory `"
				   << path_tail.name << "' in `"
				   << scope_path(scope) << "'" << endl;
			      cerr << net->get_fileline() << ":      : "
				   << "A symbol with that name was declared here. "
				   << "Check for declaration after use "
				   << "(accepted under -gcommercial-unsafe)." << endl;
			    }
			  }
			  path.push_back(path_tail);
			  res->scope = scope;
			  res->net = net;
			  res->type = net->net_type();
			  res->path_head = path;
			  return true;
			} else if (!res->decl_after_use) {
			      res->decl_after_use = net;
			}
		  }

		    // Some constructors elaborate without a synthetic hidden "this"
		    // signal but still have a class-typed return signal that can act
		    // as the implicit object handle. Support direct `this` lookups in
		    // those scopes the same way class-property rewrites already do.
		  if (path_tail.name == perm_string::literal(THIS_TOKEN)
		      && !prefix_scope) {
			NetScope*scope_method = find_method_containing_scope(*li, start_scope);
			if (scope_method && scope_method->type() == NetScope::FUNC) {
			      if (NetNet*this_net = find_implicit_this_handle(des, scope_method)) {
				    path.push_back(path_tail);
				    res->scope = scope_method;
				    res->net = this_net;
				    res->type = this_net->net_type();
				    res->path_head = path;
				    return true;
			      }
			}
		  }

		  if (NetEvent*eve = scope->find_event(path_tail.name)) {
			if (prefix_scope || (eve->lexical_pos() <= lexical_pos)) {
			      path.push_back(path_tail);
			      res->scope = scope;
		      res->eve = eve->canonical_event();
			      res->path_head = path;
			      return true;
			} else if (!res->decl_after_use) {
			      res->decl_after_use = eve;
			}
		  }

		    // Class named events are stored in the class scope event list,
		    // but inherited class events are not found by NetScope::find_event.
		    // Search the superclass chain so derived methods can resolve
		    // members like a protected base-class event "m_event".
		  if (!prefix_scope && scope->type() == NetScope::CLASS) {
			const netclass_t*clsnet = scope->class_def();
			for (const netclass_t*sup = clsnet ? clsnet->get_super() : 0;
			     sup ; sup = sup->get_super()) {
			      const NetScope*sup_scope_c = sup->class_scope();
			      NetScope*sup_scope = const_cast<NetScope*>(sup_scope_c);
			      if (!sup_scope)
				    continue;
			      if (NetEvent*eve = sup_scope->find_event(path_tail.name)) {
				    path.push_back(path_tail);
				    res->scope = sup_scope;
				    res->eve = eve;
				    res->path_head = path;
				    return true;
			      }
			}
		  }

		  if (const NetExpr*par = scope->get_parameter(des, path_tail.name, res->type)) {
			if (prefix_scope || (scope->get_parameter_lexical_pos(path_tail.name) <= lexical_pos)) {
			      path.push_back(path_tail);
			      res->scope = scope;
			      res->par_val = par;
			      res->path_head = path;
			      return true;
			} else if (!res->decl_after_use) {
			      res->decl_after_use = par;
			}
		  }

		    // A value parameter declared in a base class is inherited in the
		    // same way as an enum literal or typedef (IEEE 1800-2017/2023
		    // 8.13). NetScope::get_parameter() is deliberately local to one
		    // scope, so an unqualified reference in a derived method needs the
		    // specialized superclass walk here. Search nearest-first after the
		    // current class so ordinary shadowing remains unchanged.
		  if (scope->type() == NetScope::CLASS) {
			const netclass_t*clsnet = scope->class_def();
			for (const netclass_t*sup = clsnet ? clsnet->get_super() : 0;
			     sup ; sup = sup->get_super()) {
			      NetScope*sup_scope =
				    const_cast<NetScope*>(sup->class_scope());
			      if (!sup_scope)
				    continue;

			      ivl_type_t parameter_type = nullptr;
			      const NetExpr*inherited = sup_scope->get_parameter(
				    des, path_tail.name, parameter_type);
			      if (!inherited)
				    continue;

			      path.push_back(path_tail);
			      res->scope = sup_scope;
			      res->par_val = inherited;
			      res->type = parameter_type
				    ? parameter_type : inherited->net_type();
			      res->path_head = path;
			      return true;
			}
		  }

		    // Interface classes inherit parameters along their extends graph,
		    // not the ordinary class superclass chain. Implementing classes
		    // do not inherit the interface's declarations (8.26.3).
		  if (scope->type() == NetScope::CLASS) {
			const netclass_t*cls = scope->class_def();
			const PClass*pclass = scope->class_pform();
			if (cls && cls->is_interface_class()
			    && (!pclass || pclass->typedefs.find(path_tail.name)
				== pclass->typedefs.end())) {
			      vector<const netclass_t*> pending(cls->interface_types());
			      set<const netclass_t*> seen;
			      while (!pending.empty()) {
				    const netclass_t*parent = pending.back();
				    pending.pop_back();
				    if (!parent || !seen.insert(parent).second)
					  continue;
				    NetScope*parent_scope = const_cast<NetScope*>(
					  parent->class_scope());
				    if (!parent_scope)
					  continue;
				    ivl_type_t parameter_type = nullptr;
				    const NetExpr*inherited = parent_scope->get_parameter(
					  des, path_tail.name, parameter_type);
				    if (inherited) {
					  path.push_back(path_tail);
					  res->scope = parent_scope;
					  res->par_val = inherited;
					  res->type = parameter_type
						? parameter_type : inherited->net_type();
					  res->path_head = path;
					  return true;
				    }
				    const PClass*parent_pclass = parent_scope->class_pform();
				    if (parent_pclass && parent_pclass->typedefs.find(path_tail.name)
					  != parent_pclass->typedefs.end())
					  continue;
				    pending.insert(pending.end(), parent->interface_types().begin(),
						   parent->interface_types().end());
			      }
			}
		  }

		    // Enum literals declared in a base class are inherited class
		    // members (IEEE 1800-2017 8.3). Definitions::enumeration_expr()
		    // is intentionally local to one scope, so walk the superclass
		    // chain here after the current class's ordinary parameter/enum
		    // lookup. This also covers out-of-block derived methods whose
		    // unqualified literal is resolved through their class scope.
		  if (scope->type() == NetScope::CLASS) {
			const netclass_t*clsnet = scope->class_def();
			for (const netclass_t*sup = clsnet ? clsnet->get_super() : 0;
			     sup ; sup = sup->get_super()) {
			      NetScope*sup_scope = const_cast<NetScope*>(sup->class_scope());
			      if (!sup_scope)
				    continue;
			      const NetExpr*enum_lit =
				    sup_scope->enumeration_expr(path_tail.name);
			      if (!enum_lit)
				    continue;

			      path.push_back(path_tail);
			      res->scope = sup_scope;
			      res->par_val = enum_lit;
			      res->type = enum_lit->net_type();
			      res->path_head = path;
			      return true;
			}
		  }

		    // Extern class methods may elaborate under package scope rather
		    // than nested below the CLASS scope. In that case, use the
		    // method's implicit "this" (or constructor return handle) to
		    // resolve unqualified class properties.
		  if (!prefix_scope && scope->type() == NetScope::FUNC
		      && path_tail.index.empty()) {
			const PFunction*scope_pfunc = scope->func_pform();
			bool class_method_ctx = false;
			if (scope_pfunc && scope_pfunc->method_of())
			      class_method_ctx = true;
			if (scope->basename() == perm_string::literal("new")
			    || scope->basename() == perm_string::literal("new@"))
			      class_method_ctx = true;

			if (class_method_ctx) {
			      NetNet*this_net = find_implicit_this_handle(des, scope);
			      if (this_net == 0) {
				    if (PWire*this_pw = scope->find_signal_placeholder(
						perm_string::literal(THIS_TOKEN))) {
					  this_net = this_pw->elaborate_sig(des, scope);
				    }
			      }
			      if (this_net == 0 && scope_pfunc && scope_pfunc->method_of()) {
				    ivl_type_t this_type =
					  scope_pfunc->method_of()->elaborate_type_raw(des, scope);
				    if (const netclass_t*cls_this =
					    dynamic_cast<const netclass_t*>(this_type)) {
					  NetNet*synth_this = new NetNet(scope,
							perm_string::literal(THIS_TOKEN),
							NetNet::REG, cls_this);
					  synth_this->set_line(*li);
					  this_net = synth_this;
				    }
			      }

			      const netclass_t*clsnet = this_net
					? dynamic_cast<const netclass_t*>(this_net->net_type())
					: 0;
			      int pidx = clsnet
				    ? const_cast<netclass_t*>(clsnet)->ensure_property_decl(des, path_tail.name)
				    : -1;
			      if (pidx >= 0 && this_net) {
				    res->net = this_net;
				    res->scope = scope;
				    res->path_head = path;
				    res->path_head.push_back(name_component_t(
						perm_string::literal(THIS_TOKEN)));
				    res->path_tail.push_front(path_tail);
				    res->type = clsnet;
				    return true;
			      }
			}
		  }

		    // Static items are just normal signals and are found above.
		  if (scope->type() == NetScope::CLASS) {
			const netclass_t *clsnet = scope->class_def();
			int pidx = clsnet
			      ? const_cast<netclass_t*>(clsnet)->ensure_property_decl(des, path_tail.name)
			      : -1;
			if (pidx >= 0) {
			      /* A nested class has lexical access to static members of its
			       * containing class, but there is no implicit outer `this'
			       * (IEEE 1800-2017/2023 8.23). Static properties were found as
			       * class-scope signals above. Do not resolve a non-static
			       * containing-class property against the nested class's `this'. */
			      NetScope *scope_method = find_method_containing_scope(*li, start_scope);
			      NetNet *method_handle = scope_method
				    ? find_implicit_this_handle(des, scope_method) : nullptr;
			      const netclass_t *this_class = method_handle
				    ? dynamic_cast<const netclass_t*>(method_handle->net_type()) : nullptr;
			      if (this_class && this_class != clsnet
				  && !clsnet->get_prop_qual(pidx).test_static()) {
				    if (!symbol_search_quiet_flag) {
					  cerr << li->get_fileline() << ": error: Nested class cannot access non-static containing-class property `"
					       << path_tail.name << "' without an explicit object handle (IEEE 1800-2017/2023 8.23)." << endl;
					  des->errors += 1;
				    }
				    return false;
			      }
			      // This is a class property being accessed in a
				      // class method. Return `this` for the net and the
				      // property name for the path tail.
			      if (scope_method) {
			      res->net = find_implicit_this_handle(des, scope_method);
			      // SV compile-progress: if property found in class
			      // definition but "this" handle is not available, try
			      // alternative resolution strategies.
			      if (res->net == 0) {
				    // Try finding static property signal directly.
				    NetNet*sprop = clsnet->find_static_property(path_tail.name);
				    if (sprop) {
					  path.push_back(path_tail);
					  res->scope = scope;
					  res->net = sprop;
					  res->type = sprop->net_type();
					  res->path_head = path;
					  return true;
				    }
				    // Try elaborating the "this" signal from the
				    // method scope placeholder (covers extern
				    // constructors that haven't had sig elaborated).
				    PWire*this_pw = scope_method->find_signal_placeholder(
					  perm_string::literal(THIS_TOKEN));
				    if (this_pw) {
					  NetNet*this_net = this_pw->elaborate_sig(des, scope_method);
					  if (this_net)
						res->net = this_net;
				    }
				    // Also try parent scope's constructors for the
				    // "this" signal when the current method scope
				    // does not have one.
				    if (res->net == 0) {
					  NetNet*this_try = scope->find_signal(
						perm_string::literal(THIS_TOKEN));
					  if (this_try)
						res->net = this_try;
				    }
				    // SV compile-progress fallback: if the property
				    // is definitely in the class definition but we
				    // still cannot find a "this" handle, create a
				    // synthetic placeholder signal in the method
				    // scope to represent "this".
				    if (res->net == 0 && gn_system_verilog()) {
					  NetNet*synth_this = new NetNet(scope_method,
						perm_string::literal(THIS_TOKEN),
						NetNet::REG, clsnet);
					  synth_this->set_line(*li);
					  res->net = synth_this;
				    }
			      }
				      if (res->net == 0)
					    continue;
				      res->scope = scope;
				      res->path_head = path;
				      res->path_head.push_back(name_component_t(perm_string::literal(THIS_TOKEN)));
				      res->path_tail.push_front(path_tail);
				      res->type = clsnet;
				      return true;
			      }
				}
		  }

		    // Finally check the rare case of a signal that hasn't
		    // been elaborated yet.
		  if (PWire*wire = scope->find_signal_placeholder(path_tail.name)) {
			if (prefix_scope || (wire->lexical_pos() <= lexical_pos)) {
			      NetNet*net = wire->elaborate_sig(des, scope);
			      if (!net)
				    return false;
			      path.push_back(path_tail);
			      res->scope = scope;
			      res->net = net;
			      res->type = net->net_type();
			      res->path_head = path;
			      return true;
			}
		  }

		    // SV compile-progress: allow class type names (including
		    // typedef aliases to class types) to act as prefix scopes in
		    // paths such as alias_t::static_obj.member. The parser stores
		    // both "." and "::" chains in the same name list, so this
		    // fallback intentionally keys off class-type lookup only after
		    // normal object lookup fails.
		  if (path_tail.index.empty()) {
			const NetScope*owner = nullptr;
			if (const netclass_t*cls = resolve_prefix_class_type_(
				    des, scope, path_tail.name, owner)) {
			      NetScope*cls_scope =
				    const_cast<NetScope*>(cls->class_scope());
			      if (cls_scope) {
				    if (path.empty())
					  res->class_qualifier_owner = owner;
				    path.push_back(path_tail);
				    res->scope = cls_scope;
				    res->path_head = path;
				    return true;
			      }
			}
		  }

		  if (LineInfo*genvar = scope->find_genvar(path_tail.name)) {
			if (!symbol_search_quiet_flag) {
			      cerr << li->get_fileline() << ": error: Genvar `"
				   << path_tail.name
				   << "' cannot be referenced outside a loop generate scheme "
				   << (gn_system_verilog()
				       ? "(IEEE 1800 clause 27.4)." : ".") << endl;
			      des->errors += 1;
			}
			res->genvar_outside_loop = true;
			return false;
		  }
	    }

	    // Could not find an object. Maybe this is a child scope name? If
	    // so, evaluate the path components to find the exact scope this
	    // refers to. This item might be:
	    //     <scope>.s
	    //     <scope>.s[n]
	    // etc. The scope->child_byname tests if the name exists, and if
	    // it does, the eval_path_component() evaluates any [n]
	    // expressions to constants to generate an hname_t object for a
	    // more complete scope name search. Note that the index
	    // expressions for scope names must be constant.
	    if (const NetScope*scope_rep = scope->child_byname(path_tail.name)) {
		  bool flag = false;
		  /* IEEE 1800-2017/2023 23.6: a variable cannot select an
		   * interface-instance array element even when its value folds away
		   * (`idx * 0'), so resolve the index in a constant context. Keep the
		   * nonstandard run-time dispatch extension available under
		   * -gcommercial-unsafe, and keep quiet lookup probes unchanged. */
		  bool need_const = gn_system_verilog()
			&& !gn_commercial_unsafe_flag
			&& scope_rep->is_interface();
		  hname_t path_item = eval_path_component(des, start_scope, path_tail,
						 flag, false, need_const);
		  if (flag) {
			res->scope_index_error = true;
			return false;
		  } else if (NetScope*chld = scope->child(path_item)) {
		    /* IEEE 1800-2017/2023 27.6: an unnamed generate block has no
		     * name usable in a source hierarchical name. genblk<n> exists
		     * only for external interfaces (VPI), so a source path may
		     * not descend through it. */
		  if (chld->unnamed_generate() && gn_system_verilog()
		      && !symbol_search_quiet_flag) {
			/* One source reference can be elaborated more than once;
			 * report each reference once (same pattern as the
			 * package/unit checks above). */
			static set<string> reported;
			ostringstream key;
			key << li->get_fileline() << '\x1f' << path_tail.name;
			if (!reported.insert(key.str()).second) {
			      res->scope_index_error = true;
			      return false;
			}
			cerr << li->get_fileline() << ": error: `"
			     << path_tail.name
			     << "' names an unnamed generate block and cannot be"
				" used in a hierarchical name (IEEE 1800-2017/2023 "
				"27.6)." << endl;
			des->errors += 1;
			res->scope_index_error = true;
			return false;
		  }
			path.push_back(path_tail);
			res->scope = chld;
			res->path_head = path;
			return true;
		  } else if (!path_tail.index.empty()) {
			if (!symbol_search_quiet_flag) {
			      cerr << li->get_fileline() << ": error: Scope index for `"
				   << path_tail.name << "' is out of range." << endl;
			      des->errors += 1;
			}
			res->scope_index_error = true;
			return false;
		  }
	    }

	    // 8.13: inherited methods are members of this class and take
	    // precedence over functions in its enclosing package or unit.
	    if (scope->type() == NetScope::CLASS && path_tail.index.empty()) {
		  const netclass_t*cls = scope->class_def();
		  NetScope*method = cls ? cls->method_from_name(path_tail.name) : 0;
		  const PTaskFunc*definition = method ? method->func_pform() : 0;
		  if (method && !definition)
			definition = method->task_pform();
		  // 8.18: local methods are not visible in subclasses.
		  if (definition && definition->method_qualifiers().test_local())
			method = 0;
		  if (method && (method->type() == NetScope::FUNC
			     || method->type() == NetScope::TASK)) {
			// An implicit receiver is unavailable in a static method (8.10).
			if (definition && !definition->method_qualifiers().test_static()
			    && !prefix_scope) {
			      for (NetScope*caller = start_scope; caller && caller != scope;
				   caller = caller->parent()) {
				    const PTaskFunc*proc = caller->func_pform();
				    if (!proc) proc = caller->task_pform();
				    if (proc && proc->method_qualifiers().test_static()) {
					  if (!symbol_search_quiet_flag) {
						cerr << li->get_fileline()
						     << ": error: Static method cannot call inherited non-static method `"
						     << path_tail.name << "' without an object." << endl;
						des->errors += 1;
					  }
					  break;
				    }
			      }
			}
			path.push_back(path_tail);
			res->scope = method;
			res->path_head = path;
			return true;
		  }
	    }

	    // Don't scan up if we are searching within a prefixed scope.
	    if (prefix_scope)
		  break;

	    // Imports are not visible through hierachical names
	    if (NetScope*import_scope = scope->find_import(des, path_tail.name)) {
		  scope = import_scope;
		  continue;
	    }

	    // Special case: We can match the module name of a parent
	    // module. That means if the current scope is a module of type
	    // "mod", then "mod" matches the current scope. This is fairly
	    // obscure, but looks like this:
	    //
	    //  module foo;
	    //    reg x;
	    //    ... foo.x; // This matches x in myself.
	    //  endmodule
	    //
	    // This feature recurses, so code in subscopes of foo can refer to
	    // foo by the name "foo" as well. In general, anything within
	    // "foo" can use the name "foo" to reference it.
	    if (scope->type()==NetScope::MODULE && scope->module_name()==path_tail.name) {
		  path.push_back(path_tail);
		  res->scope = scope;
		  res->path_head = path;
		  return true;
	    }

	    // If there is no prefix, then we are free to scan upwards looking
	    // for a scope name. Note that only scopes can be searched for up
	    // past module boundaries. To handle that, set a flag to indicate
	    // that we passed a module boundary on the way up.
	    if (scope->type() == NetScope::MODULE && !scope->nested_module()) {
		  const Module*module = scope->module_definition();
		  const PPackage*package = module && module->is_checker
			? dynamic_cast<const PPackage*>(module->parent_scope()) : nullptr;
		  NetScope*package_scope = package
			? des->find_package(package->pscope_name()) : nullptr;
		  if (package_scope) {
			// A package-declared checker resolves free names in its
			// declaration package, not in the module where it is used.
			scope = package_scope;
			passed_module_boundary = false;
			continue;
		  }
		  passed_module_boundary = true;
	    }

	    scope = scope->parent();

	    // Last chance - try the compilation unit. Note that modules may
	    // reference nets/variables in the compilation unit, even if they
	    // cannot reference variables in containing scope.
	    //
	    //    int ok = 1;
	    //    module top;
	    //        int not_ok = 2;
	    //        dut foo();
	    //    endmodule
	    //
	    //    module dut;
	    //        ... = ok; // This reference is OK
	    //        ... = not_ok; // This reference is NOT OK.
	    //    endmodule
	    if (scope == 0 && start_scope != 0) {
		  scope = start_scope->unit();
		  start_scope = 0;
		  passed_module_boundary = false;
	    }
      }


      // Last chance: this is a single name, so it might be the name
      // of a root scope. Ask the design if this is a root
      // scope. This is only possible if there is no prefix.
      if (prefix_scope==false) {
	    hname_t path_item (path_tail.name);
	    scope = des->find_scope(path_item);
	    if (scope) {
		  path.push_back(path_tail);
		  res->scope = scope;
		  res->path_head = path;
		  return true;
	    }

	    // Also try as a package scope. Self-references like pkg::Y inside
	    // pkg_b parse as hierarchical when the package isn't yet registered
	    // at lex time. Resolve them here so cross-package constants work.
	    NetScope*pkg_scope = des->find_package(path_tail.name);
	    if (pkg_scope) {
		  path.push_back(path_tail);
		  res->scope = pkg_scope;
		  res->path_head = path;
		  return true;
	    }
      }

      return false;
}

static void check_checker_temporal_use_(const LineInfo*li, Design*des,
					const symbol_search_results&result)
{
      if (symbol_search_quiet_flag) return;
      NetNet*net = result.net;
      if (!net) return;
      if (net->scope()->claim_checker_unbounded_use(net->name())) {
	    cerr << li->get_fileline() << ": error: unbounded actual `$' for checker "
		 << "formal `" << net->name() << "' is only allowed when the formal "
		 << "is used as a sequence delay bound (IEEE 1800-2017/2023 17.3)."
		 << endl;
	    des->errors += 1;
	    return;
      }
      if (!net->scope()->claim_checker_temporal_use(net->name())) return;
      cerr << li->get_fileline() << ": sorry: temporal actual of checker formal `"
	   << net->name() << "' is not supported in this context." << endl;
      des->errors += 1;
}

bool symbol_search(const LineInfo *li, Design *des, NetScope *scope,
		   const pform_scoped_name_t &path, unsigned lexical_pos,
		   struct symbol_search_results *res)
{
      NetScope *search_scope = path.lookup_scope ? path.lookup_scope : scope;
      if (!path.lookup_scope && !path.package && path.sva_lookup_scope) {
	    if (auto*pkg = dynamic_cast<PPackage*>(path.sva_lookup_scope)) {
		  search_scope = pkg->parent_scope()
			? des->find_package(pkg->pscope_name()) : scope->unit();
	    } else {
		  for (; search_scope; search_scope = search_scope->parent())
			if (search_scope->module_definition() == path.sva_lookup_scope
			    || search_scope->generate_definition() == path.sva_lookup_scope)
			      break;
	    }
	    if (!search_scope) return false;
      }
      bool prefix_scope = false;
      bool config_ref = !pform_configs.empty()
	    && config_note_parameter_search(li, scope, path);
      symbol_search_cache_key_t cache_key;
      bool use_cache = (lexical_pos == UINT_MAX
			&& !pform_default_argument_context
			&& !config_ref);

      if (path.package) {
	    search_scope = des->find_package(path.package->pscope_name());
	    if (!search_scope)
		  return false;
	      // A package-qualified name can be forward-referenced, but $unit:: is
	      // only a disambiguator for the compilation-unit scope. It does not
	      // make later compilation-unit declarations visible (IEEE 1800-2017
	      // 3.12.1). The compilation unit is the only PPackage without a
	      // lexical parent, so let its lookup use the ordinary lexical-position
	      // checks below while retaining prefix-scope behavior for packages.
	    prefix_scope = path.package->parent_scope() != nullptr;
      } else if (!path.name.empty() && path.name.front().sva_scope) {
	    search_scope = sva_lexical_scope(scope, path.name.front().sva_scope);
	    if (!search_scope) return false;
      }

      for (list<name_component_t>::const_iterator cur = path.name.begin()
		 ; use_cache && cur != path.name.end() ; ++cur) {
	    if (! cur->index.empty())
		  use_cache = false;
      }

      if (use_cache) {
	    cache_key.scope = search_scope;
	    cache_key.prefix_scope = prefix_scope;
	    cache_key.path_names.reserve(path.name.size());
	    for (list<name_component_t>::const_iterator cur = path.name.begin()
		       ; cur != path.name.end() ; ++cur)
		  cache_key.path_names.push_back(cur->name);

	    std::map<symbol_search_cache_key_t,symbol_search_results>::const_iterator cached =
		  symbol_search_cache_.find(cache_key);
	    if (cached != symbol_search_cache_.end()) {
		  *res = cached->second;
		  check_checker_temporal_use_(li, des, *res);
		  return res->is_found();
	    }
      }

      bool found = symbol_search(li, des, search_scope, path.name, lexical_pos,
				 res, search_scope, prefix_scope);

	// IEEE 1800-2017 26.6: a package may re-export a name it
	// imported, and the name is then reachable through the
	// EXPORTING package -- `export inner::D;' in `outer' makes
	// `outer::D' legal even though D is declared in `inner'.
	//
	// The exports were recorded at parse time (PPackage::exports)
	// and never consulted again, so the qualified lookup only ever
	// saw `outer's own declarations and the reference failed to
	// bind. Retry it in the package the name is exported FROM.
	//
	// The exports list is the gate: a plain `import inner::D;'
	// without the matching export does NOT make `outer::D' legal,
	// so consulting the import map alone would over-accept.
      if (!found && path.package && !path.name.empty()) {
	    perm_string want = path.name.front().name;
	    for (std::vector<PPackage::export_t>::const_iterator ex
		       = path.package->exports.begin()
		       ; ex != path.package->exports.end() ; ++ex) {
		    // A NAMED export (`export inner::D;') only covers
		    // that one name.
		  if (!ex->name.nil() && ex->name != want)
			continue;

		  PPackage*src = ex->pkg;
		  if (!src) {
			  // `export *::*': whatever this package
			  // imported under that name, if anything.
			auto imp = path.package->explicit_imports.find(want);
			if (imp == path.package->explicit_imports.end())
			      continue;
			src = imp->second;
		  }
		  if (src == path.package)
			continue;

		  NetScope*src_scope = des->find_package(src->pscope_name());
		  if (!src_scope)
			continue;

		  if (symbol_search(li, des, src_scope, path.name,
				    lexical_pos, res, src_scope, true)) {
			found = true;
			break;
		  }
	    }
      }

      if (found) {
	    check_checker_temporal_use_(li, des, *res);
	    if (use_cache) symbol_search_cache_[cache_key] = *res;
      }
      return found;
}
