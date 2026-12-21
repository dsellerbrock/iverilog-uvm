/*
 * Copyright (c) 2012-2025 Stephen Williams (steve@icarus.com)
 * Copyright CERN 2013 Stephen Williams (steve@icarus.com)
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

# include  <cstdarg>
# include  "pform.h"
# include  "compiler.h"
# include  "PPackage.h"
# include  "PClass.h"
# include  "parse_misc.h"
# include  "parse_api.h"
# include  "pform_types.h"
# include  <map>
# include  <sstream>
# include  "ivl_assert.h"

using namespace std;

/*
 * This is a list of packages in the order that they were defined.
 */
vector<PPackage*> pform_packages;

/*
 * This allows us to easily check for name collisions.
 */
static map<perm_string,PPackage*> packages_by_name;

static PPackage*pform_cur_package = 0;

/* The standard built-in package is not parsed from source, but its class
 * types need a package scope so std::type references remain distinct from
 * names shadowed in the user's lexical scope. */
/* The user's source named the std package (std::..., package std). */
static bool builtin_std_referenced_ = false;

PPackage* pform_peek_builtin_std_package()
{
      map<perm_string,PPackage*>::const_iterator found =
            packages_by_name.find(perm_string::literal("std"));
      return found == packages_by_name.end() ? 0 : found->second;
}

void pform_drop_unused_builtin_std(bool classes_used)
{
      const perm_string package_name = perm_string::literal("std");
      map<perm_string,PPackage*>::iterator found =
            packages_by_name.find(package_name);
      if (classes_used || found == packages_by_name.end())
            return;

      PPackage*std_pkg = found->second;
      for (map<perm_string,PClass*>::iterator cur = std_pkg->classes.begin()
                 ; cur != std_pkg->classes.end() ; ++ cur) {
            std_pkg->typedefs.erase(cur->first);
            std_pkg->local_symbols.erase(cur->first);
      }
      std_pkg->classes.clear();
      std_pkg->classes_lexical.clear();

      if (builtin_std_referenced_)
            return;
      packages_by_name.erase(found);
      for (vector<PPackage*>::iterator cur = pform_packages.begin()
                 ; cur != pform_packages.end() ; ++ cur) {
            if (*cur == std_pkg) {
                  pform_packages.erase(cur);
                  break;
            }
      }
}

PPackage* pform_builtin_std_package(bool reference)
{
      if (reference)
            builtin_std_referenced_ = true;
      const perm_string package_name = perm_string::literal("std");
      map<perm_string,PPackage*>::const_iterator found =
            packages_by_name.find(package_name);
      if (found != packages_by_name.end())
            return found->second;

      PPackage* package = new PPackage(package_name, nullptr);
      static const char* const builtin_types[] = {
            "semaphore", "mailbox", "process"
      };
      for (const char* builtin_name : builtin_types) {
            perm_string name = lex_strings.make(builtin_name);
            typedef_t* type = new typedef_t(name);
            type->set_data_type(new type_parameter_t(name));
            package->typedefs[name] = type;
      }

      packages_by_name[package_name] = package;
      pform_packages.push_back(package);
      return package;
}

void pform_start_package_declaration(const struct vlltype&loc, const char*name,
				     LexicalScope::lifetime_t lifetime)
{
      ivl_assert(loc, pform_cur_package == 0);

      perm_string use_name = lex_strings.make(name);
      if (use_name == perm_string::literal("std"))
	    pform_builtin_std_package();
      PPackage*pkg_scope = pform_push_package_scope(loc, use_name, lifetime);
      FILE_NAME(pkg_scope, loc);
      pkg_scope->library = libmap_file_library(loc.text);
      pkg_scope->cell = use_name;
      pform_cur_package = pkg_scope;
}

void pform_end_package_declaration(const struct vlltype&loc)
{
      ivl_assert(loc, pform_cur_package);
      perm_string use_name = pform_cur_package->pscope_name();
      perm_string library = pform_cur_package->library;
      perm_string lex_name = use_name;

      map<perm_string,PPackage*>::iterator test = packages_by_name.find(use_name);
      bool duplicate = false;
      if (test != packages_by_name.end()) {
	    PPackage*other = test->second;
	    if (!other->library.nil() && !library.nil()
		&& other->library != library) {
		  perm_string other_key = libmap_cell_key(other->library, use_name);
		  if (!libmap_sources_parsed && libmap_before(library, other->library)
		      && packages_by_name.find(other_key) == packages_by_name.end()) {
			packages_by_name.erase(test);
			other->pscope_rename(other_key);
			packages_by_name[other_key] = other;
		  } else {
			lex_name = libmap_cell_key(library, use_name);
			pform_cur_package->pscope_rename(lex_name);
		  }
	    } else {
		  duplicate = true;
	    }
      }
      if (duplicate) {
	    ostringstream msg;
	    msg << "error: Package " << use_name << " was already declared here: "
		<< test->second->get_fileline() << ends;
	    VLerror(loc, "%s", msg.str().c_str());
      }


      packages_by_name[lex_name] = pform_cur_package;
      pform_packages.push_back(pform_cur_package);
      pform_cur_package = 0;
      pform_pop_scope();
}

PPackage *pform_find_potential_import(const struct vlltype&loc, LexicalScope*scope,
				      perm_string name, bool tf_call, bool make_explicit)
{
      ivl_assert(loc, scope);

      PPackage *found_pkg = nullptr;
      for (auto search_pkg : scope->potential_imports) {
	    PPackage *decl_pkg = pform_package_importable(search_pkg, name);
	    if (!decl_pkg)
		  continue;

	    if (found_pkg && found_pkg != decl_pkg && make_explicit) {
		  cerr << loc.get_fileline() << ": error: "
			  "Ambiguous use of '" << name << "'. "
			  "It is exported by both '"
			<< found_pkg->pscope_name()
			<< "' and by '"
			<< search_pkg->pscope_name()
			<< "'." << endl;
		  error_count++;
		  continue;
	    }

	    found_pkg = decl_pkg;
	    if (make_explicit) {
		  if (tf_call)
			scope->possible_imports[name] = found_pkg;
		  else {
			scope->explicit_imports[name] = found_pkg;
			scope->explicit_imports_from[name].insert(search_pkg);
		  }
	    }
      }

      return found_pkg;
}

PPackage *pform_package_importable(PPackage *pkg, perm_string name)
{
	if (pkg->local_symbols.find(name) != pkg->local_symbols.end() ||
	    pkg->lets.find(name) != pkg->lets.end())
		  return pkg;

	auto import_pkg = pkg->explicit_imports.find(name);
	if (import_pkg == pkg->explicit_imports.end())
		return nullptr;

	auto import_pkgs = pkg->explicit_imports_from.find(name);
	if (import_pkgs == pkg->explicit_imports_from.end())
		return nullptr;

	for (const auto &exp : pkg->exports) {
		  // *::* will match all imports, P::* will match all imports
		  // from a package and P::ID will match a specific identifier
		  // from a package.
		if ((!exp.pkg || import_pkgs->second.find(exp.pkg) !=
		     import_pkgs->second.end()) &&
		    (exp.name.nil() || exp.name == name))
			return import_pkg->second;
	}

	return nullptr;
}

/*
 * Do the import early, during processing. This requires that the
 * package is declared in pform ahead of time (it is) and that we can
 * simply transfer definitions to the current scope (we can).
 */
void pform_package_import(const struct vlltype&loc, PPackage*pkg, const char*ident)
{
      LexicalScope*scope = pform_peek_scope();

      // L41: an import statement is illegal directly within a class scope
      // (IEEE 1800-2017/2023 A.1.8/A.2.1.3, footnote: "It shall be illegal
      // to have an import statement directly within a class scope"). The
      // grammar's class_item list has no package_import_declaration
      // alternative, so this used to reach here only via bison's generic
      // syntax-error recovery on the bare `import' keyword -- a bare
      // "syntax error" plus "Invalid class item.", after which recovery
      // resynchronizes mid-declaration and emits several misleading
      // follow-on errors (e.g. "<pkg> doesn't name a type") that blame
      // unrelated later lines instead of naming the actual illegal
      // construct. That path is now closed off earlier in the grammar
      // (class_item gained a package_import_declaration alternative that
      // routes here instead of derailing the parse); this check is what
      // makes that alternative a hard rejection rather than a silent
      // accept. This check is scoped narrowly to the class-body case: a
      // method's own scope (function/task) is NOT a PClass even though
      // its parent is one, so this check does not fire there. Whether
      // Icarus's function/task-body import support itself is complete is
      // a SEPARATE, untouched question -- do not read this comment as a
      // claim that it works; a quick probe during this fix found
      // `import pkg::*;' anywhere inside an ordinary (non-class)
      // function body already fails with a plain syntax error,
      // independent of this change. Not investigated or fixed here; see
      // DISCOVERED_DEBT.md.
      // Commercial simulators accept such an import and make the package
      // names visible in the class; -gcommercial-unsafe does the same.
      if (dynamic_cast<const PClass*>(scope) && !gn_commercial_unsafe_flag) {
	    cerr << loc.get_fileline() << ": error: An import statement is "
		    "illegal directly within a class scope (IEEE "
		    "1800-2017/2023 A.1.8/A.2.1.3)." << endl;
	    error_count += 1;
	    return;
      }

      LexicalScope::import_position_t import_pos;
      import_pos.file = filename_strings.make(loc.text ? loc.text : "");
      import_pos.line = (unsigned)loc.first_line;
      import_pos.lexical_pos = loc.lexical_pos;
      if (ident) {
	    perm_string use_ident = lex_strings.make(ident);

	      // Check that the requested symbol is available. A package can also
	      // re-export a checker imported from another package; it is not in
	      // the generic import cache until this checker-specific lookup.
	    PPackage *pkg_decl = pform_package_importable(pkg, use_ident);
	    if (!pkg_decl) {
		  vector<Module*>modules;
		  vector<PPackage*>owners;
		  size_t count = pform_package_checker_candidates(pkg, use_ident,
								  modules, owners);
		  if (count == 1)
			pkg_decl = owners.front();
		  else if (count > 1) {
			cerr << loc.get_fileline() << ": error: Ambiguous use of '"
			     << use_ident << "'. It is exported by both '"
			     << owners.front()->pscope_name() << "' and by '"
			     << owners.back()->pscope_name() << "'." << endl;
			error_count += 1;
			return;
		  }
	    }
	    if (!pkg_decl) {
		  cerr << loc.get_fileline() << ": error: "
			  "'" << use_ident << "' is not exported by '"
		       << pkg->pscope_name() << "'." << endl;
		  error_count += 1;
		  return;
	    }
	    pform_check_programwide_ref(loc, pkg_decl, use_ident);

	      // Check for conflict with local symbol.
	    auto cur_sym = scope->local_symbols.find(use_ident);
	    if (cur_sym != scope->local_symbols.end()) {
		  cerr << loc.get_fileline() << ": error: "
			  "'" << use_ident << "' has already been declared "
			  "in this scope." << endl;
		  cerr << cur_sym->second->get_fileline() << ":      : "
			  "It was declared here as "
		       << cur_sym->second->symbol_type() << "." << endl;
		  error_count += 1;
		  return;
	    }

	      // Check for conflict with previous import.
	    map<perm_string,PPackage*>::const_iterator cur_pkg
		  = scope->explicit_imports.find(use_ident);
	    if (cur_pkg != scope->explicit_imports.end()) {
		  if (cur_pkg->second != pkg_decl) {
			cerr << loc.get_fileline() << ": error: "
				"'" << use_ident << "' has already been "
				"imported into this scope from package '"
			     << cur_pkg->second->pscope_name() << "'." << endl;
			error_count += 1;
		  }
	    }

	    scope->explicit_imports[use_ident] = pkg_decl;
	    scope->explicit_imports_from[use_ident].insert(pkg);
	    if (scope->explicit_import_positions.find(use_ident)
		== scope->explicit_import_positions.end())
		  scope->explicit_import_positions[use_ident] = import_pos;
	    scope->wildcard_pin_used.insert(use_ident);

      } else {
	    list<PPackage*>::const_iterator cur_pkg
		  = find(scope->potential_imports.begin(),
                         scope->potential_imports.end(),
                         pkg);
	    if (cur_pkg == scope->potential_imports.end()) {
		  scope->potential_imports.push_back(pkg);
		  scope->potential_import_positions[pkg] = import_pos;
	    }
      }
}

static bool pform_package_exportable(const struct vlltype &loc, PPackage *pkg,
				     const perm_string &ident)
{
      auto import_pkg = pform_cur_package->explicit_imports_from.find(ident);
      if (import_pkg != pform_cur_package->explicit_imports_from.end()) {
	    auto &pkg_list = import_pkg->second;
	    if (pkg_list.find(pkg) != pkg_list.end())
		  return true;
      }

      if (pform_cur_package->local_symbols.find(ident) == pform_cur_package->local_symbols.end()) {
	    if (PPackage*src = pform_find_potential_import(loc, pform_cur_package,
							   ident, false, true)) {
		    // An export is a genuine USE of the wildcard import:
		    // pin it and mark it used, so a LATER local
		    // declaration of the same name takes the
		    // "already imported into this scope" hard error in
		    // add_local_symbol instead of silently coexisting
		    // (IEEE 1800-2017 26.6, ivtest sv_export_fail5).
		  pform_cur_package->explicit_imports[ident] = src;
		  pform_cur_package->explicit_imports_from[ident].insert(pkg);
		  pform_cur_package->wildcard_pin_used.insert(ident);
		  return true;
	    }
      }

      cerr << loc.get_fileline() << ": error: "
	      "`" << ident << "` has not been imported from "
	   << pkg->pscope_name() << "." << endl;
      error_count++;

      return false;
}

void pform_package_export(const struct vlltype &loc, PPackage *pkg, const char *ident)
{
      ivl_assert(loc, pform_cur_package);

      perm_string use_ident;
      if (ident) {
	    use_ident = lex_strings.make(ident);
	    if (!pform_package_exportable(loc, pkg, use_ident))
		  return;
      }
      pform_cur_package->exports.push_back(PPackage::export_t{pkg, use_ident});
}

PExpr* pform_package_ident(const struct vlltype&loc,
			   PPackage*pkg, const pform_name_t*ident_name)
{
      ivl_assert(loc, ident_name);
      if (!ident_name->empty())
	    pform_check_programwide_ref(loc, pkg, ident_name->front().name);
      PEIdent*tmp = new PEIdent(pkg, *ident_name, loc.lexical_pos);
      FILE_NAME(tmp, loc);
      return tmp;
}

typedef_t* pform_test_type_identifier(PPackage*pkg, const char*txt)
{
      perm_string use_name = lex_strings.make(txt);
      LexicalScope::typedef_map_t::const_iterator cur;

      cur = pkg->typedefs.find(use_name);
      if (cur != pkg->typedefs.end()) {
	      /* A std:: name that is a class written in SystemVerilog. */
	    if (pkg->classes.find(use_name) != pkg->classes.end()
		&& pkg->pscope_name() == perm_string::literal("std"))
		  pform_builtin_std_used();
	    return cur->second;
      }

      return 0;
}

/*
 * The lexor uses this function to know if the identifier names the
 * package. It will call this a PACKAGE_IDENTIFIER token in that case,
 * instead of a generic IDENTIFIER.
 */
PPackage* pform_test_package_identifier(const char*pkg_name)
{
      perm_string use_name = lex_strings.make(pkg_name);
      if (use_name == perm_string::literal("std"))
	    return pform_builtin_std_package();

      map<perm_string,PPackage*>::const_iterator pcur = packages_by_name.find(use_name);
      if (pcur == packages_by_name.end())
	    return 0;

      assert(pcur->second);
      return pcur->second;
}

/* Only a scoped prefix may name the package currently being parsed. It is
 * not in packages_by_name until endpackage, and nearer lexical symbols must
 * retain their ordinary identifier/type classification. */
PPackage* pform_test_active_package_identifier(const char*pkg_name)
{
      if (!pform_cur_package) return 0;
      perm_string use_name = lex_strings.make(pkg_name);
      if (pform_cur_package->pscope_name() != use_name) return 0;

      for (LexicalScope*scope = pform_peek_scope(); scope;
	   scope = scope->parent_scope()) {
	    if (scope->typedefs.count(use_name) || scope->wires.count(use_name) ||
		scope->explicit_imports.count(use_name) ||
		scope->local_symbols.count(use_name))
		  return 0;
	    if (PScopeExtra*scopex = dynamic_cast<PScopeExtra*>(scope))
		  if (scopex->classes.count(use_name)) return 0;
	    if (PClass*cls = dynamic_cast<PClass*>(scope))
		  if (cls->type && cls->type->properties.count(use_name)) return 0;
	    for (PPackage*import_pkg : scope->potential_imports)
		  if (pform_package_importable(import_pkg, use_name)) return 0;
	    if (scope == pform_cur_package) return pform_cur_package;
      }
      return 0;
}
