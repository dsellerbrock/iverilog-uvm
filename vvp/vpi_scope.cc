/*
 * Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)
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

# include  "compile.h"
# include  "codes.h"
# include  "vvp_vpi_callback.h"
# include  "vpi_priv.h"
# include  "class_type.h"
# include  "udp.h"
# include  "symbols.h"
# include  "statistics.h"
# include  "schedule.h"
# include  "vthread.h"
# include  "vvp_net_sig.h"
# include  "vvp_island.h"
# include  "config.h"
# include  "coverage_hash.h"
# include  <algorithm>
# include  <deque>
# include  <limits>
# include  <list>
# include  <map>
# include  <memory>
# include  <set>
# include  <utility>
# include  <unordered_map>
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  <vector>
# include  <cerrno>
# include  <climits>
# include  <cstring>
# include  <cstdlib>
# include  <cassert>
# include  <fcntl.h>
# include  <sys/stat.h>
# include  <unistd.h>
#if defined(_WIN32)
# ifndef NOMINMAX
#  define NOMINMAX
# endif
# include  <windows.h>
#endif
# include  "ivl_alloc.h"
# include  "array_common.h"
# include  "array.h"

#define IEEE_vpiFsmStateCoverage 761
#define IEEE_vpiStatementCoverage 762
#define IEEE_vpiToggleCoverage 763

#ifndef vpiProcess
# define vpiProcess 99
#endif

using namespace std;

static vector<vpiHandle> vpip_root_table;
static vector<vpiHandle> class_definitions;

namespace {

struct toggle_owner {
      bool collecting = true;
      bool unavailable = false;
      list<vvp_toggle_point> points;
};

static unique_ptr<map<__vpiScope*, toggle_owner>> toggle_inventory;
static bool toggle_coverage_requested = false;

static bool is_toggle_owner(const __vpiScope*scope)
{
      int type = scope->get_type_code();
      return type == vpiModule || type == vpiInterface || type == vpiProgram;
}

static bool is_toggle_design_scope(const __vpiScope*scope)
{
      int type = scope->get_type_code();
      return type != vpiPackage && type != vpiClassTypespec;
}

static string coverage_identity_field_(const string&value)
{
      return to_string(value.size()) + ':' + value;
}

static string toggle_point_identity_(__vpiScope*owner, vpiHandle item)
{
      const char*raw = owner ? owner->vpi_get_str(vpiFullName) : nullptr;
      string instance = raw ? raw : "";
      raw = owner ? owner->coverage_definition_key() : nullptr;
      string definition = raw ? raw : "";
      raw = item ? ::vpi_get_str(vpiFullName, item) : nullptr;
      string declaration = raw ? raw : "";
      return coverage_identity_field_(instance) + coverage_identity_field_(definition)
           + coverage_identity_field_(declaration);
}

static bool inventory_toggle_array_point(__vpiArray*array, toggle_owner&entry,
					 __vpiScope*owner)
{
      bool supported_kind = array->nets
	  || array->value_kind == __vpiArray::ARRAY_VALUE_VEC4
	  || array->value_kind == __vpiArray::ARRAY_VALUE_INTEGRAL;
      if (!supported_kind || (array->automatic_storage && array->nets)) {
	    entry.unavailable = true;
	    return false;
      }
      unsigned count = array->get_size();
      unsigned width = array->get_word_size();
      if (!count || !width || count > UINT_MAX / width) {
	    entry.unavailable = true;
	    return false;
      }
      entry.points.emplace_back(count * width, entry.collecting);
      auto&point = entry.points.back();
      point.snapshot_identity = toggle_point_identity_(owner, array);
      point.snapshot_word_width = width;
      point.snapshot_word_count = count;
      array->attach_toggle_point(&point);
      if (!array->automatic_storage)
	    for (unsigned addr = 0; addr < count; addr += 1)
		  array->sample_toggle_word_(addr, nullptr);
      return true;
}

static bool inventory_toggle_signal_point(__vpiSignal*signal,
					       toggle_owner&entry,
					       __vpiScope*owner)
{
      if (signal->aggregate_struct_net) {
	    bool any = false;
	    for (vpiHandle child : signal->aggregate_children) {
		  if (auto*child_sig = dynamic_cast<__vpiSignal*>(child)) {
			if (child_sig->aggregate_struct_net) {
			      if (inventory_toggle_signal_point(child_sig, entry, owner))
				    any = true;
			} else if (child_sig->width() && child_sig->node
				   && child_sig->node->fil) {
			      entry.points.emplace_back(child_sig->width(),
							entry.collecting);
			      auto&point = entry.points.back();
			      point.snapshot_identity = toggle_point_identity_(owner, child_sig);
			      point.snapshot_word_width = child_sig->width();
			      point.snapshot_word_count = 1;
			      child_sig->toggle_point = &point;
			      child_sig->node->fil->attach_toggle_point(point);
			      any = true;
			} else {
			      entry.unavailable = true;
			}
		  } else if (auto*child_arr = dynamic_cast<__vpiArray*>(child)) {
			if (inventory_toggle_array_point(child_arr, entry, owner))
			      any = true;
			else
			      entry.unavailable = true;
		  } else {
			entry.unavailable = true;
		  }
	    }
	    return any;
      }
      if (!signal->toggle_coverage_declaration)
	    return false;
      if (signal->automatic_storage) {
	    auto*auto_fil = dynamic_cast<automatic_signal_base*>(
		  signal->node ? signal->node->fil : nullptr);
	    if (!auto_fil || !auto_fil->toggle_coverage_supported()) {
		  entry.unavailable = true;
		  return false;
	    }
	    entry.points.emplace_back(signal->width(), entry.collecting);
	    auto&point = entry.points.back();
	    point.snapshot_identity = toggle_point_identity_(owner, signal);
	    point.snapshot_word_width = signal->width();
	    point.snapshot_word_count = 1;
	    signal->toggle_point = &point;
	    auto_fil->attach_toggle_point(point);
	    return true;
      }
      if (!signal->node || !signal->node->fil) {
	    entry.unavailable = true;
	    return false;
      }
      entry.points.emplace_back(signal->width(), entry.collecting);
      auto&point = entry.points.back();
      point.snapshot_identity = toggle_point_identity_(owner, signal);
      point.snapshot_word_width = signal->width();
      point.snapshot_word_count = 1;
      signal->toggle_point = &point;
      signal->node->fil->attach_toggle_point(point);
      return true;
}

static bool inventory_toggle_cobject_point(__vpiCobjectVar*cvar,
					      toggle_owner&entry,
					      __vpiScope*owner)
{
      if (!cvar->toggle_coverage_declaration)
	    return false;
      vvp_fun_signal_object*fun = cvar->signal_object_fun();
      const class_type*defn = cvar->declared_class_type();
      if (!fun || !defn || !defn->is_struct_type())
	    return false;
      unsigned width = 0;
      if (!defn->toggle_coverage_layout(width) || !width)
	    return false;
      entry.points.emplace_back(width, entry.collecting);
      auto&point = entry.points.back();
      point.snapshot_identity = toggle_point_identity_(owner, cvar);
      point.snapshot_word_width = width;
      point.snapshot_word_count = 1;
      fun->attach_toggle_point(&point);
      return true;
}

static void inventory_toggle_scope(__vpiScope*scope, __vpiScope*owner)
{
      if (!is_toggle_design_scope(scope))
	    return;
      if (is_toggle_owner(scope))
	    owner = scope;

      if (owner && scope->toggle_coverage_unavailable)
	    (*toggle_inventory)[owner].unavailable = true;

      for (auto*item : scope->intern) {
	    if (auto*child = dynamic_cast<__vpiScope*>(item)) {
		  if (child->scope == scope)
			inventory_toggle_scope(child, owner);
    	} else if (owner) {
		  auto&entry = (*toggle_inventory)[owner];
		  if (auto*array = dynamic_cast<__vpiArray*>(item)) {
			if (array->aggregate_parent) continue;
			if (!array->toggle_coverage_declaration) continue;
			inventory_toggle_array_point(array, entry, owner);
			continue;
		  }
		  if (auto*cvar = dynamic_cast<__vpiCobjectVar*>(item)) {
			inventory_toggle_cobject_point(cvar, entry, owner);
			continue;
		  }
		  auto*signal = dynamic_cast<__vpiSignal*>(item);
		  if (!signal || signal->aggregate_parent)
			continue;
		  if (signal->aggregate_struct_net) {
			inventory_toggle_signal_point(signal, entry, owner);
			continue;
		  }
		  if (!signal->toggle_coverage_declaration)
			continue;
		  inventory_toggle_signal_point(signal, entry, owner);
	    }
      }
}

static void add_toggle_owner(__vpiScope*scope,
			     vector<toggle_owner*>&selected,
			     set<toggle_owner*>&seen)
{
      if (!toggle_inventory)
	    return;
      auto entry = toggle_inventory->find(scope);
      if (entry == toggle_inventory->end())
	    return;
      if (seen.insert(&entry->second).second)
	    selected.push_back(&entry->second);
}

static void select_toggle_subtree(__vpiScope*scope, bool include_self,
				  vector<toggle_owner*>&selected,
				  set<toggle_owner*>&seen)
{
      if (!is_toggle_design_scope(scope))
	    return;
      if (include_self && is_toggle_owner(scope))
	    add_toggle_owner(scope, selected, seen);
      // Walk each linked scope once; generate containers do not own points.
      for (auto*item : scope->intern) {
	    auto*child = dynamic_cast<__vpiScope*>(item);
	    if (child && child->scope == scope)
		  select_toggle_subtree(child, true, selected, seen);
      }
}

static void collect_design_modules(__vpiScope*scope,
				   vector<__vpiScope*>&modules)
{
      if (!scope || !is_toggle_design_scope(scope))
	    return;
      if (scope->get_type_code() == vpiModule)
	    modules.push_back(scope);
      for (auto*item : scope->intern) {
	    auto*child = dynamic_cast<__vpiScope*>(item);
	    if (child && child->scope == scope)
		  collect_design_modules(child, modules);
      }
}

static void collect_design_module_subtree(__vpiScope*scope, bool include_self,
					  set<__vpiScope*>&selected)
{
      if (!scope || !is_toggle_design_scope(scope))
	    return;
      if (include_self && scope->get_type_code() == vpiModule)
	    selected.insert(scope);
      for (auto*item : scope->intern) {
	    auto*child = dynamic_cast<__vpiScope*>(item);
	    if (child && child->scope == scope)
		  collect_design_module_subtree(child, true, selected);
      }
}

/* Resolve a definition name to its module instances. A qualified key
   matches exactly. A bare name may match a top-level definition or a
   nested definition leaf, but only one definition may own the name;
   otherwise it is ambiguous and invalid. */
static bool resolve_coverage_definition(const char*definition,
					vector<__vpiScope*>&matched)
{
      if (!definition || !*definition
	  || strcmp(definition, "$root") == 0)
	    return false;
      vector<__vpiScope*> modules;
      for (auto*root : vpip_root_table)
	    collect_design_modules(static_cast<__vpiScope*>(root), modules);
      bool qualified = strchr(definition, '.') != nullptr;
      set<string> definitions;
      for (auto*module : modules) {
	    const char*key = module->coverage_definition_key();
	    const char*leaf = module->scope_def_name();
	    bool hit = key && strcmp(key, definition) == 0;
	    if (!hit && !qualified && leaf
		&& strcmp(leaf, definition) == 0)
		  hit = true;
	    if (!hit) continue;
	    if (key)
		  definitions.insert(key);
	    matched.push_back(module);
      }
      if (matched.empty())
	    return false;
      if (!qualified && definitions.size() != 1) {
	    matched.clear();
	    return false;
      }
      return true;
}

static bool select_toggle_definition(const char*definition, bool hierarchy,
				     vector<toggle_owner*>&selected,
				     set<toggle_owner*>&seen)
{
      if (definition && strcmp(definition, "$root") == 0) {
	    if (!hierarchy)
		  return false;
	    for (auto*root : vpip_root_table)
		  select_toggle_subtree(static_cast<__vpiScope*>(root), true,
					selected, seen);
	    return true;
      }
      vector<__vpiScope*> matched;
      if (!resolve_coverage_definition(definition, matched))
	    return false;
      for (auto*module : matched) {
	    if (hierarchy)
		  select_toggle_subtree(module, true, selected, seen);
	    else if (is_toggle_owner(module))
		  add_toggle_owner(module, selected, seen);
      }
      return true;
}

} // namespace

void vpip_init_toggle_coverage()
{
      s_vpi_vlog_info info;
      vpi_get_vlog_info(&info);
      bool opt_in = false;
      bool opt_out = false;
      for (int idx = 0; idx < info.argc; ++idx) {
	    if (strcmp(info.argv[idx], "+ivl-toggle-coverage") == 0)
		  opt_in = true;
	    else if (strcmp(info.argv[idx], "+ivl-no-toggle-coverage") == 0)
		  opt_out = true;
      }
      if (opt_out || (!opt_in && !toggle_coverage_requested))
	    return;
      toggle_inventory.reset(new map<__vpiScope*, toggle_owner>);
      for (auto*root : vpip_root_table)
	    inventory_toggle_scope(static_cast<__vpiScope*>(root), nullptr);
}

int vpip_toggle_signal_property(const __vpiSignal* signal, int code)
{
      if (!signal || !signal->toggle_point || !toggle_inventory)
	    return 0;
      const vvp_toggle_point&point = *signal->toggle_point;
      unsigned width = point.seen_zero.size();
      if (code == vpiCoveredMax)
	    return width > INT_MAX ? INT_MAX : static_cast<int>(width);
      if (code != vpiCovered && code != vpiCoveredCount)
	    return vpiUndefined;
      unsigned count = 0;
      for (unsigned bit = 0; bit < width; ++bit)
	    count += point.seen_zero.value(bit) && point.seen_one.value(bit);
      return count > INT_MAX ? INT_MAX : static_cast<int>(count);
}

int vpip_toggle_coverage(int op, int hierarchy, vpiHandle target,
			 const char*definition)
{
      enum { overflow = -2, error = -1, nocov = 0, ok = 1, partial = 2 };
      if (op == VPIP_TOGGLE_REQUEST) {
	    toggle_coverage_requested = true;
	    return ok;
      }
      vector<toggle_owner*> selected;
      set<toggle_owner*> seen;

      if (target) {
	    auto*scope = dynamic_cast<__vpiScope*>(target);
	    if (!scope || scope->get_type_code() != vpiModule)
		  return error;
	    if (hierarchy)
		  select_toggle_subtree(scope, true, selected, seen);
	    else
		  add_toggle_owner(scope, selected, seen);
      } else if (!select_toggle_definition(definition, hierarchy,
					   selected, seen)) {
	    return error;
      }

      if (!toggle_inventory)
	    return VPIP_TOGGLE_DISABLED;

      bool measured = false;
      bool unavailable = false;
      int total = 0;
      for (auto*entry : selected) {
	    measured |= !entry->points.empty();
	    unavailable |= entry->unavailable;
	    switch (op) {
		case VPIP_TOGGLE_START:
		case VPIP_TOGGLE_STOP:
		  entry->collecting = op == VPIP_TOGGLE_START;
		  break;
		case VPIP_TOGGLE_RESET:
		  for (auto&point : entry->points) {
			unsigned width = point.seen_zero.size();
			point.seen_zero = vvp_vector2_t(vvp_vector2_t::FILL0, width);
			point.seen_one = vvp_vector2_t(vvp_vector2_t::FILL0, width);
		  }
		  break;
		case VPIP_TOGGLE_GET:
		case VPIP_TOGGLE_GET_MAX:
		  for (const auto&point : entry->points) {
			unsigned width = point.seen_zero.size();
			unsigned count = width;
			if (op == VPIP_TOGGLE_GET) {
			      count = 0;
			      for (unsigned bit = 0; bit < width; ++bit)
				    count += point.seen_zero.value(bit) && point.seen_one.value(bit);
			}
			if (count > static_cast<unsigned>(INT_MAX - total))
			      return overflow;
			total += count;
		  }
		  break;
	    }
      }

      switch (op) {
	  case VPIP_TOGGLE_GET:
	  case VPIP_TOGGLE_GET_MAX:
	    return total;
	  case VPIP_TOGGLE_STOP:
	  case VPIP_TOGGLE_RESET:
	    return ok;
	  case VPIP_TOGGLE_START:
	  case VPIP_TOGGLE_CHECK:
	    return !measured ? nocov : unavailable ? partial : ok;
	  default:
	    return error;
      }
}

static vpiHandle make_subset_iterator_(int type_code, const vector<vpiHandle>&table);
static vpiHandle class_definition_iter(__vpiScope*scope);

vpiHandle vpip_make_root_iterator(int type_code)
{
      return make_subset_iterator_(type_code, vpip_root_table);
}

vpiHandle vpip_make_class_defn_iterator()
{
      return make_subset_iterator_(vpiClassDefn, class_definitions);
}

void vpip_make_root_iterator(__vpiHandle**&table, unsigned&ntable)
{
      table = &vpip_root_table[0];
      ntable = vpip_root_table.size();
}

#ifdef CHECK_WITH_VALGRIND
void port_delete(__vpiHandle*handle);
void port_bit_delete(__vpiHandle*handle);

/* Class definitions need to be cleaned up at the end. */
static class_type **class_list = 0;
static unsigned class_list_count = 0;

static void delete_sub_scopes(__vpiScope *scope)
{
      for (unsigned idx = 0; idx < scope->intern.size(); idx += 1) {
	    vpiHandle item = (scope->intern)[idx];
	    if (item->is_typedef_typespec()) {
		  delete item;
		  continue;
	    }
	    __vpiScope*lscope = static_cast<__vpiScope*>(item);
	    switch(item->get_type_code()) {
		case vpiInitial:
		case vpiAlways:
		case vpiFinal:
		case vpiFunction:
		case vpiTask:
		  contexts_delete(lscope);
		  // fallthrough
		case vpiModule:
		case vpiGenScope:
		case vpiNamedBegin:
		case vpiNamedFork:
		case vpiClassTypespec:
		  delete_sub_scopes(lscope);
		  vthreads_delete(lscope);
		  delete item;
		  break;
		case vpiMemory:
		case vpiNetArray:
		  memory_delete(item);
		  break;
		case vpiModPath:
		case vpiDelayDevice:
		case vpiInterModPath:
		case vpiTchk:
		  delete item;
		  break;
		case vpiNamedEvent:
		  named_event_delete(item);
		  break;
		case vpiNet:
		case vpiReg:
		case vpiIntegerVar:
		case vpiLongIntVar:
		case vpiShortIntVar:
		case vpiIntVar:
		case vpiByteVar:
		case vpiBitVar:
		  signal_delete(item);
		  break;
		case vpiParameter:
		  parameter_delete(item);
		  break;
		case vpiTypeParameter:
		  vpip_type_parameter_delete(item);
		  break;
		case vpiRealVar:
		  real_delete(item);
		  break;
		case vpiEnumTypespec:
		  enum_delete(item);
		  break;
		case vpiPort:
		  port_delete(item);
		  break;
		case vpiPortBit:
		  port_bit_delete(item);
		  break;
		case vpiStringVar:
		  string_delete(item);
		  break;
		case VPI_IODECL_TYPE:
		case vpiParamAssign:
		case vpiContAssign:
		case vpiDefParam:
		case vpiAliasStmt:
		  delete item;
		  break;
		case vpiClassVar:
		case vpiVirtualInterfaceVar:
		  class_delete(item);
		  break;
		case vpiStructVar:
		case vpiUnionVar:
		case vpiStructNet:
		case vpiUnionNet:
		  if (dynamic_cast<__vpiCobjectVar*>(item))
		        class_delete(item);
		  else
		        signal_delete(item);
		  break;
		case vpiArrayVar:
		  array_delete(item);
		  break;
		case vpiPrimitive:
		  delete item;
		  break;
		case vpiBegin:
		case vpiAssignment:
		case vpiContAssign:
		case vpiDeassign:
		case vpiDoWhile:
		case vpiEventStmt:
		case vpiFork:
		case vpiForce:
		case vpiIfElse:
		case vpiForInitStmt:
		case vpiForIncStmt:
		case vpiNullStmt:
		case vpiOrderedWait:
		case vpiWaitFork:
		case vpiDisableFork:
		case vpiBreak:
		case vpiContinue:
		case vpiReturnStmt:
		case vpiRelease:
		case vpiAssignStmt:
		case vpiCase:
		case vpiDelayControl:
		case vpiDisable:
		case vpiEventControl:
		case vpiForever:
		case vpiIf:
		case vpiRepeat:
		case vpiSysTaskCall:
		case vpiTaskCall:
		case vpiWait:
		case vpiWhile:
		  delete item;
		  break;
		default:
		  fprintf(stderr, "Need support for type: %d\n",
		          item->get_type_code());
		  assert(0);
		  break;
	    }
      }
      scope->intern.clear();
	for (size_t idx = 0; idx < scope->statement_nodes.size(); idx += 1)
	      delete scope->statement_nodes[idx];
	scope->statement_nodes.clear();
	for (size_t idx = 0; idx < scope->property_specs.size(); idx += 1)
	      delete scope->property_specs[idx];
	scope->property_specs.clear();

	/* Save any class definitions to clean up later. */
      map<std::string, class_type*>::iterator citer;
      for (citer = scope->classes.begin();
           citer != scope->classes.end(); ++ citer ) {
	    class_list_count += 1;
	    class_list = static_cast<class_type **>
	                 (realloc(class_list,
	                  class_list_count*sizeof(class_type **)));
	    class_list[class_list_count-1] = citer->second;
      }
}

void root_table_delete(void)
{
      class_definitions.clear();
      for (unsigned idx = 0; idx < vpip_root_table.size(); idx += 1) {
	    __vpiScope *scope = static_cast<__vpiScope *>
	          (vpip_root_table[idx]);
	    vthreads_delete(scope);
	    delete_sub_scopes(scope);
	    delete scope;
      }
      vpip_root_table.clear();

	/* Clean up all the class definitions. */
      for (unsigned idx = 0; idx < class_list_count; idx += 1) {
            class_def_delete(class_list[idx]);
      }
      free(class_list);
      class_list = 0;
      class_list_count = 0;
}
#endif

/* A procedural composite action's fork provides an activation frame, but
   it is not a source scope. See sva_comp_proc_dispatch_ in pform.cc. */
static __vpiScope* sva_action_parent_(__vpiScope*scope)
{
      static const char prefix[] = "$ivl_sva_action ";
      while (scope && scope->get_type_code() == vpiNamedFork
	     && strncmp(scope->scope_name(), prefix, sizeof prefix - 1) == 0)
	    scope = scope->scope;
      return scope;
}

static void construct_scope_fullname(__vpiScope*ref, char*buf)
{
      ref = sva_action_parent_(ref);
      if (!ref) return;
      if (__vpiScope*parent = sva_action_parent_(ref->scope)) {
	    construct_scope_fullname(parent, buf);
	      // Add a "." separator, unless this is for a package
	    if (parent->get_type_code() != vpiPackage) {
		  strcat(buf, ".");
	    }
      }

      strcat(buf, ref->scope_name());
	// For a package, add a "::" to the end
      if (ref->get_type_code() == vpiPackage) strcat(buf, "::");
}

static const char* scope_get_type(int code)
{
      switch (code) {
          case vpiModule:
            return "vpiModule";
          case vpiGenScope:
            return "vpiGenScope";
          case vpiFunction:
            return "vpiFunction";
          case vpiTask:
            return "vpiTask";
          case vpiNamedBegin:
            return "vpiNamedBegin";
          case vpiFor:
            return "vpiFor";
          case vpiForeachStmt:
            return "vpiForeachStmt";
          case vpiNamedFork:
            return "vpiNamedFork";
          default:
            fprintf(stderr, "VPI error: invalid scope type code %d.\n", code);
            return NULL;
      }
}

static char* scope_get_str(int code, vpiHandle obj)
{
      __vpiScope*ref = dynamic_cast<__vpiScope*>(obj);
      assert(ref);

      char buf[4096];  // XXX is a fixed buffer size really reliable?
      const char *p=0;
      switch (code) {
	  case vpiDefFile:
	    p = file_names[ref->def_file_idx];
	    break;

	  case vpiFile:
	    p = file_names[ref->file_idx];
	    break;

	  case vpiFullName:
	    buf[0] = 0;
	    construct_scope_fullname(ref, buf);
	    p = buf;
	    break;

	  case vpiName:
	    p = ref->scope_name();
	    break;

	  case vpiDefName:
	    p = ref->scope_def_name();
	    break;

	  case vpiLibrary:
	  case vpiCell:
	  case vpiConfig:
	    return nullptr;

	  case vpiDPICIdentifier:
	    p = ref->dpi_c_identifier;
	    if (!p) return NULL;
	    break;

	  case vpiType:
	    p = scope_get_type(code);
	    break;

	  default:
	    fprintf(stderr, "VPI error: invalid scope string code %d.\n", code);
	    return NULL;
      }
      return simple_set_rbuf_str(p);
}

static vpiHandle inst_array_of_(vpiHandle elem);

static vpiHandle scope_get_handle(int code, vpiHandle obj)
{
      __vpiScope*rfp = dynamic_cast<__vpiScope*>(obj);
      assert(rfp);

	/* The instance array an element belongs to (37.10, 37.11). */
      if (code == vpiInstanceArray || code == vpiModuleArray
	  || code == 603 || code == 604) {
	    vpiHandle arr = inst_array_of_(obj);
	    if (arr && (code == vpiInstanceArray
			|| arr->get_type_code() == code))
		  return arr;
	    return 0;
      }

      switch (code) {
	  case vpiStmt:
	    if (rfp->get_type_code() == vpiTask
		|| rfp->get_type_code() == vpiFunction)
		  return rfp->statement_root;
	    if (rfp->get_type_code() == vpiFor
		|| rfp->get_type_code() == vpiForeachStmt)
		  return rfp->loop_body;
	    return 0;
	  case vpiIndex:
	    if (rfp->get_type_code() == vpiModule &&
	        rfp->has_module_array_index_)
		  return &rfp->module_array_index_;
	    return 0;

	  case vpiScope:
	    return rfp->scope;

	  case vpiModule:
	    return rfp->scope;

	  case vpiInstance:
	    return rfp->scope;
      }

      return 0;
}

class __vpiPrimitive;

class __vpiPrimitiveTerm : public __vpiHandle {
    public:
      __vpiPrimitiveTerm(__vpiPrimitive *primitive, int direction,
			 unsigned index, vpiHandle expression,
			 vpiHandle net, unsigned base)
	      : primitive_(primitive), direction_(direction), index_(index),
		expression_(expression), net_(net), base_(base) { }
      int get_type_code(void) const override { return vpiPrimTerm; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiDirection: return direction_;
		case vpiTermIndex: return static_cast<int>(index_);
		case vpiSize:
		    return expression_ ? ::vpi_get(vpiSize, expression_) : 0;
		default: return __vpiHandle::vpi_get(code);
	    }
      }
      void vpi_get_value(p_vpi_value value) override
      {
	    if (expression_) expression_->vpi_get_value(value);
      }
      vpiHandle vpi_handle(int code) override;
      __vpiPrimitive *primitive() const { return primitive_; }
      vpiHandle expression() const { return expression_; }
      vpiHandle net(unsigned&base) const { base = base_; return net_; }
    private:
      __vpiPrimitive *primitive_;
      int direction_;
      unsigned index_;
      vpiHandle expression_;
      vpiHandle net_;
      unsigned base_;
};

class __vpiPrimitive : public __vpiHandle {
    public:
      __vpiPrimitive(__vpiScope *scope, const char *name, int prim_type,
		     unsigned input_count, int strength0, int strength1,
		     vpiHandle udp_definition)
	      : scope_(scope), name_(vpip_name_string(name)),
		prim_type_(prim_type), input_count_(input_count),
		strength0_(strength0), strength1_(strength1),
		udp_definition_(udp_definition) { }
      ~__vpiPrimitive() override
      {
	    for (std::vector<vpiHandle>::iterator cur = terms_.begin();
		 cur != terms_.end(); ++cur)
		  delete *cur;
      }
      int get_type_code(void) const override { return vpiPrimitive; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return static_cast<int>(input_count_);
		case vpiPrimType: return prim_type_;
		case vpiStrength0:
		    return strength0_ ? strength0_ : vpiUndefined;
		case vpiStrength1:
		    return strength1_ ? strength1_ : vpiUndefined;
		default: return __vpiHandle::vpi_get(code);
	    }
      }
      char *vpi_get_str(int code) override
      {
	    if (code == vpiName || code == vpiFullName)
		  return generic_get_str(code, scope_, name_, NULL);
	    return __vpiHandle::vpi_get_str(code);
      }
      void vpi_get_value(p_vpi_value value) override
      {
	    if (!terms_.empty()) terms_[0]->vpi_get_value(value);
      }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiScope:
		case vpiParent: return scope_;
		case vpiUdpDefn: return udp_definition_;
		default: return __vpiHandle::vpi_handle(code);
	    }
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiPrimTerm || terms_.empty()) return 0;
	    vpiHandle *args = static_cast<vpiHandle*>(
		  calloc(terms_.size(), sizeof(vpiHandle)));
	    for (size_t idx = 0; idx < terms_.size(); idx += 1)
		  args[idx] = terms_[idx];
	    return vpip_make_iterator(terms_.size(), args, true);
      }
      bool add_term(int direction, unsigned index, vpiHandle expression,
		    vpiHandle net, unsigned base)
      {
	    if (index > 1024U*1024U) return false;
	    if (terms_.size() <= index)
		  terms_.resize(index + 1, 0);
	    if (terms_[index]) return false;
	    terms_[index] = new __vpiPrimitiveTerm(this, direction, index,
						  expression, net, base);
	    return true;
      }
      __vpiScope *scope() const { return scope_; }
      const std::vector<vpiHandle>& terms() const { return terms_; }
    private:
      __vpiScope *scope_;
      const char *name_;
      int prim_type_;
      unsigned input_count_;
      int strength0_;
      int strength1_;
      vpiHandle udp_definition_;
      std::vector<vpiHandle> terms_;
};

const std::vector<vpiHandle>* vpip_primitive_terms(vpiHandle ref)
{
      auto*prim = dynamic_cast<__vpiPrimitive*>(ref);
      return prim ? &prim->terms() : nullptr;
}

vpiHandle vpip_primitive_term_net(vpiHandle ref, unsigned&base)
{
      auto*term = dynamic_cast<__vpiPrimitiveTerm*>(ref);
      return term ? term->net(base) : nullptr;
}

class __vpiPrimitiveTermResolve : public resolv_list_s {
    public:
	  __vpiPrimitiveTermResolve(char *label, __vpiPrimitive *primitive,
				    int direction, unsigned index, unsigned width,
				    const char*net_label, unsigned base)
		  : resolv_list_s(label), primitive_(primitive), direction_(direction),
		    index_(index), width_(width), base_(base),
		    net_label_(net_label ? net_label : "") { }
	  bool resolve(bool mes) override
	  {
		vpiHandle net = 0;
		if (!net_label_.empty()) {
		      auto*sig = dynamic_cast<__vpiSignal*>(vvp_lookup_handle(net_label_.c_str()));
		      if (!sig || sig->get_type_code() != vpiNet
			  || base_ >= sig->width() || width_ > sig->width() - base_) {
			    if (!mes) return false;
			    yyerror("invalid .vpi_primterm net connection");
			    compile_errors += 1;
			    return true;
		      }
		      net = sig;
		} else if (auto*sig = dynamic_cast<__vpiSignal*>(vvp_lookup_handle(label()))) {
		      if (sig->get_type_code() == vpiNet && width_ == sig->width())
			    net = sig;
		}
		vpiHandle expression = 0;
		if (*label()) {
		      vvp_net_t *node = vvp_net_lookup(label());
		      if (!node) node = create_constant_node(label());
		      if (!node) {
			    if (!mes) return false;
			    yyerror(".vpi_primterm references an unknown expression");
			    compile_errors += 1;
			    return true;
		      }
		      if (width_ == 0) {
			    if (!mes) return false;
			    yyerror(".vpi_primterm has zero width");
			    compile_errors += 1;
			    return true;
		      }
		      char term_name[80];
		      snprintf(term_name, sizeof term_name, "$ivl_primterm_%p_%u",
			       static_cast<void*>(primitive_), index_);
		      expression = vpip_make_net4(primitive_->scope(), term_name,
					   static_cast<int>(width_-1), 0, false,
					   node);
		}
		if (!primitive_->add_term(direction_, index_, expression, net, base_)) {
		      if (!mes) return false;
		      yyerror("duplicate .vpi_primterm index");
		      compile_errors += 1;
		}
		return true;
	  }
    private:
	  __vpiPrimitive *primitive_;
	  int direction_;
	  unsigned index_;
	  unsigned width_;
	  unsigned base_;
	  std::string net_label_;
};

vpiHandle __vpiPrimitiveTerm::vpi_handle(int code)
{
      switch (code) {
	  case vpiExpr: return expression_;
	  case vpiParent:
	  case vpiPrimitive: return primitive_;
	  case vpiScope: return primitive_->scope();
	  default: return __vpiHandle::vpi_handle(code);
      }
}

void compile_vpi_primitive(char *label, char *name, long prim_type,
			   long input_count, long strength0, long strength1,
			   char *udp_name)
{
      vpiHandle udp_definition = 0;
      if (!label || !name || !udp_name || prim_type < 1 || prim_type > 28
	  || input_count < 0 || input_count > 1024L*1024L) {
	    yyerror("invalid .vpi_primitive metadata");
	    compile_errors += 1;
	    free(label);
	    delete[] name;
	    delete[] udp_name;
	    return;
      }
      if (*udp_name) {
	    vvp_udp_s *definition = udp_find_name(udp_name);
	    if (!definition) {
		  yyerror(".vpi_primitive references an unknown UDP definition");
		  compile_errors += 1;
	    } else {
		  udp_definition = vpip_get_udp_handle(definition);
	    }
      }
      __vpiPrimitive *primitive = new __vpiPrimitive(
	    vpip_peek_current_scope(), name, static_cast<int>(prim_type),
	    static_cast<unsigned>(input_count), static_cast<int>(strength0),
	    static_cast<int>(strength1), udp_definition);
      compile_vpi_symbol(label, primitive);
      vpip_attach_to_current_scope(primitive);
      free(label);
      delete[] name;
      delete[] udp_name;
}

void compile_vpi_primitive_term(char *primitive_label, long direction,
				long term_index, long width,
				char *expression_label, char*net_label, uint64_t base)
{
      __vpiPrimitive *primitive = primitive_label
	    ? dynamic_cast<__vpiPrimitive*>(vvp_lookup_handle(primitive_label))
	    : 0;
      bool valid = primitive && expression_label
	    && primitive->scope() == vpip_peek_current_scope()
	    && (direction == vpiInput || direction == vpiOutput
		|| direction == vpiInout)
	    && term_index >= 0 && term_index <= 1024L*1024L
	    && width >= 0 && width <= 1024L*1024L
	    && (!net_label || (*expression_label && width && base <= UINT_MAX));
	  if (!valid) {
	    yyerror("invalid .vpi_primterm metadata");
	    compile_errors += 1;
	  } else {
	    char *resolve_label = strdup(expression_label);
	    resolv_submit(new __vpiPrimitiveTermResolve(resolve_label, primitive,
						       static_cast<int>(direction),
						       static_cast<unsigned>(term_index),
						       static_cast<unsigned>(width),
						       net_label, base));
      }
      free(primitive_label);
      delete[] expression_label;
      free(net_label);
}

class __vpiAliasStmt : public __vpiHandle {
    public:
      __vpiAliasStmt(__vpiScope*scope, uint64_t file_idx, int lineno,
                     vpiHandle lhs, vpiHandle rhs)
      : scope_(scope), file_idx_(file_idx), lineno_(lineno),
	lhs_(lhs), rhs_(rhs) { }
      int get_type_code(void) const override { return vpiAliasStmt; }
      int vpi_get(int code) override
      {
	    if (code == vpiLineNo) return (int)lineno_;
	    return __vpiHandle::vpi_get(code);
      }
      char*vpi_get_str(int code) override
      {
	    if (code == vpiFile && file_idx_ < file_names.size())
		  return simple_set_rbuf_str(file_names[file_idx_]);
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiLhs: return lhs_;
		case vpiRhs: return rhs_;
		case vpiParent:
		case vpiScope: return scope_;
		case vpiModule: return vpip_module(scope_);
		default: return __vpiHandle::vpi_handle(code);
	    }
      }
      void set_lhs(vpiHandle handle) { lhs_ = handle; }
      void set_rhs(vpiHandle handle) { rhs_ = handle; }
      bool location_valid() const { return file_idx_ < file_names.size(); }
    private:
      __vpiScope*scope_;
      uint64_t file_idx_;
      int lineno_;
      vpiHandle lhs_, rhs_;
};

namespace {
struct alias_access_t {
      std::string label, parent, member, spelling;
      int index = 0;
      unsigned prefix = 0;
      unsigned offset = 0;
      unsigned width = 0;
      bool is_signed = false;
      std::vector<std::pair<int,int> > dims;
};

struct alias_source_t {
      std::string label, leaf, name;
      unsigned width = 0;
      bool is_signed = false;
};

struct alias_arg_t {
      std::string symbol;
      vpiHandle*slot;
};

struct alias_stmt_t {
      __vpiScope*scope;
      uint64_t file_idx;
      int line;
      std::vector<std::string> operands;
};

std::vector<alias_access_t> alias_accesses;
std::vector<alias_source_t> alias_sources;
std::vector<alias_arg_t> alias_args;
std::vector<alias_stmt_t> alias_stmts;
}

static vpiHandle lookup_alias_operand_(const std::string&label)
{
      vpiHandle handle = vvp_lookup_handle(label.c_str());
      if (handle) {
            handle = vpip_wrap_refobj(handle);
            switch (handle->get_type_code()) {
                case vpiNet:
                case vpiNetBit:
                case vpiNetArray:
                case vpiReg:
                case vpiRegBit:
                case vpiMemoryWord:
                case vpiBitSelect:
                case vpiPartSelect:
                case vpiIndexedPartSelect:
                case VPI_REF_OBJ_TYPE:
                  return handle;
                case vpiOperation:
                  if (vpip_lazy_expr_ready(handle)) return handle;
                  break;
                case vpiMemory:
                  if (auto*array = dynamic_cast<__vpiArray*>(handle))
                        if (array->nets) return handle;
                  break;
            }
      }
      fprintf(stderr, "vvp: invalid or unresolved alias operand %s\n",
              label.c_str());
      compile_errors += 1;
      return nullptr;
}

void compile_vpi_alias_index(char*label, char*parent, int64_t index,
                             uint64_t prefix, char*spelling)
{
      if (!label || !*label || !parent || !*parent
          || index < INT_MIN || index > INT_MAX || prefix > UINT_MAX ||
          (spelling && (!prefix || !*spelling))) {
            yyerror("invalid .vpi_alias_access index");
            compile_errors += 1;
      } else {
            alias_access_t access;
            access.label = label;
            access.parent = parent;
            access.index = static_cast<int>(index);
            access.prefix = static_cast<unsigned>(prefix);
            if (spelling) access.spelling = spelling;
            alias_accesses.push_back(std::move(access));
      }
      free(label);
      free(parent);
      free(spelling);
}

void compile_vpi_alias_member(char*label, char*parent, char*member,
                              uint64_t offset, uint64_t width, uint64_t is_signed,
                              std::vector<std::pair<int,int> >*dims)
{
      if (!label || !*label || !parent || !*parent || !member || !*member
          || !width || width > INT_MAX || offset > INT_MAX || is_signed > 1) {
            yyerror("invalid .vpi_alias_access member");
            compile_errors += 1;
      } else {
            alias_access_t access;
            access.label = label;
            access.parent = parent;
            access.member = member;
            access.offset = static_cast<unsigned>(offset);
            access.width = static_cast<unsigned>(width);
            access.is_signed = is_signed != 0;
            if (dims) access.dims.swap(*dims);
            alias_accesses.push_back(std::move(access));
      }
      free(label);
      free(parent);
      free(member);
      delete dims;
}

void compile_vpi_alias_source(char*label, char*leaf, char*parent,
                              uint64_t width, uint64_t is_signed)
{
      if (!label || !*label || !leaf || !*leaf || !parent || !*parent
          || !width || width > INT_MAX || is_signed > 1) {
            yyerror("invalid .vpi_alias_source");
            compile_errors += 1;
      } else {
            alias_source_t source;
            source.label = label;
            source.leaf = leaf;
            source.name = parent;
            source.width = static_cast<unsigned>(width);
            source.is_signed = is_signed != 0;
            alias_sources.push_back(std::move(source));
      }
      free(label);
      free(leaf);
      free(parent);
}

void compile_vpi_alias_arguments(const struct argv_s&args)
{
      for (unsigned idx = 0; idx < args.argc; ++idx) {
            if (args.argv[idx]) continue;
            alias_args.push_back({args.syms[idx], &args.argv[idx]});
            free(args.syms[idx]);
      }
      free(args.syms);
}

void compile_vpi_alias_expr(char*label, uint64_t type, uint64_t op_type,
                            uint64_t width, char*kind, char*thunk,
                            char*decompile, const struct argv_s&args)
{
      bool valid = label && *label && vpip_peek_current_scope()
            && width && width <= INT_MAX
            && kind && (strcmp(kind, "u") == 0 || strcmp(kind, "s") == 0)
            && !vvp_lookup_handle(label);
      if (type == vpiOperation) {
            valid = valid && (op_type == vpiConcatOp
                              || op_type == 75 /* assignment pattern */);
            for (unsigned idx = 0; idx < args.argc; ++idx)
                  valid = valid && !args.argv[idx];
      } else {
            valid = valid && args.argc == 3 && !args.argv[0]
                  && args.argv[1] && args.argv[2]
                  && ((type == vpiPartSelect && op_type == 0)
                      || (type == vpiIndexedPartSelect &&
                          (op_type == vpiPosIndexed || op_type == vpiNegIndexed)));
      }
      if (!valid) {
            yyerror("invalid .vpi_alias_expr metadata");
            compile_errors += 1;
            for (unsigned idx = 0; idx < args.argc; ++idx)
                  if (!args.argv[idx]) free(args.syms[idx]);
            free(args.syms);
            free(args.argv);
            free(label);
            free(kind);
            free(thunk);
            free(decompile);
            return;
      }
      compile_vpi_alias_arguments(args);
            /* Create the lazy expression with an alias-operand flag. */
      extern void compile_vpi_alias_expr_lazy_(char*, uint64_t, uint64_t,
            uint64_t, char*, char*, char*, unsigned, vpiHandle*);
      compile_vpi_alias_expr_lazy_(label, type, op_type, width, kind, thunk,
                                   decompile, args.argc, args.argv);
}

void compile_vpi_alias_stmt(char*label, long file_idx, long lineno,
			    unsigned argc, struct symb_s*argv)
{
      __vpiScope*scope = vpip_peek_current_scope();
      int scope_type = scope ? scope->get_type_code() : 0;
      bool valid_scope = scope_type == vpiModule || scope_type == vpiGenScope
	    || scope_type == vpiInterface || scope_type == vpiProgram;
      bool valid = label && *label && valid_scope && file_idx >= 0
	    && lineno > 0 && lineno <= INT_MAX
	    && argc >= 2 && argc <= 1024U*1024U;
      if (!valid) {
	    yyerror("invalid .vpi_alias_stmt metadata");
	    compile_errors += 1;
	    free(label);
	    for (unsigned idx = 0; idx < argc; idx += 1) free(argv[idx].text);
	    free(argv);
	    return;
      }
      alias_stmt_t stmt;
      stmt.scope = scope;
      stmt.file_idx = static_cast<uint64_t>(file_idx);
      stmt.line = static_cast<int>(lineno);
      stmt.operands.reserve(argc);
      for (unsigned idx = 0; idx < argc; idx += 1) {
            char*operand = argv[idx].text;
            if (!operand || !*operand) {
                  yyerror("invalid .vpi_alias_stmt operand");
                  compile_errors += 1;
            }
            stmt.operands.push_back(operand ? operand : "");
            free(operand);
      }
      alias_stmts.push_back(std::move(stmt));
      free(argv);
      free(label);
}

namespace {
/* A partial unpacked select is accepted by structural alias elaboration
   only when one word remains. Preserve the array prefix as the endpoint;
   the actual word still comes from the declaration's array handle. */
class alias_subarray_t : public __vpiHandle {
    public:
      alias_subarray_t(__vpiArray*array, unsigned depth, const std::string&name,
                       vpiHandle word)
      : array_(array), depth_(depth), name_(name), word_(word),
        bound_(array->unpacked_ranges[depth].left) { }

      int get_type_code() const override { return vpiNetArray; }
      int vpi_get(int code) override
      {
            switch (code) {
                case vpiSize:
                case vpiArrayMember:
                case vpiConstantSelect: return 1;
                case vpiArrayType: return vpiStaticArray;
                default: return __vpiHandle::vpi_get(code);
            }
      }
      char* vpi_get_str(int code) override
      {
            if (code == vpiDecompile) return simple_set_rbuf_str(name_.c_str());
            return generic_get_str(code, array_->get_scope(), name_.c_str(), nullptr);
      }
      vpiHandle vpi_handle(int code) override
      {
            switch (code) {
                case vpiParent: return array_;
                case vpiScope:
                case vpiModule: return array_->vpi_handle(code);
                case vpiLeftRange:
                case vpiRightRange: return &bound_;
                default: return __vpiHandle::vpi_handle(code);
            }
      }
      vpiHandle vpi_index(int index) override
      {
            if (index != bound_.get_value()) return nullptr;
            if (depth_ + 1 == array_->unpacked_ranges.size()) return word_;
            if (!child_)
                  child_.reset(new alias_subarray_t(array_, depth_ + 1,
                        name_ + "[" + std::to_string(index) + "]", word_));
            return child_.get();
      }
      vpiHandle vpi_iterate(int code) override
      {
            if (code == vpiNet) return vpip_make_iterator(1, &word_, false);
            if (code != vpiRange) return nullptr;
            unsigned count = array_->unpacked_ranges.size() - depth_;
            auto*args = static_cast<vpiHandle*>(calloc(count, sizeof(vpiHandle)));
            for (unsigned idx = 0; idx < count; ++idx) {
                  const auto&range = array_->unpacked_ranges[depth_ + idx];
                  args[idx] = vpip_make_range(range.left, range.right);
            }
            return vpip_make_iterator(count, args, true);
      }
    private:
      __vpiArray*array_;
      unsigned depth_;
      std::string name_;
      vpiHandle word_;
      __vpiDecConst bound_;
      std::unique_ptr<alias_subarray_t> child_;
};

std::vector<std::unique_ptr<alias_subarray_t> > alias_subarrays;

vpiHandle link_alias_subarray_(const alias_access_t&access, vpiHandle parent)
{
      auto*array = dynamic_cast<__vpiArray*>(parent);
      if (!array || !array->nets || access.prefix >= array->unpacked_ranges.size())
            return nullptr;
      for (size_t idx = access.prefix; idx < array->unpacked_ranges.size(); ++idx) {
            const auto&range = array->unpacked_ranges[idx];
            if (range.left != range.right) return nullptr;
      }
      int64_t flat = access.index - array->first_addr.get_value();
      if (flat < 0 || flat >= (int64_t)array->get_size()) return nullptr;
      vpiHandle word = array->get_iter_index(nullptr, (int)flat);
      if (!word) return nullptr;
      alias_subarrays.emplace_back(
            new alias_subarray_t(array, access.prefix, access.spelling, word));
      return alias_subarrays.back().get();
}

/* A selected member shares the original resolver. Fall back to a view
   only when the declaration's VPI typespec could not expose the member
   (for example, a packed structure with an escaped member name, or a
   built-in unpacked struct leaf whose aggregate is a type anchor). */
class alias_member_t : public __vpiSignal {
    public:
      alias_member_t(__vpiSignal*parent, const std::string&name,
                     unsigned offset, unsigned width, bool is_signed)
      {
            id.name = vpip_name_string(name.c_str());
            within.scope = vpip_scope(parent);
            node = parent->node;
            value_base = parent->value_base + offset;
            value_width = width;
            msb.set_value(static_cast<int>(width) - 1);
            signed_flag = is_signed;
            is_netarray = 0;
            automatic_storage = 0;
            packed_parent = parent;
            packed_view_parent = parent;
            bits = nullptr;
      }
      int get_type_code() const override { return vpiNet; }
      char* vpi_get_str(int code) override
      {
            if (code != vpiFullName)
                  return __vpiSignal::vpi_get_str(code);
            std::string name = packed_parent->vpi_get_str(vpiFullName);
            name += ".";
            name += id.name;
            return simple_set_rbuf_str(name.c_str());
      }
};

class alias_root_t : public __vpiSignal {
    public:
      alias_root_t(__vpiSignal*leaf, const std::string&name,
                   unsigned width, bool is_signed)
      {
            id.name = vpip_name_string(name.c_str());
            within.scope = vpip_scope(leaf);
            node = leaf->node;
            value_base = leaf->value_base;
            value_width = width;
            msb.set_value(static_cast<int>(width) - 1);
            signed_flag = is_signed;
            is_netarray = 0;
            automatic_storage = 0;
            packed_parent = nullptr;
            packed_view_parent = nullptr;
            bits = nullptr;
      }
      int get_type_code() const override { return vpiNet; }
};

std::map<vpiHandle, std::map<std::string, vpiHandle> > alias_member_views;
std::vector<alias_root_t*> alias_roots;

vpiHandle link_alias_source_(const alias_source_t&source)
{
      auto*leaf = dynamic_cast<__vpiSignal*>(
            vvp_lookup_handle(source.leaf.c_str()));
      if (!leaf || leaf->width() != source.width)
            return nullptr;
      alias_roots.push_back(new alias_root_t(
            leaf, source.name, source.width, source.is_signed));
      return alias_roots.back();
}

vpiHandle link_alias_member_(const alias_access_t&access, vpiHandle parent)
{
      auto*signal = dynamic_cast<__vpiSignal*>(parent);
      if (!signal || !access.width || access.offset > signal->width() ||
          access.width > signal->width() - access.offset)
            return nullptr;
      uint64_t width = 1;
      for (const auto&dim : access.dims) {
            uint64_t count = llabs(int64_t(dim.first) - dim.second) + 1;
            if (width > access.width / count) return nullptr;
            width *= count;
      }
      if (!access.dims.empty() && width != access.width) return nullptr;
      auto*member = dynamic_cast<__vpiSignal*>(
            vpip_packed_member_by_name(parent, access.member.c_str()));
      if (!member) {
            vpiHandle&view = alias_member_views[parent][access.member];
            if (!view) view = new alias_member_t(
                  signal, access.member, access.offset, access.width,
                  access.is_signed);
            member = static_cast<__vpiSignal*>(view);
      }
      if (!access.dims.empty() && member->declared_packed_ranges.empty()) {
            for (const auto&dim : access.dims)
                  member->declared_packed_ranges.push_back({dim.first, dim.second});
            member->msb.set_value(access.dims.front().first);
            member->lsb.set_value(access.dims.front().second);
            if (access.dims.size() > 1)
                  member->packed_ranges = member->declared_packed_ranges;
            vpip_trim_packed_base_dimension(member);
      }
      return member;
}
}

void compile_link_vpi_aliases()
{
      /* Other records can declare forward signal labels, array words, and
         packed types. Resolve these paths after normal linking. The target
         emits the components of each path from parent to child. */
      vpi_mode_t saved_mode = vpi_mode_flag;
      vpi_mode_flag = VPI_MODE_COMPILETF;
      for (const auto&source : alias_sources) {
            vpiHandle root = link_alias_source_(source);
            if (root && !vvp_lookup_handle(source.label.c_str())) {
                  compile_vpi_symbol(source.label.c_str(), root);
            } else {
                  fprintf(stderr, "vvp: invalid .vpi_alias_source %s\n",
                          source.label.c_str());
                  compile_errors += 1;
            }
      }
      alias_sources.clear();
      for (const auto&access : alias_accesses) {
            vpiHandle parent = lookup_alias_operand_(access.parent);
            if (!parent) continue;
            vpiHandle child;
            if (!access.member.empty())
                  child = link_alias_member_(access, parent);
            else if (access.prefix)
                  child = link_alias_subarray_(access, parent);
            else
                  child = parent->vpi_index(access.index);
            if (child && !vvp_lookup_handle(access.label.c_str())) {
                  compile_vpi_symbol(access.label.c_str(), child);
            } else {
                  fprintf(stderr, "vvp: invalid .vpi_alias_access %s\n",
                          access.label.c_str());
                  compile_errors += 1;
            }
      }
      vpi_mode_flag = saved_mode;
      alias_accesses.clear();

      for (const auto&arg : alias_args)
            *arg.slot = lookup_alias_operand_(arg.symbol);
      alias_args.clear();

      for (const auto&stmt : alias_stmts) {
            if (stmt.file_idx >= file_names.size()) {
                  fprintf(stderr, "vvp: invalid .vpi_alias_stmt file index\n");
                  compile_errors += 1;
                  continue;
            }
            std::vector<vpiHandle> refs;
            refs.reserve(stmt.operands.size());
            for (const auto&operand : stmt.operands)
                  refs.push_back(lookup_alias_operand_(operand));
            if (std::find(refs.begin(), refs.end(), nullptr) != refs.end())
                  continue;
            for (size_t idx = 0; idx + 1 < refs.size(); ++idx) {
                  vpip_attach_to_scope(stmt.scope, new __vpiAliasStmt(
                        stmt.scope, stmt.file_idx, stmt.line,
                        refs[idx], refs.back()));
            }
      }
      alias_stmts.clear();
}

/* IEEE 1800-2017 37.64/37.69, 2023 37.64/37.69: the repeat control of
   an assignment and its event-control child. */
class __vpiRepeatEventControl : public __vpiHandle {
    public:
      __vpiRepeatEventControl(vpiHandle parent, __vpiScope*scope)
      : parent_(parent), scope_(scope) { }
      int get_type_code(void) const override { return vpiEventControl; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    return __vpiHandle::vpi_handle(code);
      }
    private:
      vpiHandle parent_;
      __vpiScope*scope_;
};

class __vpiRepeatControl : public __vpiHandle {
    public:
      __vpiRepeatControl(vpiHandle parent, __vpiScope*scope, vpiHandle count)
      : parent_(parent), scope_(scope), count_(count) { }
      int get_type_code(void) const override { return vpiRepeatControl; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    if (code == vpiExpr) return count_;
	    if (code == vpiEventControl) {
		  if (!event_)
			event_ = new __vpiRepeatEventControl(this, scope_);
		  return event_;
	    }
	    return __vpiHandle::vpi_handle(code);
      }
    private:
      vpiHandle parent_;
      __vpiScope*scope_;
      vpiHandle count_;
      vpiHandle event_ = nullptr;
};

/* IEEE 1800-2017/2023 37.73: property specification links of a plain
   clocked Boolean expect statement. */
class __vpiPropertySpec : public __vpiHandle {
    public:
      explicit __vpiPropertySpec(__vpiScope*scope) : scope_(scope) { }
      int get_type_code(void) const override { return vpiPropertySpec; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiClockingEvent) {
		  /* A forward reference writes into the persistent slot. */
		  return clock_;
	    }
	    if (code == vpiPropertyExpr) return expr_;
	    if (code == vpiScope) return scope_;
	    return __vpiHandle::vpi_handle(code);
      }
      vpiHandle clock_ = nullptr;
      vpiHandle expr_ = nullptr;
    private:
      __vpiScope*scope_;
};

__vpiStmtNode::__vpiStmtNode(int type, const char*name, __vpiScope*scope, int blocking)
: scope_(scope), type_(type), blocking_(blocking), name_(vpip_name_string(name)), parent_(0)
{ }

__vpiStmtNode::~__vpiStmtNode()
{
      delete repeat_control_;
}

int __vpiStmtNode::get_type_code(void) const
{ return type_; }

char* __vpiStmtNode::vpi_get_str(int code)
{
      if (code == vpiName && name_ && *name_)
	    return const_cast<char*>(name_);
      if (code == vpiFile && expect_)
	    return simple_set_rbuf_str(expect_->file.c_str());
	/* A force or assign statement knows its source from its identity. */
      if (code == vpiFile)
	    if (vpiHandle id = vpip_force_conn_identity(this))
		  return id->vpi_get_str(code);
      return __vpiHandle::vpi_get_str(code);
}

int __vpiStmtNode::vpi_get(int code)
{
      if (code == vpiLineNo && expect_) return expect_->line;
	/* IEEE 1800 37.60/37.62: an event trigger statement reports its
	   polarity (-> is blocking, ->> is not) through vpiBlocking. */
      if (code == vpiBlocking && type_ == vpiEventStmt && blocking_ >= 0)
	    return blocking_;
      if (code == vpiLineNo)
	    if (vpiHandle id = vpip_force_conn_identity(this))
		  return id->vpi_get(code);
      return __vpiHandle::vpi_get(code);
}

vpiHandle __vpiStmtNode::vpi_handle(int code)
{
      if (code == vpiParent) return parent_;
      if (code == vpiScope) return scope_;
      if (code == vpiCondition) return condition_;
      if (expect_) {
	    if (code == vpiStmt) return expect_->pass;
	    if (code == vpiElseStmt) return expect_->fail;
	    if (code == vpiPropertySpec) return expect_->spec;
      }
      if (code == vpiStmt) return body_;
      if (vpiHandle rel = vpip_force_conn_relation(this, code)) return rel;
	/* An assignment keeps its driven and read handles persistent. */
      if (code == vpiLhs) return lhs_;
      if (code == vpiRhs) return rhs_;
      if (code == vpiRepeatControl) {
	    if (repeat_control_) return repeat_control_;
	    if (!has_repeat_) return 0;
	    repeat_control_ = new __vpiRepeatControl(this, scope_,
						    repeat_count_);
	    return repeat_control_;
      }
      return __vpiHandle::vpi_handle(code);
}

vpiHandle __vpiStmtNode::vpi_iterate(int code)
{
      if (code != vpiStmt || children_.empty()) return 0;
      vpiHandle*args = static_cast<vpiHandle*>(
	    calloc(children_.size(), sizeof(vpiHandle)));
      for (size_t idx = 0; idx < children_.size(); idx += 1)
	    args[idx] = children_[idx];
      return vpip_make_iterator(children_.size(), args, true);
}

bool __vpiStmtNode::add_child(__vpiStmtNode*child)
{
      if (expect_) return false;
      children_.push_back(child);
      child->parent_ = this;
      return true;
}

bool __vpiStmtNode::attach_body(__vpiStmtNode*child)
{
      if (!child || body_ || child->parent_ != this) return false;
      switch (type_) {
	  case vpiRepeat:
	  case vpiForever:
	  case vpiWhile:
	  case vpiDoWhile:
	  case vpiDelayControl:
	  case vpiEventControl:
	  case vpiWait:
	  case vpiFor:
	    break;
	  default:
	    return false;
      }
      body_ = child;
      return true;
}

bool __vpiStmtNode::attach_expect(__vpiStmtNode*pass, __vpiStmtNode*fail,
				 unsigned line, const char*file)
{
      if (type_ != vpiExpectStmt || expect_) return false;

	/* The two relations must identify the public children in source order.
	   An absent action has no child and uses id zero in the record. */
      size_t next = 0;
      for (__vpiStmtNode*action : {pass, fail}) {
	    if (!action) continue;
	    if (next == children_.size() || children_[next++] != action)
		  return false;
      }
      if (next != children_.size()) return false;

      expect_.reset(new Expect{pass, fail, line, file, nullptr});
      return true;
}

bool __vpiStmtNode::attach_expect_spec(vpiHandle spec)
{
      if (type_ != vpiExpectStmt || !expect_ || expect_->spec || !spec)
	    return false;
      expect_->spec = spec;
      return true;
}

bool __vpiStmtNode::attach_condition(char*symbol, vpiHandle expr)
{
      if ((type_ != vpiWhile && type_ != vpiIf && type_ != vpiIfElse
	   && type_ != vpiCase && type_ != vpiWait)
	  || has_condition_ || (!symbol && !expr))
	    return false;
      has_condition_ = true;
	/* A forward reference writes into this node's persistent slot. */
      if (symbol)
	    compile_vpi_lookup(&condition_, symbol);
      else
	    condition_ = expr;
      return true;
}

/* IEEE 1800-2017 37.62: an assignment statement answers vpiLhs and vpiRhs
   from the relation records the emitter wrote for it. Only one relation of
   each kind may bind, and only an assignment statement takes operands. */
bool __vpiStmtNode::attach_operand(uint64_t code, char*symbol, vpiHandle expr)
{
      if (type_ != vpiAssignment || (code != vpiLhs && code != vpiRhs)
	  || (!symbol && !expr))
	    return false;
      bool lhs = code == vpiLhs;
      if (lhs ? has_lhs_ : has_rhs_) return false;
      if (lhs) has_lhs_ = true; else has_rhs_ = true;
	/* A forward reference writes into this node's persistent slot. */
      if (symbol)
	    compile_vpi_operand_lookup(lhs ? &lhs_ : &rhs_, symbol);
      else if (lhs)
	    lhs_ = expr;
      else
	    rhs_ = expr;
      return true;
}

bool __vpiStmtNode::attach_repeat(char*symbol, vpiHandle expr)
{
      if (type_ != vpiAssignment || has_repeat_ || (!symbol && !expr))
	    return false;
      has_repeat_ = true;
	/* A forward reference writes into this node's persistent slot. */
      if (symbol)
	    compile_vpi_operand_lookup(&repeat_count_, symbol);
      else
	    repeat_count_ = expr;
      return true;
}

bool __vpiStmtNode::attach_repeat_control(vpiHandle control)
{
      if (type_ != vpiAssignment || repeat_control_) return false;
      repeat_control_ = control;
      return true;
}

/* Annex K/M codes the public headers do not export. */
static const int IEEE_vpiInterfaceArray = 603;
static const int IEEE_vpiProgramArray = 604;
static const int IEEE_vpiListOp = 37;

/*
 * An instance array (IEEE 1800-2023 37.11): the array object of the
 * elements of `leaf inst[2:4] (...)`. The record gives its bounds, its
 * elements in left-to-right order and, when all of them could be
 * described, its connections. The handles are resolved in place.
 */
class __vpiInstArrayConns : public __vpiHandle {
    public:
      __vpiInstArrayConns(unsigned n, vpiHandle*ops) : n_(n), ops_(ops) { }
      int get_type_code(void) const override { return vpiOperation; }
      int vpi_get(int code) override
      { return code == vpiOpType ? IEEE_vpiListOp : vpiUndefined; }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiOperand || n_ == 0) return 0;
	    return vpip_make_iterator(n_, ops_, false);
      }
    private:
      unsigned n_;
      vpiHandle*ops_;
};

static long inst_array_const_int_(vpiHandle h)
{
      s_vpi_value val;
      val.format = vpiIntVal;
      h->vpi_get_value(&val);
      return val.value.integer;
}

class __vpiInstArray : public __vpiHandle {
    public:
      __vpiInstArray(__vpiScope*scope, char*name, unsigned nconn,
		     unsigned rank, unsigned argc, vpiHandle*argv)
      : scope_(scope), name_(name), nconn_(nconn), rank_(rank), argc_(argc),
	argv_(argv), conns_(0), elem_start_(2 * rank), element_count_(0)
      {
	    for (unsigned idx = 0; idx < rank_; idx += 1)
		  ranges_.push_back(std::make_pair(
			inst_array_const_int_(argv_[2 * idx]),
			inst_array_const_int_(argv_[2 * idx + 1])));
	    if (argc_ >= elem_start_ + nconn_)
		  element_count_ = argc_ - elem_start_ - nconn_;
      }

      int get_type_code(void) const override
      {
	    switch (count_() ? element(0)->get_type_code() : vpiModule) {
		case vpiInterface: return IEEE_vpiInterfaceArray;
		case vpiProgram: return IEEE_vpiProgramArray;
		default: return vpiModuleArray;
	    }
      }
      int vpi_get(int code) override
      {
	    if (code == vpiSize) return (int)count_();
	    return vpiUndefined;
      }
      char* vpi_get_str(int code) override
      { return generic_get_str(code, scope_, name_, NULL); }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiLeftRange: return argv_[0];
		case vpiRightRange: return argv_[1];
		case vpiScope:
		case vpiParent:
		case vpiModule:
		  return scope_;
		case vpiExpr:
		    /* 37.11 detail 1: the connection list. */
		  if (!nconn_) return 0;
		  if (!conns_)
			conns_ = new __vpiInstArrayConns(nconn_,
							 argv_ + elem_start_ + count_());
		  return conns_;
		default:
		  return 0;
	    }
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiRange) {
		  vpiHandle*list = new vpiHandle[rank_];
		  for (unsigned idx = 0; idx < rank_; idx += 1)
			list[idx] = vpip_make_range(ranges_[idx].first,
						    ranges_[idx].second);
		  return vpip_make_iterator(rank_, list, true);
	    }
	    if (code != vpiModule && code != vpiInterface && code != vpiProgram
		&& code != vpiInstance)
		  return 0;
	    return vpip_make_iterator(count_(), argv_ + elem_start_, false);
      }
      vpiHandle vpi_index(int idx) override
      {
	    if (rank_ != 1) return 0;
	    long pos = left_() <= right_() ? (long)idx - left_()
					   : left_() - (long)idx;
	    if (pos < 0 || (unsigned long)pos >= count_()) return 0;
	    return element((unsigned)pos);
      }
      unsigned vpi_inst_array_rank() const override { return rank_; }
      vpiHandle vpi_inst_array_lookup(const PLI_INT32*indices,
				      unsigned n) const override
      {
	    if (rank_ <= 1 || n != rank_) return 0;
	    uint64_t offset = 0;
	    for (unsigned dim = 0; dim < rank_; dim += 1) {
		  const long left = ranges_[dim].first;
		  const long right = ranges_[dim].second;
		  uint64_t width = static_cast<uint64_t>(
			left <= right ? (int64_t)right - left : (int64_t)left - right)
			+ 1;
		  const int64_t pos = left <= right
			? (int64_t)indices[dim] - left
			: (int64_t)left - indices[dim];
		  if (pos < 0 || static_cast<uint64_t>(pos) >= width) return 0;
		  uint64_t stride = 1;
		  for (unsigned tail = dim + 1; tail < rank_; tail += 1) {
			const long tleft = ranges_[tail].first;
			const long tright = ranges_[tail].second;
			const uint64_t twidth = static_cast<uint64_t>(
			      tleft <= tright ? (int64_t)tright - tleft
					      : (int64_t)tleft - tright) + 1;
			if (stride > ~uint64_t(0) / twidth) return 0;
			stride *= twidth;
		  }
		  const uint64_t upos = static_cast<uint64_t>(pos);
		  if (upos && stride > ~uint64_t(0) / upos) return 0;
		  const uint64_t add = upos * stride;
		  if (offset > ~uint64_t(0) - add) return 0;
		  offset += add;
		  if (offset >= count_()) return 0;
	    }
	    if (offset >= count_()) return 0;
	    return element((unsigned)offset);
      }

      unsigned count_(void) const { return element_count_; }
      vpiHandle element(unsigned idx) const { return argv_[elem_start_ + idx]; }

    private:
      long left_(void) const { return ranges_.front().first; }
      long right_(void) const { return ranges_.front().second; }
      __vpiScope*scope_;
      char*name_;
      unsigned nconn_, rank_, argc_;
      vpiHandle*argv_;
      vpiHandle conns_;
      unsigned elem_start_, element_count_;
      std::vector<std::pair<long,long> > ranges_;
};

static std::vector<__vpiInstArray*> inst_arrays_;
static std::vector<vpiHandle*> deferred_inst_array_args_;

void compile_vpi_inst_array(char*name, unsigned long nconn, unsigned argc,
			    vpiHandle*argv)
{
      if (argc < 3 + nconn) {
	    free(name);
	    deferred_inst_array_args_.push_back(argv);
	    return;
      }
      __vpiInstArray*obj = new __vpiInstArray(vpip_peek_current_scope(), name,
					      (unsigned)nconn, 1, argc, argv);
      inst_arrays_.push_back(obj);
      vpip_attach_to_current_scope(obj);
}

struct pending_inst_array_s {
      __vpiScope*scope;
      char*name;
      unsigned long nconn, rank;
      unsigned argc;
      vpiHandle*argv;
};

static std::vector<pending_inst_array_s> pending_inst_arrays_;

void compile_vpi_inst_array_rank(char*name, unsigned long nconn,
				 unsigned long rank, unsigned argc,
				 vpiHandle*argv)
{
      pending_inst_array_s pending;
      pending.scope = vpip_peek_current_scope();
      pending.name = name;
      pending.nconn = nconn;
      pending.rank = rank;
      pending.argc = argc;
      pending.argv = argv;
      pending_inst_arrays_.push_back(pending);
}

void compile_vpi_inst_array_finish(void)
{
      for (size_t pidx = 0; pidx < pending_inst_arrays_.size();
	   pidx += 1) {
	    const pending_inst_array_s&pending = pending_inst_arrays_[pidx];
	    const unsigned long rank = pending.rank;
	    const unsigned long nconn = pending.nconn;
	    const unsigned argc = pending.argc;
	    vpiHandle*argv = pending.argv;
	    bool valid = rank >= 2;
	    uint64_t elements = 1;
	    const uint64_t base_args = static_cast<uint64_t>(rank) * 2 + nconn;
	    if (!valid || argc < base_args) valid = false;
	    if (valid) {
		  for (unsigned long idx = 0; idx < rank; idx += 1) {
			vpiHandle lh = argv[2 * idx];
			vpiHandle rh = argv[2 * idx + 1];
			if (!lh || !rh || lh->get_type_code() != vpiConstant
			    || rh->get_type_code() != vpiConstant) {
			      valid = false;
			      break;
			}
			const int64_t left = inst_array_const_int_(lh);
			const int64_t right = inst_array_const_int_(rh);
			const uint64_t width = static_cast<uint64_t>(
			      left <= right ? right - left : left - right) + 1;
			if (elements > static_cast<uint64_t>((unsigned)-1) / width) {
			      valid = false;
			      break;
			}
			elements *= width;
		  }
	    }
	    if (valid && static_cast<uint64_t>(argc) != base_args + elements)
		  valid = false;
	    int leaf_type = 0;
	    if (valid) {
		  for (uint64_t idx = 0; idx < elements; idx += 1) {
			vpiHandle elem = argv[2 * rank + idx];
			if (!elem) {
			      valid = false;
			      break;
			}
			const int type = elem->get_type_code();
			if (type != vpiModule && type != vpiInterface
			    && type != vpiProgram) {
			      valid = false;
			      break;
			}
			if (idx == 0) leaf_type = type;
			else if (type != leaf_type) {
			      valid = false;
			      break;
			}
		  }
	    }
	    if (!valid) {
		  fprintf(stderr, "vvp: invalid .vpi_inst_array_rank: %s\n",
			  pending.name);
		  compile_errors += 1;
		  free(pending.name);
		  free(argv);
		  continue;
	    }
	    __vpiInstArray*obj = new __vpiInstArray(pending.scope, pending.name,
						    (unsigned)nconn,
						    (unsigned)rank,
						    argc, argv);
	    inst_arrays_.push_back(obj);
	    vpip_attach_to_scope(pending.scope, obj);
      }
      pending_inst_arrays_.clear();
}

/* The instance array an element scope belongs to, or nil. */
static vpiHandle inst_array_of_(vpiHandle elem)
{
	/* ponytail: a linear scan over the instance arrays; map elements to
	   their arrays if a design asks this of many elements. */
      for (__vpiInstArray*arr : inst_arrays_)
	    for (unsigned idx = 0; idx < arr->count_(); idx += 1)
		  if (arr->element(idx) == elem) return arr;
      return 0;
}

static bool is_variable_type_code(int type)
{
      switch (type) {
	  case vpiLogicVar:
	  case vpiMemory:
	  case vpiIntegerVar:
	  case vpiBitVar:
	  case vpiByteVar:
	  case vpiShortIntVar:
	  case vpiIntVar:
	  case vpiLongIntVar:
	  case vpiTimeVar:
	  case vpiRealVar:
	  case vpiShortRealVar:
	  case vpiChandleVar:
	  /* M12: SystemVerilog variable objects are variables too. */
	  case vpiStringVar:
	  case vpiClassVar:
	  case vpiVirtualInterfaceVar:
	  case vpiEnumVar:
	  case vpiStructVar:
	  case vpiUnionVar:
	  case vpiPackedArrayVar:
	  case vpiArrayVar:
	    return true;
	  default:
	    return false;
      }
}

/* compares vpiType's considering object classes */
static int compare_types(int code, vpiHandle item)
{
	/* NOTE: The Verilog VPI does not for any object support
	   vpiScope as an iterator parameter, so it is used here as a
	   means to scan everything in the *current* scope. */
      if (code == vpiScope)
	    return 1;

      if (code == vpiTypedef)
	    return item->is_typedef_typespec();

      int type = item->interconnect_vpi_type();
      if (type == 0) type = item->get_vpi_type_code();

	/* 37.10: vpiInstanceArray iterates every kind of instance array. */
      if (code == vpiInstanceArray
	  && (type == vpiModuleArray || type == IEEE_vpiInterfaceArray
	      || type == IEEE_vpiProgramArray))
	    return 1;

      if ((code == VPI_IODECL_TYPE || code == VPI_IODECL_LEGACY)
	  && (type == VPI_IODECL_TYPE || type == VPI_IODECL_LEGACY))
	    return 1;

      if (code == type)
	    return 1;

      if (code == vpiNet &&
          (type == vpiInterconnectNet || type == vpiInterconnectArray
	   || type == vpiStructNet || type == vpiUnionNet))
	    return 1;

      // SystemVerilog variable arrays use vpiRegArray for iteration,
      // while the current array handle implementation reports vpiMemory.
      if (code == vpiRegArray && type == vpiMemory)
	    return 1;

      if ( code == vpiInternalScope &&
	     (type == vpiModule ||
	     type == vpiGenScope ||
	     type == vpiFunction ||
	     type == vpiTask ||
	     type == vpiNamedBegin ||
	     type == vpiFor ||
	     type == vpiForeachStmt ||
	     type == vpiNamedFork ||
	     type == vpiClassTypespec ||
	     // M12: interface instances are traversable scopes.
	     type == vpiInterface) )
	    return 1;

      if ( code == vpiInstance &&
	    (type == vpiModule ||
	     type == vpiProgram ||
	     type == vpiInterface ||
	     type == vpiPackage) )
	    return 1;

      if (code == vpiVariables && is_variable_type_code(type))
	    return 1;

      return 0;
}

static vpiHandle make_subset_iterator_(int type_code, const vector<vpiHandle>&table)
{
      unsigned mcnt = 0, ncnt = 0;
      vpiHandle*args;

	// A net array also reports vpiMemory; it is not a variable.
      const auto is_net_memory = [](vpiHandle item) {
	    return item->get_vpi_type_code() == vpiMemory && is_net_array(item);
      };
      const auto is_vif_array_word = [](vpiHandle item) {
	    struct __vpiArrayWord*word = array_var_word_from_handle(item);
	    if (!word) return false;
	    __vpiArray*array = dynamic_cast<__vpiArray*>(word->get_parent());
	    return array && array->is_virtual_interface_array();
      };

      for (unsigned idx = 0; idx < table.size(); idx += 1)
	    if (compare_types(type_code, table[idx])
		&& !(type_code == vpiVariables
		     && (is_vif_array_word(table[idx])
			 || is_net_memory(table[idx]))))
		  mcnt += 1;

      if (mcnt == 0)
	    return 0;

      args = static_cast<vpiHandle*>(calloc(mcnt, sizeof(vpiHandle)));
      for (unsigned idx = 0; idx < table.size(); idx += 1)
	    if (compare_types(type_code, table[idx])
		&& !(type_code == vpiVariables
		     && (is_vif_array_word(table[idx])
			 || is_net_memory(table[idx]))))
		  args[ncnt++] = table[idx];

      assert(ncnt == mcnt);

      return vpip_make_iterator(mcnt, args, true);
}

class __vpiSourceProcess : public __vpiHandle {
    public:
      __vpiSourceProcess(__vpiScope*scope, int type, int subtype,
			 __vpiStmtNode*stmt = nullptr)
      : scope_(scope), type_(type), subtype_(subtype), stmt_(stmt) { }
      int get_type_code(void) const override { return type_; }

      int vpi_get(int code) override
      {
	    if (code == vpiAutomatic)
		  return 0;
	    if (code == vpiAlwaysType)
		  return type_ == vpiAlways ? subtype_ : vpiUndefined;
	    return __vpiHandle::vpi_get(code);
      }

      char* vpi_get_str(int code) override
      {
	    if (code == vpiFullName)
		  return scope_->vpi_get_str(vpiFullName);
	    if (code == vpiAlwaysType && type_ == vpiAlways) {
		  switch (subtype_) {
		      case 1:
			return simple_set_rbuf_str("vpiAlways");
		      case vpiAlwaysComb:
			return simple_set_rbuf_str("vpiAlwaysComb");
		      case vpiAlwaysFF:
			return simple_set_rbuf_str("vpiAlwaysFF");
		      case vpiAlwaysLatch:
			return simple_set_rbuf_str("vpiAlwaysLatch");
		  }
	    }
	    return __vpiHandle::vpi_get_str(code);
      }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiScope || code == vpiParent)
		  return scope_;
	    if (code == vpiStmt)
		  return stmt_;
	    return __vpiHandle::vpi_handle(code);
      }

    private:
      __vpiScope*scope_;
      int type_;
      int subtype_;
      __vpiStmtNode*stmt_;
};

class __vpiProcess : public __vpiHandle {
    public:
      explicit __vpiProcess(__vpiScope*scope) : scope_(scope) { }
      explicit __vpiProcess(vthread_t thread)
      : scope_(vthread_scope(thread)) { }
      int get_type_code(void) const override { return vpiProcess; }

      char* vpi_get_str(int code) override
      {
            if (code == vpiFullName)
                  return scope_->vpi_get_str(vpiFullName);
            return __vpiHandle::vpi_get_str(code);
      }

    private:
      __vpiScope*scope_;
};

vpiHandle vpip_make_process_handle(vthread_t thread)
{
      return new __vpiProcess(thread);
}

/*
 * This function implements the vpi_iterate method for vpiModule and
 * similar objects. The vpi_iterate allows the user to iterate over
 * things that are contained in the scope object, by generating an
 * iterator for the requested set of items.
 */
static vpiHandle module_port_iodecls_(__vpiScope*mod);

static vpiHandle module_iter(int code, vpiHandle obj)
{
      __vpiScope*ref = dynamic_cast<__vpiScope*>(obj);
      assert(ref);

      if (code == vpiClassDefn)
	    return class_definition_iter(ref);

      if (code == vpiImport) {
            vector<vpiHandle> items;
            for (const auto&import : ref->imports) {
                  vpiHandle imported = 0;
                  for (vpiHandle root : vpip_root_table) {
                        __vpiScope*package = dynamic_cast<__vpiScope*>(root);
                        if (!package || package->get_type_code() != vpiPackage)
                              continue;
                        const char*package_name = package->vpi_get_str(vpiName);
                        if (!package_name || strcmp(package_name, import.first) != 0)
                              continue;
                        for (vpiHandle item : package->intern) {
                              const char*item_name = item->vpi_get_str(vpiName);
                              if (item_name && strcmp(item_name, import.second) == 0) {
                                    imported = item;
                                    break;
                              }
                        }
                        break;
                  }
                  if (imported) items.push_back(imported);
            }
            if (items.empty()) return 0;
            vpiHandle*args = static_cast<vpiHandle*>(
                  calloc(items.size(), sizeof(vpiHandle)));
            for (unsigned idx = 0; idx < items.size(); idx += 1)
                  args[idx] = items[idx];
            return vpip_make_iterator(items.size(), args, true);
      }

      if (code == vpiVirtualInterfaceVar) {
	    vector<vpiHandle> items;
	    set<vpiHandle> seen;
	    for (unsigned idx = 0; idx < ref->intern.size(); idx += 1) {
		  vpiHandle item = ref->intern[idx];
		  if (item->get_type_code() == vpiVirtualInterfaceVar) {
			if (seen.insert(item).second) items.push_back(item);
			continue;
		  }
		  __vpiArray*array = dynamic_cast<__vpiArray*>(item);
		  if (!array || !array->is_virtual_interface_array()) continue;
		  vpiHandle iter = vpi_iterate(vpiMemoryWord, array);
		  vpiHandle word;
		  while (iter && (word = vpi_scan(iter)))
			if (seen.insert(word).second) items.push_back(word);
	    }
	    if (items.empty()) return 0;
	    vpiHandle*args = static_cast<vpiHandle*>(
		  calloc(items.size(), sizeof(vpiHandle)));
	    for (unsigned idx = 0; idx < items.size(); idx += 1)
		  args[idx] = items[idx];
	    return vpip_make_iterator(items.size(), args, true);
      }

      if (code == vpiProcess) {
            vector<vpiHandle> items;
            for (vpiHandle item : ref->intern) {
                  int type = item->get_type_code();
                  if (type == vpiInitial || type == vpiAlways || type == vpiFinal)
                        items.push_back(item);
            }
            if (items.empty()) return 0;
            vpiHandle*args = static_cast<vpiHandle*>(
                  calloc(items.size(), sizeof(vpiHandle)));
            for (unsigned idx = 0; idx < items.size(); idx += 1)
                  args[idx] = items[idx];
            return vpip_make_iterator(items.size(), args, true);
      }

      if ((code == VPI_IODECL_TYPE || code == VPI_IODECL_LEGACY)
	  && ref->get_type_code() == vpiModule)
	    return module_port_iodecls_(ref);

      return make_subset_iterator_(code, ref->intern);
}

class __vpiParamAssign : public __vpiHandle {
    public:
      __vpiParamAssign(__vpiScope*scope, vpiHandle lhs, vpiHandle rhs)
      : scope_(scope), lhs_(lhs), rhs_(rhs) { }
      __vpiParamAssign(vpiHandle parent, vpiHandle lhs, vpiHandle rhs, bool by_name)
      : scope_(nullptr), lhs_(lhs), rhs_(rhs), parent_(parent), by_name_(by_name) { }
      ~__vpiParamAssign() override { if (!parent_) delete rhs_; }
      int get_type_code(void) const override { return vpiParamAssign; }
      int vpi_get(int code) override
      {
	    if (parent_ && code == vpiConnByName)
		  return by_name_;
	    return __vpiHandle::vpi_get(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiLhs: return lhs_;
		case vpiRhs: return rhs_ ? rhs_ : lhs_->vpi_handle(vpiExpr);
		case vpiParent: return parent_ ? parent_ : scope_;
		case vpiScope: return scope_;
		default: return __vpiHandle::vpi_handle(code);
	    }
      }
    private:
      __vpiScope*scope_;
      vpiHandle lhs_;
      vpiHandle rhs_;
      vpiHandle parent_ = nullptr;
      bool by_name_ = false;
};

/* A def param object (IEEE 1800-2023 37.28): the defparam statement of
   this scope, with the parameter it assigns and its r-value. */
class __vpiDefParam : public __vpiHandle {
    public:
      __vpiDefParam(__vpiScope*scope, unsigned file_idx, unsigned lineno,
		    unsigned argc, vpiHandle*argv)
      : scope_(scope), param_(0), file_idx_(file_idx), lineno_(lineno),
	argc_(argc), argv_(argv) { }
      int get_type_code(void) const override { return vpiDefParam; }
      int vpi_get(int code) override
      {
	    return code == vpiLineNo ? (int)lineno_ : vpiUndefined;
      }
      char*vpi_get_str(int code) override
      {
	    if (code == vpiFile && file_idx_ < file_names.size())
		  return simple_set_rbuf_str(file_names[file_idx_]);
	    return 0;
      }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiLhs: return param_;
		case vpiRhs: return argc_ ? argv_[argc_-1] : 0;
		case vpiParent:
		case vpiScope:
		case vpiModule: return scope_;
		default: return 0;
	    }
      }

      __vpiScope*scope_;
	/* Resolved after construction, in place. */
      vpiHandle param_;
    private:
      unsigned file_idx_, lineno_;
      unsigned argc_;
      vpiHandle*argv_;
};

void compile_vpi_defparam(char*param, long file_idx, long lineno,
			  unsigned argc, vpiHandle*argv)
{
      __vpiDefParam*obj = new __vpiDefParam(vpip_peek_current_scope(),
					    (unsigned)file_idx,
					    (unsigned)lineno, argc, argv);
      compile_vpi_lookup(&obj->param_, param);
      vpip_attach_to_current_scope(obj);
}

vpiHandle vpip_make_param_assign(__vpiScope*scope, vpiHandle lhs,
				 vpiHandle rhs)
{
      if (!scope || !lhs || !rhs)
	    return 0;
      return new __vpiParamAssign(scope, lhs, rhs);
}

static vpiHandle find_signal_by_net_(__vpiScope*scope, vvp_net_t*net)
{
      for (size_t idx = 0; idx < scope->intern.size(); idx += 1) {
	    vpiHandle item = scope->intern[idx];
	    __vpiSignal*signal = dynamic_cast<__vpiSignal*>(item);
	    if (signal && signal->node == net) return signal;
	    __vpiScope*child = dynamic_cast<__vpiScope*>(item);
	    if (child) {
		  vpiHandle found = find_signal_by_net_(child, net);
		  if (found) return found;
	    }
      }
      return 0;
}

vpiHandle vpip_find_signal_by_net(vvp_net_t*net)
{
      if (!net) return 0;
      for (size_t idx = 0; idx < vpip_root_table.size(); idx += 1) {
	    __vpiScope*root = dynamic_cast<__vpiScope*>(vpip_root_table[idx]);
	    if (root) {
		  vpiHandle found = find_signal_by_net_(root, net);
		  if (found) return found;
	    }
      }
      return 0;
}

class __vpiTypedefTypespec : public __vpiHandle {
    public:
      __vpiTypedefTypespec(int type, const char*name, const char*defname,
			   const char*modport, bool parent = false)
	      : type_(type), name_(name ? vpip_name_string(name) : 0),
		defname_(defname ? vpip_name_string(defname) : 0),
		modport_(modport ? vpip_name_string(modport) : 0),
		parent_(parent) { }
      int get_type_code(void) const override { return type_; }
      bool is_typedef_typespec(void) const override { return true; }
      int vpi_get(int code) override
      {
	    if (type_ == vpiInterfaceTypespec && code == vpiIsModPort)
		  return modport_ && *modport_;
	    return __vpiHandle::vpi_get(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return parent_ ? 0 : const_cast<char*>(name_);
	    if (code == vpiDefName && type_ == vpiInterfaceTypespec)
		  return const_cast<char*>(modport_ && *modport_
			  ? modport_ : defname_);
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (class_target_ && code == vpiTypedefAlias) return class_target_;
	    if (class_target_ && code == vpiClassDefn)
		  return class_target_->vpi_handle(vpiClassDefn);
	    if (type_ == vpiInterfaceTypespec && code == vpiParent && modport_
		&& *modport_ && !parent_)
		  return new __vpiTypedefTypespec(type_, 0, defname_, 0, true);
	    return __vpiHandle::vpi_handle(code);
      }
      void set_class_target(vpiHandle target) { class_target_ = target; }
    private:
      int type_;
      const char*name_;
      const char*defname_;
      const char*modport_;
      bool parent_;
      vpiHandle class_target_ = nullptr;
};

class class_typedef_link : public resolv_list_s {
    public:
      class_typedef_link(char*label, __vpiTypedefTypespec*obj)
      : resolv_list_s(label), obj_(obj) { }
      bool resolve(bool last) override
      {
	    vpiHandle target = vvp_lookup_handle(label());
	    if (!target && !last) return false;
	    if (!target || target->get_type_code() != vpiClassTypespec) {
		  yyerror("invalid class typedef target");
		  compile_errors += 1;
		  return true;
	    }
	    obj_->set_class_target(target);
	    return true;
      }
    private:
      __vpiTypedefTypespec*obj_;
};

vpiHandle vpip_make_interface_typespec(const char*defname, const char*modport)
{
      return new __vpiTypedefTypespec(vpiInterfaceTypespec, 0, defname, modport);
}

void compile_typedef(char*name, long type, char*defname, char*modport)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiTypedefTypespec*obj = new __vpiTypedefTypespec(
	    static_cast<int>(type), name, defname, modport);
      vpip_attach_to_current_scope(obj);
      if (static_cast<int>(type) == vpiClassTypespec && defname && *defname)
	    resolv_submit(new class_typedef_link(defname, obj));
      else
	    delete[] defname;
      delete[] name;
      delete[] modport;
}

class __vpiNettypeDecl : public __vpiHandle {
    public:
      __vpiNettypeDecl(__vpiScope*scope, const char*name,
                       const char*alias, const char*with)
      : scope_(scope), name_(vpip_name_string(name)),
        alias_(vpip_name_string(alias)), with_(vpip_name_string(with)) { }
      int get_type_code(void) const override { return vpiNettypeDecl; }
      char* vpi_get_str(int code) override
      {
            if (code == vpiName) return const_cast<char*>(name_);
            return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
            if (code == vpiNetTypedefAlias && alias_ && *alias_) {
                  for (size_t idx = 0; idx < scope_->intern.size(); ++idx) {
                        vpiHandle item = scope_->intern[idx];
                        if (item->get_type_code() == vpiNettypeDecl
                            && strcmp(item->vpi_get_str(vpiName), alias_) == 0)
                              return item;
                  }
            }
            if (code == vpiWith && with_ && *with_) {
                  std::string path = scope_->vpi_get_str(vpiFullName);
                  if (!path.empty()) path += ".";
                  path += with_;
                  return vpi_handle_by_name(
                        reinterpret_cast<PLI_BYTE8*>(const_cast<char*>(path.c_str())),
                        0);
            }
            return __vpiHandle::vpi_handle(code);
      }
    private:
      __vpiScope*scope_;
      const char*name_;
      const char*alias_;
      const char*with_;
};

/*
 * A concurrent property declaration owned by a scope (IEEE 1800-2017
 * 37.49, 1800-2023 37.51). It has no simulation storage; VPI observes its
 * identity, name, full name and owning scope.
 */
class __vpiPropertyFormalDecl : public __vpiHandle {
    public:
      __vpiPropertyFormalDecl(vpiHandle parent, __vpiScope*scope,
			      const char*name, int direction,
			      const std::string&parent_full)
      : parent_(parent), scope_(scope), name_(vpip_name_string(name)),
	 direction_(direction), parent_full_(parent_full), typespec_(0),
	 expression_(0) { }
      int get_type_code(void) const override { return vpiPropFormalDecl; }
      int vpi_get(int code) override
      {
	    if (code == vpiDirection) return direction_;
	    return __vpiHandle::vpi_get(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    if (code == vpiFullName) {
		  std::string path = !parent_full_.empty()
			? parent_full_
			: (scope_ ? scope_->vpi_get_str(vpiFullName) : "");
		  if (!path.empty()) path += ".";
		  path += name_;
		  return simple_set_rbuf_str(path.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    if (code == vpiTypespec) return typespec_;
	    if (code == vpiExpr) return expression_;
	    return __vpiHandle::vpi_handle(code);
      }
      void set_typespec(vpiHandle spec) { typespec_ = spec; }
      void set_expression(vpiHandle expr) { expression_ = expr; }
    private:
      vpiHandle parent_;
      __vpiScope*scope_;
      const char*name_;
      int direction_;
      std::string parent_full_;
      vpiHandle typespec_;
      vpiHandle expression_;
};

class __vpiPropertyDecl : public __vpiHandle {
    public:
      __vpiPropertyDecl(__vpiScope*scope, const char*name,
			vpiHandle parent = nullptr,
			const std::string&parent_full = std::string())
      : scope_(scope), name_(vpip_name_string(name)), parent_(parent),
	 parent_full_(parent_full) { }
      int get_type_code(void) const override { return vpiPropertyDecl; }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    if (code == vpiFullName) {
		  std::string path = !parent_full_.empty()
			? parent_full_
			: (scope_ ? scope_->vpi_get_str(vpiFullName) : "");
		  /* Package scopes end in "::", everything else needs a dot. */
		  if (!path.empty() && path.compare(path.size() >= 2
						  ? path.size()-2 : 0, 2, "::") != 0)
			path += ".";
		  path += name_;
		  return simple_set_rbuf_str(path.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_ ? parent_ : scope_;
	    if (code == vpiScope) return scope_;
	    return __vpiHandle::vpi_handle(code);
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiPropFormalDecl || formal_decls_.empty()) return 0;
	    vpiHandle*args = static_cast<vpiHandle*>(
		  calloc(formal_decls_.size(), sizeof(vpiHandle)));
	    for (size_t idx = 0 ; idx < formal_decls_.size() ; idx += 1)
		  args[idx] = formal_decls_[idx];
	    return vpip_make_iterator(formal_decls_.size(), args, true);
      }
      void add_formal(vpiHandle formal) { formal_decls_.push_back(formal); }
      __vpiPropertyFormalDecl* last_formal() const
      { return formal_decls_.empty() ? 0
		: dynamic_cast<__vpiPropertyFormalDecl*>(formal_decls_.back()); }
      __vpiPropertyFormalDecl* formal(unsigned idx) const
      { return idx < formal_decls_.size()
		? dynamic_cast<__vpiPropertyFormalDecl*>(formal_decls_[idx])
		: 0; }
    private:
      __vpiScope*scope_;
      const char*name_;
      vpiHandle parent_;
      std::string parent_full_;
      std::vector<vpiHandle> formal_decls_;
};

static __vpiPropertyDecl* last_property_decl_ = nullptr;
static __vpiScope* last_property_decl_scope_ = nullptr;

static void set_last_property_decl_(__vpiScope*scope, __vpiPropertyDecl*decl)
{
      last_property_decl_ = decl;
      last_property_decl_scope_ = scope;
}

static __vpiPropertyDecl* owner_property_decl_(__vpiScope*scope)
{
      if (last_property_decl_scope_ == scope && last_property_decl_)
	    return last_property_decl_;
      for (size_t idx = scope->intern.size() ; idx-- > 0 ; ) {
	    __vpiPropertyDecl*owner =
		  dynamic_cast<__vpiPropertyDecl*>(scope->intern[idx]);
	    if (owner) return owner;
      }
      return nullptr;
}

void compile_property_decl(char*name)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiPropertyDecl*decl = new __vpiPropertyDecl(scope, name);
      vpip_attach_to_current_scope(decl);
      set_last_property_decl_(scope, decl);
      delete[] name;
}

void compile_property_decl_label(char*label, char*name)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiPropertyDecl*decl = new __vpiPropertyDecl(scope, name);
      vpip_attach_to_current_scope(decl);
      compile_vpi_symbol(label, decl);
      set_last_property_decl_(scope, decl);
      free(label);
      delete[] name;
}

void compile_property_formal_decl(char*name, int direction)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiPropertyDecl*owner = owner_property_decl_(scope);
      if (owner && direction == vpiInput && name && *name) {
	    const char*prop_full = owner->vpi_get_str(vpiFullName);
	    owner->add_formal(new __vpiPropertyFormalDecl(
		  owner, scope, name, direction, prop_full ? prop_full : ""));
      }
      delete[] name;
}

void compile_property_formal_expr(unsigned prop_idx, unsigned formal_idx,
				  unsigned argc, vpiHandle*argv)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiPropertyDecl*owner = nullptr;
      unsigned count = 0;
      if (scope) {
	    for (size_t idx = 0; idx < scope->intern.size(); idx += 1) {
		  __vpiPropertyDecl*cur =
			dynamic_cast<__vpiPropertyDecl*>(scope->intern[idx]);
		  if (cur && count++ == prop_idx) {
			owner = cur;
			break;
		  }
	    }
      }
      __vpiPropertyFormalDecl*formal = owner
	    ? owner->formal(formal_idx) : nullptr;
      if (!formal || argc == 0) {
	    yyerror("invalid .vpi_property_formal_expr metadata");
	    compile_errors += 1;
	    return;
      }
      formal->set_expression(argv[argc-1]);
}

/*
 * A clocking block declaration owned by a scope (IEEE 1800-2017 14.3 and
 * 37.46, 1800-2023 37.48). It has no simulation storage in this part; VPI
 * observes its identity, name, full name and owning scope. An unnamed
 * declaration is iterable but carries no public name, so the compiler's
 * internal storage key is never exposed.
 */
class __vpiClockingSkew : public __vpiHandle {
    public:
      __vpiClockingSkew(vpiHandle parent, __vpiScope*scope)
      : parent_(parent), scope_(scope) { }
      int get_type_code(void) const override { return vpiDelayControl; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    return __vpiHandle::vpi_handle(code);
      }
    private:
      vpiHandle parent_;
      __vpiScope*scope_;
};

class __vpiClockingEvent : public __vpiHandle {
    public:
      __vpiClockingEvent(vpiHandle parent, __vpiScope*scope,
			 vpiHandle condition)
      : parent_(parent), scope_(scope), condition_(condition) { }
      int get_type_code(void) const override { return vpiEventControl; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    if (code == vpiCondition) return condition_;
	    return __vpiHandle::vpi_handle(code);
      }
    private:
      vpiHandle parent_;
      __vpiScope*scope_;
      vpiHandle condition_;
};

void compile_property_formal_event(unsigned prop_idx, unsigned formal_idx,
				   char*condition_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiPropertyDecl*owner = nullptr;
      unsigned count = 0;
      if (scope) {
	    for (size_t idx = 0; idx < scope->intern.size(); idx += 1) {
		  __vpiPropertyDecl*cur =
			dynamic_cast<__vpiPropertyDecl*>(scope->intern[idx]);
		  if (cur && count++ == prop_idx) {
			owner = cur;
			break;
		  }
	    }
      }
      __vpiPropertyFormalDecl*formal = owner ? owner->formal(formal_idx) : 0;
      vpiHandle condition = condition_label
	    ? compile_vpi_symbol_lookup(condition_label) : 0;
      if (!formal || !condition) {
	    yyerror("invalid .vpi_property_formal_event metadata");
	    compile_errors += 1;
      } else {
	    formal->set_expression(new __vpiClockingEvent(formal, scope, condition));
      }
      free(condition_label);
}

class __vpiClockingBlock : public __vpiHandle {
    public:
      __vpiClockingBlock(__vpiScope*scope, const char*name, bool named)
      : scope_(scope), name_(named ? vpip_name_string(name) : ""),
	 named_(named) { }
      int get_type_code(void) const override { return vpiClockingBlock; }
      int vpi_get(int code) override
      {
	    if (code == vpiInputEdge) return edge_value_(input_edge_);
	    if (code == vpiOutputEdge) return edge_value_(output_edge_);
	    return __vpiHandle::vpi_get(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    if (code == vpiFullName) {
		  std::string path = scope_ ? scope_->vpi_get_str(vpiFullName) : "";
		  if (!named_) return simple_set_rbuf_str(path.c_str());
		  if (!path.empty() && path.compare(path.size() >= 2
						  ? path.size()-2 : 0, 2, "::") != 0)
			path += ".";
		  path += name_;
		  return simple_set_rbuf_str(path.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiScope || code == vpiParent) return scope_;
	    if (code == vpiClockingEvent) return clocking_event_();
	    if (code == vpiInputSkew) {
		  if (!input_skew_) input_skew_ = new __vpiClockingSkew(this, scope_);
		  return input_skew_;
	    }
	    if (code == vpiOutputSkew) {
		  if (!output_skew_) output_skew_ = new __vpiClockingSkew(this, scope_);
		  return output_skew_;
	    }
	    return __vpiHandle::vpi_handle(code);
      }
      vpiHandle vpi_iterate(int code) override
      {
	    const std::vector<vpiHandle>*items = nullptr;
	    if (code == vpiClockingIODecl) items = &io_decls_;
	    else if (code == vpiPropertyDecl) items = &property_decls_;
	    else if (code == vpiSequenceDecl) items = &sequence_decls_;
	    if (!items || items->empty()) return 0;
	    vpiHandle*args = static_cast<vpiHandle*>(
		  calloc(items->size(), sizeof(vpiHandle)));
	    for (size_t idx = 0 ; idx < items->size() ; idx += 1)
		  args[idx] = (*items)[idx];
	    return vpip_make_iterator(items->size(), args, true);
      }
      void add_io_decl(vpiHandle io) { io_decls_.push_back(io); }
      void add_property_decl(vpiHandle prop)
      { property_decls_.push_back(prop); }
      void add_sequence_decl(vpiHandle seq)
      { sequence_decls_.push_back(seq); }
      __vpiScope* owning_scope() const { return scope_; }
      bool is_named() const { return named_; }
      void set_edges(int input_edge, int output_edge)
      { input_edge_ = input_edge; output_edge_ = output_edge; }
      vpiHandle clocking_event() const { return event_handle_; }
      void set_clocking_event(vpiHandle event) { event_handle_ = event; }
    private:
      static int edge_value_(int edge)
      {
	    if (edge == 1) return vpiPosedge;
	    if (edge == 2) return vpiNegedge;
	    if (edge == 3) return vpiAnyEdge;
	    return vpiNoEdge;
      }
      vpiHandle clocking_event_()
      {
	    return event_handle_;
      }
      __vpiScope*scope_;
      const char*name_;
      bool named_;
      int input_edge_ = 0;
      int output_edge_ = 0;
      vpiHandle event_handle_ = nullptr;
      vpiHandle input_skew_ = nullptr;
      vpiHandle output_skew_ = nullptr;
      std::vector<vpiHandle> io_decls_;
      std::vector<vpiHandle> property_decls_;
      std::vector<vpiHandle> sequence_decls_;
};

class __vpiClockingIODecl : public __vpiHandle {
    public:
      __vpiClockingIODecl(__vpiClockingBlock*parent, __vpiScope*scope,
			  const char*name, int direction, const char*target)
      : parent_(parent), scope_(scope), name_(vpip_name_string(name)),
	 direction_(direction),
	 target_(target && *target ? vpip_name_string(target) : nullptr),
	 expr_(nullptr), has_expr_(false) { }
      int get_type_code(void) const override { return vpiClockingIODecl; }
      int vpi_get(int code) override
      {
	    if (code == vpiDirection) return direction_;
	    return __vpiHandle::vpi_get(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    if (code == vpiFullName) {
		  const char*base = parent_ ? parent_->vpi_get_str(vpiFullName) : "";
		  std::string path = base ? base : "";
		  if (!path.empty()) path += ".";
		  path += name_;
		  return simple_set_rbuf_str(path.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    if (code == vpiExpr) return expr_handle_();
	    return __vpiHandle::vpi_handle(code);
      }
      vpiHandle* expression_slot() { return &expr_; }
      void mark_expression() { has_expr_ = true; }
    private:
      vpiHandle expr_handle_()
      {
	    if (has_expr_) return expr_;
	    if (!target_ || !*target_) return 0;
	    std::string full = scope_ ? scope_->vpi_get_str(vpiFullName) : "";
	    if (!full.empty()) full += ".";
	    full += target_;
	    return vpi_handle_by_name(full.c_str(), 0);
      }
      __vpiClockingBlock*parent_;
      __vpiScope*scope_;
      const char*name_;
      int direction_;
      const char*target_;
      vpiHandle expr_;
      bool has_expr_;
};

void compile_clocking_decl(char*label, int named, char*name)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiClockingBlock*block = new __vpiClockingBlock(scope,
						  name ? name : "", named != 0);
      vpip_attach_to_current_scope(block);
      if (label) compile_vpi_symbol(label, block);
      free(label);
      delete[] name;
}

struct clocking_event_resolv_s : public resolv_list_s {
      clocking_event_resolv_s(char*lab, __vpiClockingBlock*block,
			      unsigned argc, vpiHandle*argv)
      : resolv_list_s(lab), block_(block), argc_(argc), argv_(argv) { }
      ~clocking_event_resolv_s() override { free(argv_); }
      bool resolve(bool mes) override
      {
	    if (!block_ || block_->clocking_event())
		  return finish_invalid_(mes);
	    if (argc_ != 1) {
		  if (!mes) return false;
		  return finish_invalid_(true);
	    }
	    vpiHandle condition = argv_ && argv_[0] ? argv_[0] : nullptr;
	    if (!condition) {
		  if (!mes) return false;
		  return finish_invalid_(true);
	    }
	    block_->set_clocking_event(new __vpiClockingEvent(
		  block_, block_->owning_scope(), condition));
	    return true;
      }
    private:
      bool finish_invalid_(bool mes)
      {
	    if (!mes) return false;
	    fprintf(stderr, "%s:%u: vvp: invalid clocking event record for %s\n",
		    yypath, yyline, label());
	    compile_errors += 1;
	    return true;
      }
      __vpiClockingBlock*block_;
      unsigned argc_;
      vpiHandle*argv_;
};

void compile_clocking_event(char*parent_label, unsigned argc, vpiHandle*argv)
{
      vpiHandle parent = parent_label
	    ? compile_vpi_symbol_lookup(parent_label) : 0;
      __vpiClockingBlock*block = dynamic_cast<__vpiClockingBlock*>(parent);
      char*label = strdup(parent_label ? parent_label : "");
      free(parent_label);
      resolv_submit(new clocking_event_resolv_s(label, block, argc, argv));
}

void compile_clocking_props(int input_edge, int output_edge)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      for (size_t idx = scope->intern.size() ; idx-- > 0 ; ) {
	    __vpiClockingBlock*block =
		  dynamic_cast<__vpiClockingBlock*>(scope->intern[idx]);
	    if (block) {
		  block->set_edges(input_edge, output_edge);
		  break;
	    }
      }
}

static void compile_clocking_property_decl_(char*label, char*name)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      for (size_t idx = scope->intern.size() ; idx-- > 0 ; ) {
	    __vpiClockingBlock*block =
		  dynamic_cast<__vpiClockingBlock*>(scope->intern[idx]);
	    if (block) {
		  const char*block_full = block->vpi_get_str(vpiFullName);
		  __vpiPropertyDecl*decl = new __vpiPropertyDecl(
			scope, name, block, block_full ? block_full : "");
		  block->add_property_decl(decl);
		  if (label) compile_vpi_symbol(label, decl);
		  set_last_property_decl_(scope, decl);
		  break;
	    }
      }
      free(label);
      delete[] name;
}

void compile_clocking_property_decl(char*name)
{
      compile_clocking_property_decl_(0, name);
}

void compile_clocking_property_decl_label(char*label, char*name)
{
      compile_clocking_property_decl_(label, name);
}

void compile_clocking_property_formal_expr(char*label, unsigned formal_idx,
					      unsigned argc, vpiHandle*argv)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiPropertyDecl*owner = label
	    ? dynamic_cast<__vpiPropertyDecl*>(
		  compile_vpi_symbol_lookup(label)) : nullptr;
      free(label);
      __vpiPropertyFormalDecl*formal = owner
	    ? owner->formal(formal_idx) : nullptr;
      if (!formal || argc == 0) {
	    yyerror("invalid .vpi_clocking_property_formal_expr metadata");
	    compile_errors += 1;
	    return;
      }
      formal->set_expression(argv[argc-1]);
}

void compile_clocking_property_formal_event(char*label, unsigned formal_idx,
					       char*condition_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiPropertyDecl*owner = label
	    ? dynamic_cast<__vpiPropertyDecl*>(
		  compile_vpi_symbol_lookup(label)) : nullptr;
      free(label);
      __vpiPropertyFormalDecl*formal = owner ? owner->formal(formal_idx) : 0;
      vpiHandle condition = condition_label
	    ? compile_vpi_symbol_lookup(condition_label) : 0;
      if (!formal || !condition) {
	    yyerror("invalid .vpi_clocking_property_formal_event metadata");
	    compile_errors += 1;
      } else {
	    formal->set_expression(new __vpiClockingEvent(formal, scope,
							   condition));
      }
      free(condition_label);
}

void compile_clocking_io_decl_label(char*block_label, int direction,
				     char*name, char*target, char*expr_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiClockingBlock*block = block_label
	    ? dynamic_cast<__vpiClockingBlock*>(
		  compile_vpi_symbol_lookup(block_label)) : 0;
      if (block_label && !block) {
	    fprintf(stderr, "%s:%u: vvp: invalid clocking block label %s "
		    "for .vpi_clocking_io_decl\n",
		    yypath, yyline, block_label);
	    compile_errors += 1;
      }
      if (!block && scope && !block_label) {
	    for (size_t idx = scope->intern.size() ; idx-- > 0 ; ) {
		  block = dynamic_cast<__vpiClockingBlock*>(scope->intern[idx]);
		  if (block) break;
	    }
      }
      bool valid_dir = direction == vpiInput || direction == vpiOutput
	    || direction == vpiInout;
      if (!block || !valid_dir || !name || !*name) {
	    fprintf(stderr, "%s:%u: vvp: invalid .vpi_clocking_io_decl "
		    "metadata\n", yypath, yyline);
	    compile_errors += 1;
	    free(expr_label);
      } else {
	    __vpiScope*owner = block->owning_scope();
	    __vpiClockingIODecl*decl = new __vpiClockingIODecl(
		  block, owner ? owner : scope, name, direction, target);
	    if (expr_label) {
		  decl->mark_expression();
		  compile_vpi_lookup(decl->expression_slot(), expr_label);
	    }
	    block->add_io_decl(decl);
      }
      free(block_label);
      delete[] name;
      delete[] target;
}

void compile_clocking_io_decl(int direction, char*name, char*target)
{
      compile_clocking_io_decl_label(0, direction, name, target, 0);
}

void compile_nettype_decl(char*name, char*alias, char*with)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiNettypeDecl*obj = new __vpiNettypeDecl(scope, name, alias, with);
      vpip_attach_to_current_scope(obj);
      delete[] name;
      delete[] alias;
      delete[] with;
}

void compile_vpi_import(char*package, char*name)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      scope->imports.push_back(std::make_pair(vpip_name_string(package),
                                              vpip_name_string(name)));
      delete[] package;
      delete[] name;
}

/* Task/function formal declarations are distinct VPI objects from their
   storage signals. Their expression is resolved from the signal label after
   VVP linking, which also lets a ref formal expose its activation's binding. */
class __vpiIODecl : public __vpiHandle {
    public:
      __vpiIODecl(__vpiScope*parent, int direction, const char*name)
      : parent_(parent), direction_(direction), name_(vpip_name_string(name)),
        expr_(0) { }

      int get_type_code(void) const override { return VPI_IODECL_TYPE; }
      int vpi_get(int code) override
      {
            if (code == vpiDirection) {
                  if (direction_ == VPI_REF_DIRECTION) return direction_;
                  if (expr_ && expr_->get_type_code() == vpiVirtualInterfaceVar)
                        return vpiUndefined;
                  return direction_;
            }
            if (expr_ && (code == vpiSize || code == vpiSigned
                          || code == vpiScalar || code == vpiVector))
                  return expr_->vpi_get(code);
            return vpiUndefined;
      }

      char* vpi_get_str(int code) override
      {
            if (code == vpiName || code == vpiFullName)
                  return generic_get_str(code, parent_, name_, 0);
            if (expr_ && code == vpiFile)
                  return expr_->vpi_get_str(code);
            return 0;
      }

      vpiHandle vpi_handle(int code) override
      {
            if (code == vpiParent || code == vpiScope) return parent_;
            if (code == vpiExpr && expr_)
                  return direction_ == VPI_REF_DIRECTION
                        ? vpip_wrap_refobj(expr_) : expr_;
            if (expr_ && (code == vpiTypespec || code == vpiLeftRange
                          || code == vpiRightRange))
                  return expr_->vpi_handle(code);
            return 0;
      }

      vpiHandle vpi_iterate(int code) override
      {
            return expr_ && code == vpiRange ? expr_->vpi_iterate(code) : 0;
      }

      vpiHandle& expression_slot() { return expr_; }

    private:
      __vpiScope*parent_;
      int direction_;
      const char*name_;
      vpiHandle expr_;
};

/* IEEE 1800-2023 37.5, 37.13: a module's I/O declarations. VVP records
   none for a module, so each plain port (vpiPortType vpiPort) with a
   direction yields one, in port order, whose vpiExpr is the port's
   internal net or variable (its vpiLowConn). Made once per module. */
static vpiHandle module_port_iodecls_(__vpiScope*mod)
{
      static map<__vpiScope*, vector<vpiHandle> > made;
      auto found = made.find(mod);
      if (found == made.end()) {
	    vector<vpiPortInfo*> ports;
	    for (vpiHandle item : mod->intern)
		  if (vpiPortInfo*port = dynamic_cast<vpiPortInfo*>(item))
			ports.push_back(port);
	    sort(ports.begin(), ports.end(), [](vpiPortInfo*a, vpiPortInfo*b)
		 { return a->get_index() < b->get_index(); });
	    vector<vpiHandle>&decls = made[mod];
	    for (vpiPortInfo*port : ports) {
		  int dir = port->get_direction();
		  if (port->vpi_get(611 /* vpiPortType */) != vpiPort
		      || (dir != vpiInput && dir != vpiOutput && dir != vpiInout))
			continue;
		  const char*name = port->vpi_get_str(vpiName);
		  if (!name || !*name) continue;
		  __vpiIODecl*decl = new __vpiIODecl(mod, dir, name);
		  decl->expression_slot() = port->vpi_handle(vpiLowConn);
		  decls.push_back(decl);
	    }
	    found = made.find(mod);
      }
      const vector<vpiHandle>&decls = found->second;
      if (decls.empty()) return 0;
      vpiHandle*args = static_cast<vpiHandle*>(
	    calloc(decls.size(), sizeof(vpiHandle)));
      for (unsigned idx = 0; idx < decls.size(); idx += 1)
	    args[idx] = decls[idx];
      return vpip_make_iterator(decls.size(), args, true);
}

class __vpiSequenceKindTypespec : public __vpiHandle {
    public:
      explicit __vpiSequenceKindTypespec(int code) : code_(code) { }
      int get_type_code(void) const override { return code_; }
    private:
      int code_;
};

/* A sequence declaration owned by this scope (IEEE 1800-2017 37.51 /
   2023 37.53). One scope-owned handle per emitted record. */
class __vpiSequenceFormalDecl : public __vpiHandle {
    public:
      __vpiSequenceFormalDecl(vpiHandle parent, __vpiScope*scope,
			      const char*name, int direction,
			      const std::string&parent_full)
      : parent_(parent), scope_(scope), name_(vpip_name_string(name)),
	 direction_(direction), parent_full_(parent_full), typespec_(0),
	 expression_(0) { }
      int get_type_code(void) const override { return vpiSeqFormalDecl; }
      int vpi_get(int code) override
      {
	    if (code == vpiDirection) return direction_;
	    return __vpiHandle::vpi_get(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    if (code == vpiFullName) {
		  std::string path = !parent_full_.empty()
			? parent_full_
			: (scope_ ? scope_->vpi_get_str(vpiFullName) : "");
		  if (!path.empty()) path += ".";
		  path += name_;
		  return simple_set_rbuf_str(path.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    if (code == vpiTypespec) return typespec_;
	    if (code == vpiExpr) return expression_;
	    return __vpiHandle::vpi_handle(code);
      }
      void set_typespec(vpiHandle spec) { typespec_ = spec; }
      void set_expression(vpiHandle expr) { expression_ = expr; }
    private:
      vpiHandle parent_;
      __vpiScope*scope_;
      const char*name_;
      int direction_;
      std::string parent_full_;
      vpiHandle typespec_;
      vpiHandle expression_;
};

/* One occurrence of a named sequence used as a formal default. It has a
   stable scope-owned handle independent of any assertion that may use the
   default, and links to the resolved declaration (IEEE 1800-2017 37.52 /
   2023 37.54). */
class __vpiSequenceInst : public __vpiHandle {
    public:
      explicit __vpiSequenceInst(__vpiScope*scope)
      : scope_(scope), decl_(0) { }

      int get_type_code(void) const override { return vpiSequenceInst; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiSequenceDecl) return decl_;
	    if (code == vpiScope) return scope_;
	    return __vpiHandle::vpi_handle(code);
      }
      char* vpi_get_str(int code) override
      {
	    if ((code == vpiName || code == vpiFullName) && decl_)
		  return decl_->vpi_get_str(code);
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle& decl_slot(void) { return decl_; }

    private:
      __vpiScope*scope_;
      vpiHandle decl_;
};

class __vpiPropertyRef : public __vpiHandle {
    public:
      explicit __vpiPropertyRef(__vpiScope*scope)
      : scope_(scope), decl_(0) { }

      int get_type_code(void) const override { return vpiPropertyInst; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiPropertyDecl) return decl_;
	    if (code == vpiScope) return scope_;
	    return __vpiHandle::vpi_handle(code);
      }
      char* vpi_get_str(int code) override
      {
	    if ((code == vpiName || code == vpiFullName) && decl_)
		  return decl_->vpi_get_str(code);
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle& decl_slot(void) { return decl_; }

    private:
      __vpiScope*scope_;
      vpiHandle decl_;
};

class __vpiSequenceDecl : public __vpiHandle {
    public:
      __vpiSequenceDecl(vpiHandle parent, __vpiScope*scope, const char*name)
      : parent_(parent), scope_(scope), name_(vpip_name_string(name)) { }

      int get_type_code(void) const override { return vpiSequenceDecl; }

      char* vpi_get_str(int code) override
      {
	    if (code == vpiName) return const_cast<char*>(name_);
	    if (code == vpiFullName) {
		  std::string path = parent_
			? parent_->vpi_get_str(vpiFullName) : "";
		  if (!path.empty() && path.compare(path.size() >= 2
						  ? path.size()-2 : 0, 2, "::") != 0)
			path += ".";
		  path += name_;
		  return simple_set_rbuf_str(path.c_str());
	    }
	    return 0;
      }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    return 0;
      }

      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiSeqFormalDecl || formal_decls_.empty()) return 0;
	    vpiHandle*args = static_cast<vpiHandle*>(
		  calloc(formal_decls_.size(), sizeof(vpiHandle)));
	    for (size_t idx = 0 ; idx < formal_decls_.size() ; idx += 1)
		  args[idx] = formal_decls_[idx];
	    return vpip_make_iterator(formal_decls_.size(), args, true);
      }
      void add_formal(vpiHandle formal) { formal_decls_.push_back(formal); }
      __vpiSequenceFormalDecl* last_formal() const
      { return formal_decls_.empty() ? 0
		: dynamic_cast<__vpiSequenceFormalDecl*>(formal_decls_.back()); }
      __vpiSequenceFormalDecl* formal(size_t idx) const
      { return idx < formal_decls_.size()
		? dynamic_cast<__vpiSequenceFormalDecl*>(formal_decls_[idx]) : 0; }

    private:
      vpiHandle parent_;
      __vpiScope*scope_;
      const char*name_;
      std::vector<vpiHandle> formal_decls_;
};

void compile_seq_decl(char*name, char*owner_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || name == 0 || name[0] == 0) {
	    yyerror("invalid .vpi_seq_decl name");
	    compile_errors += 1;
	    delete[] name;
	    free(owner_label);
	    return;
      }
      if (owner_label) {
	    vpiHandle owner = vvp_lookup_handle(owner_label);
	    __vpiClockingBlock*block =
		  dynamic_cast<__vpiClockingBlock*>(owner);
	    if (!block || block->owning_scope() != scope) {
		  yyerror("invalid .vpi_seq_decl clocking owner");
		  compile_errors += 1;
		  delete[] name;
		  free(owner_label);
		  return;
	    }
	    block->add_sequence_decl(new __vpiSequenceDecl(block, scope, name));
      } else {
	    vpip_attach_to_current_scope(new __vpiSequenceDecl(scope, scope, name));
      }
      delete[] name;
      free(owner_label);
}

void compile_seq_decl_label(char*label, char*name)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || name == 0 || name[0] == 0) {
	    yyerror("invalid .vpi_seq_decl name");
	    compile_errors += 1;
	    delete[] name;
	    free(label);
	    return;
      }
      __vpiSequenceDecl*decl = new __vpiSequenceDecl(scope, scope, name);
      vpip_attach_to_current_scope(decl);
      compile_vpi_symbol(label, decl);
      free(label);
      delete[] name;
}

void compile_seq_inst(char*label, char*decl_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || label == 0 || label[0] == 0) {
	    yyerror("invalid .vpi_seq_inst label");
	    compile_errors += 1;
	    free(label);
	    free(decl_label);
	    return;
      }
      __vpiSequenceInst*inst = new __vpiSequenceInst(scope);
      vpip_attach_to_current_scope(inst);
      compile_vpi_symbol(label, inst);
      compile_vpi_lookup(&inst->decl_slot(), decl_label);
      free(label);
}

void compile_prop_inst(char*label, char*decl_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || !label || !*label) {
	    yyerror("invalid .vpi_prop_inst label");
	    compile_errors += 1;
	    free(label);
	    free(decl_label);
	    return;
      }
      __vpiPropertyRef*inst = new __vpiPropertyRef(scope);
      vpip_attach_to_current_scope(inst);
      compile_vpi_symbol(label, inst);
      compile_vpi_lookup(&inst->decl_slot(), decl_label);
      free(label);
}

void compile_clocking_prop_inst(char*label, char*decl_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || !label || !*label) {
	    yyerror("invalid .vpi_clocking_prop_inst label");
	    compile_errors += 1;
	    free(label);
	    free(decl_label);
	    return;
      }
      __vpiPropertyRef*inst = new __vpiPropertyRef(scope);
      compile_vpi_symbol(label, inst);
      compile_vpi_lookup(&inst->decl_slot(), decl_label);
      free(label);
}

void compile_clocking_seq_inst(char*label, char*decl_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || !label || !*label) {
	    yyerror("invalid .vpi_clocking_seq_inst label");
	    compile_errors += 1;
	    free(label);
	    free(decl_label);
	    return;
      }
      __vpiSequenceInst*inst = new __vpiSequenceInst(scope);
      compile_vpi_symbol(label, inst);
      compile_vpi_lookup(&inst->decl_slot(), decl_label);
      free(label);
}

void compile_seq_formal_decl(char*name, int direction)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(scope);
      __vpiSequenceDecl*owner = nullptr;
      for (size_t idx = scope->intern.size() ; idx-- > 0 ; ) {
	    owner = dynamic_cast<__vpiSequenceDecl*>(scope->intern[idx]);
	    if (owner) break;
      }
      if (direction != vpiInput && direction != vpiNoDirection) {
	    yyerror("invalid .vpi_seq_formal_decl direction");
	    compile_errors += 1;
      } else if (owner && name && *name) {
	    const char*seq_full = owner->vpi_get_str(vpiFullName);
	    owner->add_formal(new __vpiSequenceFormalDecl(
		  owner, scope, name, direction, seq_full ? seq_full : ""));
      }
      delete[] name;
}

class seq_formal_type_resolv_t : public resolv_list_s {
    public:
      seq_formal_type_resolv_t(__vpiSequenceFormalDecl*formal, char*text)
      : resolv_list_s(strdup("")), formal_(formal), text_(text) { }
      ~seq_formal_type_resolv_t() override { delete[] text_; }

      bool resolve(bool message_flag) override
      {
	    unsigned width = 0;
	    bool missing = false;
	    vpiHandle spec = vpip_parse_vartype_text(text_, &width, &missing);
	    if (missing && !message_flag) return false;
	    if (!spec) {
		  yyerror("invalid .vpi_seq_formal_type metadata");
		  compile_errors += 1;
		  return true;
	    }
	    formal_->set_typespec(spec);
	    return true;
      }

    private:
      __vpiSequenceFormalDecl*formal_;
      char*text_;
};

void compile_seq_formal_type(int kind, char*text)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiSequenceDecl*owner = nullptr;
      if (scope) {
	    for (size_t idx = scope->intern.size() ; idx-- > 0 ; ) {
		  owner = dynamic_cast<__vpiSequenceDecl*>(scope->intern[idx]);
		  if (owner) break;
	    }
      }
      __vpiSequenceFormalDecl*formal = owner ? owner->last_formal() : nullptr;
      if (!formal || (kind != 1 && kind != 2 && kind != 3)) {
	    yyerror("invalid .vpi_seq_formal_type metadata");
	    compile_errors += 1;
	    delete[] text;
	    return;
      }
      if (kind == 1) {
	    if (!text || !*text) {
		  yyerror("invalid .vpi_seq_formal_type metadata");
		  compile_errors += 1;
		  delete[] text;
		  return;
	    }
	    resolv_submit(new seq_formal_type_resolv_t(formal, text));
	    return;
      }
      static __vpiSequenceKindTypespec seq_spec(vpiSequenceTypespec);
      static __vpiSequenceKindTypespec event_spec(vpiEventTypespec);
      formal->set_typespec(kind == 2 ? &seq_spec : &event_spec);
      delete[] text;
}

void compile_seq_formal_expr(unsigned seq_idx, unsigned formal_idx,
			     unsigned argc, vpiHandle*argv)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiSequenceDecl*owner = nullptr;
      unsigned count = 0;
      if (scope) {
	    for (size_t idx = 0; idx < scope->intern.size(); idx += 1) {
		  __vpiSequenceDecl*cur =
			dynamic_cast<__vpiSequenceDecl*>(scope->intern[idx]);
		  if (cur && count++ == seq_idx) {
			owner = cur;
			break;
		  }
	    }
      }
      __vpiSequenceFormalDecl*formal = owner
	    ? owner->formal(formal_idx) : nullptr;
      if (!formal || argc == 0) {
	    yyerror("invalid .vpi_seq_formal_expr metadata");
	    compile_errors += 1;
	    return;
      }
      formal->set_expression(argv[argc-1]);
}

void compile_seq_formal_event(unsigned seq_idx, unsigned formal_idx,
			      char*condition_label)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiSequenceDecl*owner = nullptr;
      unsigned count = 0;
      if (scope) {
	    for (size_t idx = 0; idx < scope->intern.size(); idx += 1) {
		  __vpiSequenceDecl*cur =
			dynamic_cast<__vpiSequenceDecl*>(scope->intern[idx]);
		  if (cur && count++ == seq_idx) {
			owner = cur;
			break;
		  }
	    }
      }
      __vpiSequenceFormalDecl*formal = owner ? owner->formal(formal_idx) : 0;
      vpiHandle condition = condition_label
	    ? compile_vpi_symbol_lookup(condition_label) : 0;
      if (!formal || !condition) {
	    yyerror("invalid .vpi_seq_formal_event metadata");
	    compile_errors += 1;
      } else {
	    formal->set_expression(new __vpiClockingEvent(formal, scope, condition));
      }
      free(condition_label);
}

class prop_formal_type_resolv_t : public resolv_list_s {
    public:
      prop_formal_type_resolv_t(__vpiPropertyFormalDecl*formal, char*text)
      : resolv_list_s(strdup("")), formal_(formal), text_(text) { }
      ~prop_formal_type_resolv_t() override { delete[] text_; }

      bool resolve(bool message_flag) override
      {
	    unsigned width = 0;
	    bool missing = false;
	    vpiHandle spec = vpip_parse_vartype_text(text_, &width, &missing);
	    if (missing && !message_flag) return false;
	    if (!spec) {
		  yyerror("invalid .vpi_property_formal_type metadata");
		  compile_errors += 1;
		  return true;
	    }
	    formal_->set_typespec(spec);
	    return true;
      }

    private:
      __vpiPropertyFormalDecl*formal_;
      char*text_;
};

void compile_property_formal_type(int kind, char*text)
{
      __vpiScope*scope = vpip_peek_current_scope();
      __vpiPropertyDecl*owner = scope ? owner_property_decl_(scope) : nullptr;
      __vpiPropertyFormalDecl*formal = owner ? owner->last_formal() : nullptr;
      if (!formal || kind < 1 || kind > 4) {
	    yyerror("invalid .vpi_property_formal_type metadata");
	    compile_errors += 1;
	    delete[] text;
	    return;
      }
      if (kind == 1) {
	    if (!text || !*text) {
		  yyerror("invalid .vpi_property_formal_type metadata");
		  compile_errors += 1;
		  delete[] text;
		  return;
	    }
	    resolv_submit(new prop_formal_type_resolv_t(formal, text));
	    return;
      }
      static __vpiSequenceKindTypespec prop_spec(vpiPropertyTypespec);
      static __vpiSequenceKindTypespec seq_spec(vpiSequenceTypespec);
      static __vpiSequenceKindTypespec event_spec(vpiEventTypespec);
      formal->set_typespec(kind == 2 ? &prop_spec
				 : kind == 3 ? &seq_spec : &event_spec);
      delete[] text;
}

void compile_io_decl(long direction, char*name, char*formal)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || (direction != vpiInput && direction != vpiOutput
                     && direction != vpiInout
                     && direction != VPI_REF_DIRECTION)) {
            yyerror("invalid .iodecl direction");
            compile_errors += 1;
            delete[] name;
            free(formal);
            return;
      }

      __vpiIODecl*decl = new __vpiIODecl(scope, (int)direction, name);
      compile_vpi_lookup(&decl->expression_slot(), formal);
      vpip_attach_to_current_scope(decl);
      delete[] name;
}


__vpiScope::__vpiScope(const char*nam, const char*tnam, bool auto_flag)
: is_automatic_(auto_flag)
{
      statement_root = 0;
      loop_body = nullptr;
      name_ = vpip_name_string(nam);
      tname_ = vpip_name_string(tnam? tnam : "");
      has_module_array_index_ = false;
      const char *open = strrchr(name_, '[');
      if (open && open[1] != 0) {
	    char *end;
	    long index = strtol(open + 1, &end, 10);
	    if (end != open + 1 && end[0] == ']' && end[1] == 0 &&
	        index >= INT_MIN && index <= INT_MAX) {
		  module_array_index_.set_value(index);
		  has_module_array_index_ = true;
	    }
      }
}

int __vpiScope::vpi_get(int code)
{
      switch (code) {
	  case vpiVisibility:
	    if ((get_type_code() == vpiFunction || get_type_code() == vpiTask)
		&& (!scope || scope->get_type_code() != vpiClassTypespec))
		  return vpiPublicVis;
	    return vpiUndefined;

	  case vpiIndex:
	    if (get_type_code() == vpiModule && has_module_array_index_)
		  return module_array_index_.get_value();
	    return vpiUndefined;

	  case vpiCellInstance:
	    return is_cell? 1 : 0;

	  case vpiDefLineNo:
	    return def_lineno;

	  case vpiLineNo:
	    return lineno;

	  case vpiTimeUnit:
	    return time_units;

	  case vpiTimePrecision:
	    return time_precision;

	  case vpiTopModule:
	    return 0x0 == scope;

          case vpiAutomatic:
	    return is_automatic_? 1 : 0;

	  case vpiJoinType:
	    return join_type;

	  case vpiAccessType:
	    return access_type;

	  case vpiDPIPure:
	    return dpi_cstr == vpiUndefined ? vpiUndefined : dpi_pure;

	  case vpiDPIContext:
	    return dpi_cstr == vpiUndefined ? vpiUndefined : dpi_context;

	  case vpiDPICStr:
	    return dpi_cstr;
      }

      return vpiUndefined;
}


char*__vpiScope::vpi_get_str(int code)
{ return scope_get_str(code, this); }

vpiHandle __vpiScope::vpi_handle(int code)
{ return scope_get_handle(code, this); }

vpiHandle __vpiScope::vpi_iterate(int code)
{ return module_iter(code, this); }

__vpiFunctionReturn::__vpiFunctionReturn(__vpiScope*scope, int func_type,
                                         unsigned width, bool is_2state)
: scope_(scope), type_code_(vpiReg), width_(width), signed_(false)
{
      switch (func_type) {
          case vpiIntFunc:
            type_code_ = vpiIntVar;
            width_ = 32;
            signed_ = true;
            break;
          case vpiRealFunc:
            type_code_ = vpiRealVar;
            width_ = 0;
            break;
          case vpiTimeFunc:
            type_code_ = vpiTimeVar;
            width_ = 64;
            break;
          case vpiSizedSignedFunc:
            signed_ = true;
            type_code_ = is_2state ? vpiBitVar : vpiReg;
            break;
          case vpiSizedFunc:
            type_code_ = is_2state ? vpiBitVar : vpiReg;
            break;
          default:
            /* String and user-defined returns use vpiOtherFunc in the
               runtime scope descriptor. Their dedicated type metadata is
               not currently emitted by the compiler. */
            type_code_ = vpiStringVar;
            width_ = 0;
            break;
      }
}

int __vpiFunctionReturn::vpi_get(int code)
{
      switch (code) {
          case vpiSigned: return signed_;
          case vpiSize: return static_cast<int>(width_);
          case vpiAutomatic: return scope_->vpi_get(vpiAutomatic);
          default: return vpiUndefined;
      }
}

char* __vpiFunctionReturn::vpi_get_str(int code)
{
      return generic_get_str(code, scope_, scope_->scope_name(), NULL);
}

vpiHandle __vpiFunctionReturn::vpi_handle(int code)
{
      if (code == vpiScope || code == vpiParent) return scope_;
      return __vpiHandle::vpi_handle(code);
}


class vpiScopeModule  : public __vpiScope {
    public:
      inline vpiScopeModule(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,false) { }
      int get_type_code(void) const override { return vpiModule; }
      char* vpi_get_str(int code) override
      {
	    switch (code) {
		case vpiLibrary:
		  return simple_set_rbuf_str(library_);
		case vpiCell:
		  return simple_set_rbuf_str(scope_def_name());
		case vpiConfig:
		  return config_ ? simple_set_rbuf_str(config_) : nullptr;
		default:
		  return __vpiScope::vpi_get_str(code);
	    }
      }
      void set_binding(const char*library, const char*config)
      {
	    library_ = vpip_name_string(library);
	    config_ = *config ? vpip_name_string(config) : nullptr;
      }
      void set_definition_key(const char*key)
      {
	    definition_key_ = vpip_name_string(key);
      }
      const char*definition_key() const
      {
	    return definition_key_ ? definition_key_ : scope_def_name();
      }
      const char*coverage_definition_key() const override
      {
	    return definition_key();
      }
      int vpi_get(int code) override
      {
            switch (code) {
                case IEEE_vpiFsmStateCoverage:
                  return vpip_fsm_coverage(VPIP_FSM_GET, false, this, nullptr);
                case IEEE_vpiToggleCoverage: {
                  int value = vpip_toggle_coverage(VPIP_TOGGLE_GET, false,
						   this, nullptr);
                  return value == VPIP_TOGGLE_DISABLED ? 0 : value;
                }
                case IEEE_vpiStatementCoverage:
                  return 0;
                default:
                  return __vpiScope::vpi_get(code);
            }
      }
      std::vector<std::unique_ptr<fsm_state_coverage>> fsms;
    private:
      const char*library_ = "work";
      const char*config_ = nullptr;
      const char*definition_key_ = nullptr;
};

void vpip_add_fsm_state_coverage(__vpiScope*scope, vvp_vpi_callback*filter,
                                bool has_initializer,
                                std::map<std::string, bool> states)
{
      auto*mod = static_cast<vpiScopeModule*>(scope);
      std::unique_ptr<fsm_state_coverage> fsm(new fsm_state_coverage);
      fsm->states = std::move(states);
      filter->add_fsm_state_observer(fsm.get(), has_initializer);
      mod->fsms.push_back(std::move(fsm));
}

int vpip_fsm_coverage(int op, bool hierarchy, vpiHandle instance,
                      const char*definition, int*available)
{
      enum {
	    SV_COV_OVERFLOW = -2, SV_COV_ERROR = -1, SV_COV_NOCOV = 0,
	    SV_COV_OK = 1, SV_COV_PARTIAL = 2
      };
      if (available)
	    *available = 0;
      if (op < VPIP_FSM_START || op > VPIP_FSM_GET_MAX)
	    return SV_COV_ERROR;

      bool root = definition && strcmp(definition, "$root") == 0;
      bool valid_target = false;
      set<__vpiScope*> selected;
      if (instance) {
	    auto*mod = dynamic_cast<vpiScopeModule*>(instance);
	    if (!mod)
		  return SV_COV_ERROR;
	    if (hierarchy)
		  collect_design_module_subtree(mod, true, selected);
	    else
		  selected.insert(mod);
	    valid_target = true;
      } else if (!definition || !*definition) {
	    return SV_COV_ERROR;
      } else if (root) {
	    /* $root itself is a pseudo-scope with no module coverage. */
	    if (hierarchy)
		  for (vpiHandle handle : vpip_root_table)
			if (auto*scope = dynamic_cast<__vpiScope*>(handle))
			      collect_design_module_subtree(scope, true, selected);
	    valid_target = true;
      } else {
	    vector<__vpiScope*> matched;
	    if (!resolve_coverage_definition(definition, matched))
		  return SV_COV_ERROR;
	    for (auto*module : matched) {
		  if (hierarchy)
			collect_design_module_subtree(module, true, selected);
		  else
			selected.insert(module);
	    }
	    valid_target = true;
      }

      bool covered = false;
      bool uncovered = false;
      int total = 0;
      for (__vpiScope*scope : selected) {
	    auto*mod = dynamic_cast<vpiScopeModule*>(scope);
	    if (!mod) continue;
	    covered |= !mod->fsms.empty();
	    uncovered |= mod->fsms.empty();
	    for (const auto&fsm : mod->fsms) {
		  if (op == VPIP_FSM_START || op == VPIP_FSM_STOP) {
			fsm->enabled = op == VPIP_FSM_START;
		  } else if (op == VPIP_FSM_RESET) {
			for (auto&state : fsm->states)
			      state.second = false;
			fsm->hits = 0;
		  } else if (op != VPIP_FSM_CHECK && total >= 0) {
			size_t count = op == VPIP_FSM_GET
				 ? fsm->hits : fsm->states.size();
			total = count > static_cast<size_t>(INT_MAX - total)
			  ? SV_COV_OVERFLOW : total + static_cast<int>(count);
		  }
	    }
      }
      if (!valid_target)
	    return SV_COV_ERROR;
      if (available)
	    *available = covered;
      switch (op) {
	  case VPIP_FSM_CHECK:
	  case VPIP_FSM_START:
	    return covered ? (uncovered ? SV_COV_PARTIAL : SV_COV_OK) : SV_COV_NOCOV;
	  case VPIP_FSM_STOP:
	  case VPIP_FSM_RESET:
	    return SV_COV_OK;
	  default:
	    return total;
      }
}

/* Program-block instance scope (IEEE 1800-2017 clause 24): threads
   whose scope chain includes one of these schedule in the Reactive
   region set. */
class vpiScopeProgram  : public __vpiScope {
    public:
      inline vpiScopeProgram(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,false), index_(vpiUndefined), index_handle_(0)
      {
            const char* open = strrchr(nam, '[');
            if (open && nam[strlen(nam) - 1] == ']') {
                  char* end;
                  errno = 0;
                  long value = strtol(open + 1, &end, 10);
                  if (errno == 0 && end == nam + strlen(nam) - 1 &&
                      value >= INT_MIN && value <= INT_MAX) {
                        index_ = value;
                        index_handle_ = new __vpiDecConst(index_);
                  }
            }
      }
      int get_type_code(void) const override { return vpiProgram; }
      int vpi_get(int code) override
      {
            if (code == vpiIndex) return index_;
            return __vpiScope::vpi_get(code);
      }
      vpiHandle vpi_handle(int code) override
      {
            if (code == vpiIndex) return index_handle_;
            return __vpiScope::vpi_handle(code);
      }
    private:
      int index_;
      vpiHandle index_handle_;
};

struct vpiScopePackage  : public __vpiScope {
      inline vpiScopePackage(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam) { }
      int get_type_code(void) const override { return vpiPackage; }
};

struct vpiScopeTask  : public __vpiScope {
      inline vpiScopeTask(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam) { }
      int get_type_code(void) const override { return vpiTask; }
};

struct vpiScopeTaskAuto  : public __vpiScope {
      inline vpiScopeTaskAuto(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,true) {  }
      int get_type_code(void) const override { return vpiTask; }
};

struct vpiScopeBegin  : public __vpiScope {
      inline vpiScopeBegin(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,false) { }
      int get_type_code(void) const override { return vpiNamedBegin; }
};

class vpiScopeBeginAuto  : public __vpiScope {
    public:
      inline vpiScopeBeginAuto(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,true) {  }
      int get_type_code(void) const override { return vpiNamedBegin; }
};

class vpiScopeLoop : public __vpiScope {
    public:
      vpiScopeLoop(const char*nam, const char*tnam, bool auto_flag,
                   bool shares_parent, int type_code)
      : __vpiScope(nam, tnam, auto_flag), type_code_(type_code)
      { if (shares_parent) set_shares_parent_frame(); }

      int get_type_code(void) const override { return type_code_; }
      int vpi_get(int code) override
      {
            if (code == vpiLocalVarDecls)
                  return type_code_ == vpiFor ? 1 : 0;
            return __vpiScope::vpi_get(code);
      }

    private:
      int type_code_;
};

/* IEEE 1800-2017 27.6 / 2023 27.6: an unnamed generate block receives the
   implicit name genblk<N>. A selected member of an unnamed generate loop
   carries that name plus its index suffix (genblk<N>[<k>]). */
static bool implicit_generate_digit_(char c)
{ return c >= '0' && c <= '9'; }

static bool implicit_generate_name_(const char*nam)
{
      if (!nam || strncmp(nam, "genblk", 6) != 0)
            return false;
      const char*digits = nam + 6;
      if (!implicit_generate_digit_(*digits))
            return false;
      while (implicit_generate_digit_(*digits)) digits += 1;
      if (*digits == '[') {
            digits += 1;
            if (!implicit_generate_digit_(*digits))
                  return false;
            while (implicit_generate_digit_(*digits)) digits += 1;
            if (*digits != ']')
                  return false;
            digits += 1;
      }
      return *digits == 0;
}

struct vpiScopeGenerate  : public __vpiScope {
      inline vpiScopeGenerate(const char*nam, const char*tnam, bool array_member)
      : __vpiScope(nam,tnam), array_member_(array_member) { }
      int get_type_code(void) const override { return vpiGenScope; }
      int vpi_get(int code) override
      {
            if (code == vpiImplicitDecl)
                  return implicit_generate_name_(scope_name())? 1 : 0;
            return __vpiScope::vpi_get(code);
      }
      vpiHandle vpi_handle(int code) override
      {
            if (code == vpiIndex && array_member_ && has_module_array_index_)
                  return &module_array_index_;
            return __vpiScope::vpi_handle(code);
      }
    private:
      bool array_member_;
};

struct vpiScopeFork  : public __vpiScope {
      inline vpiScopeFork(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,false) { }
      int get_type_code(void) const override { return vpiNamedFork; }
};

class vpiScopeForkAuto  : public __vpiScope {
    public:
      inline vpiScopeForkAuto(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,true) {  }
      int get_type_code(void) const override { return vpiNamedFork; }
};

class vpiClassDefinition;

// A lexical class type reference has its own identity and cannot expose
// the members or parameter values of a particular specialization.
class vpiClassReference : public __vpiHandle {
    public:
      explicit vpiClassReference(const char*name) : name_(name) { }
      int get_type_code() const override { return vpiClassTypespec; }
      char* vpi_get_str(int code) override
      {
	    return code == vpiName ? simple_set_rbuf_str(name_.c_str()) : nullptr;
      }
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiParamAssign && !parameters_.empty())
		  return vpip_make_iterator(parameters_.size(), parameters_.data(), false);
	    return nullptr;
      }
      ~vpiClassReference() override
      {
	    for (vpiHandle parameter : parameters_)
		  delete parameter;
      }
      void add_parameter(vpiHandle lhs, vpiHandle rhs, bool by_name)
      {
	    parameters_.push_back(new __vpiParamAssign(this, lhs, rhs, by_name));
      }

      vpiClassDefinition*definition = nullptr;

    private:
      const string name_;
      vector<vpiHandle> parameters_;
};

class vpiClassExtends : public __vpiHandle {
    public:
      explicit vpiClassExtends(const char*name) : base(name) { }
      ~vpiClassExtends() override { free(args_); }
      int get_type_code() const override { return vpiExtends; }
      vpiHandle vpi_handle(int code) override
      {
	    return code == vpiClassTypespec ? &base : nullptr;
      }
      vpiHandle vpi_iterate(int code) override
      {
	    return code == vpiArgument && argc_
		  ? vpip_make_iterator(argc_, args_, false) : nullptr;
      }
      bool set_args(unsigned argc, vpiHandle*args)
      {
	    if (!argc || argc_)
		  return false;
	    argc_ = argc;
	    args_ = args;
	    return true;
      }

      vpiClassReference base;

    private:
      unsigned argc_ = 0;
      vpiHandle*args_ = nullptr;
};

class vpiConstraintDecl : public __vpiHandle {
    public:
      vpiConstraintDecl(__vpiScope*scope, const char*name, bool is_static,
			bool is_pure, bool is_external)
      : scope_(scope), name_(name), is_static_(is_static), is_pure_(is_pure),
	is_external_(is_external) { }

      int get_type_code() const override { return vpiConstraint; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiAutomatic: return !is_static_;
		case vpiVirtual: return is_pure_;
		case vpiAccessType: return is_external_ ? vpiExternAcc : 0;
		default: return __vpiHandle::vpi_get(code);
	    }
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName)
		  return simple_set_rbuf_str(name_.c_str());
	    if (code == vpiFullName) {
		  string fullname = scope_->vpi_get_str(vpiFullName);
		  fullname += "." + name_;
		  return simple_set_rbuf_str(fullname.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }

    private:
      __vpiScope*const scope_;
      const string name_;
      const bool is_static_, is_pure_, is_external_;
};

/* A declared method that has no executable scope in this image (for
 * example a pure virtual prototype). It keeps the declaration visible
 * from vpiMethods without inventing a scope object. */
class vpiClassMethodDecl : public __vpiHandle {
    public:
      vpiClassMethodDecl(__vpiScope*decl, const char*name, bool is_task,
			bool is_static)
      : decl_(decl), name_(vpip_name_string(name)), is_task_(is_task),
	is_static_(is_static) { }
      int get_type_code() const override { return is_task_ ? vpiTask : vpiFunction; }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName || code == vpiFullName)
		  return const_cast<char*>(name_);
	    return __vpiHandle::vpi_get_str(code);
      }
      int vpi_get(int code) override
      {
	    if (code == vpiAutomatic)
		  return is_static_ ? 0 : 1;
	    return __vpiHandle::vpi_get(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiScope)
		  return decl_;
	    return __vpiHandle::vpi_handle(code);
      }

    private:
      __vpiScope*const decl_;
      const char*const name_;
      const bool is_task_, is_static_;
};

/* A lexical member has a declaration and scope, but no value or backing
 * net. In particular, a static member's live signal is a different handle. */
class vpiClassMemberDeclaration : public __vpiHandle {
    public:
      vpiClassMemberDeclaration(vpiHandle definition, __vpiScope*scope,
				const char*name, int kind, unsigned qual,
				bool is_signed, int shape, int size, int array_kind,
				const class_type*layout, size_t slot,
				const class_member_ranges&ranges)
      : definition_(definition), scope_(scope), name_(name), kind_(kind),
	qual_(qual), signed_(is_signed), shape_(shape), size_(size),
	array_kind_(array_kind), layout_(layout), slot_(slot)
      {
	    ranges_.reserve(ranges.size());
	    for (const auto&range : ranges) {
		  if (range.empty)
			ranges_.emplace_back();
		  else
			ranges_.emplace_back(range.left, range.right);
	    }
      }

      __vpiScope* class_member_declaration_scope() const override { return scope_; }
      int get_type_code() const override { return kind_; }
      bool is_event() const { return kind_ == vpiNamedEvent || kind_ == vpiNamedEventArray; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiAutomatic: return !(qual_ & 1);
		case vpiAllocScheme: return vpiOtherScheme;
		case vpiArray:
		case vpiArrayMember: return parent_ != nullptr;
		case vpiSize: return size_;
		default: break;
	    }
	    if (is_event()) return __vpiHandle::vpi_get(code);
	    switch (code) {
		case vpiSigned: return signed_;
		case vpiScalar: return shape_ == 1;
		case vpiVector: return shape_ == 2;
		case vpiArrayType: return array_kind_ ? array_kind_ : vpiUndefined;
		case vpiHasActual:
		case vpiStructUnionMember:
		case vpiPackedArrayMember:
		case vpiIsRandomized: return 0;
		case vpiConstantSelect: return (qual_ & 1) != 0;
		case vpiConstantVariable: return (qual_ & 32) != 0;
		case vpiVisibility:
		  if (qual_ & 4) return vpiLocalVis;
		  if (qual_ & 2) return vpiProtectedVis;
		  return vpiPublicVis;
		case vpiRandType:
		  if (qual_ & 16) return vpiRandC;
		  if (qual_ & 8) return vpiRand;
		  return vpiNotRand;
		default: return __vpiHandle::vpi_get(code);
	    }
      }

      char* vpi_get_str(int code) override
      {
	    if (code == vpiName || (code == vpiFullName && (is_event() || (qual_ & 1))))
		  return generic_get_str(code, scope_, name_.c_str(), nullptr);
	    return nullptr;
      }

      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiScope: return definition_;
		case vpiParent: return parent_;
		case vpiModule:
		  for (auto*scope = scope_; scope; scope = scope->scope)
			if (scope->get_type_code() == vpiModule) return scope;
		  return nullptr;
		case vpiIndex: return parent_ ? &index_ : nullptr;
		case vpiLeftRange:
		case vpiRightRange:
		  return ranges_.empty() ? nullptr : ranges_.front().vpi_handle(code);
		case vpiClassTypespec:
		case vpiTypespec:
		  if (!layout_) return nullptr;
		  if (kind_ == vpiClassVar)
			return vpip_declared_class_typespec(layout_->property_declared_class_type(slot_));
		  if (code == vpiTypespec && kind_ != vpiArrayVar)
			return layout_->property_typespec(slot_);
		  return nullptr;
		default: return nullptr;
	    }
      }

      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiIndex && parent_) return vpip_make_iterator(1, &index_handle_, false);
	    if (code != vpiRange || ranges_.empty()) return nullptr;
	    vpiHandle*args = static_cast<vpiHandle*>(malloc(ranges_.size() * sizeof(vpiHandle)));
	    for (size_t i = 0; i < ranges_.size(); ++i)
		  args[i] = &ranges_[i];
	    return vpip_make_iterator(ranges_.size(), args, true);
      }

      vpiHandle vpi_index(int index) override
      {
	    if (kind_ != vpiNamedEventArray) return nullptr;
	    auto*left = static_cast<__vpiDecConst*>(vpi_handle(vpiLeftRange));
	    auto*right = static_cast<__vpiDecConst*>(vpi_handle(vpiRightRange));
	    if (index < min(left->get_value(), right->get_value())
		|| index > max(left->get_value(), right->get_value())) return nullptr;

	    auto&element = event_elements_[index];
	    if (!element) {
		  string name = name_ + "[" + to_string(index) + "]";
		  element.reset(new vpiClassMemberDeclaration(definition_, scope_, name.c_str(),
				vpiNamedEvent, qual_, false, 0, 0, 0, nullptr, 0, {}));
		  element->parent_ = this;
		  element->index_.set_value(index);
	    }
	    return element.get();
      }

    private:
      vpiHandle const definition_;
      __vpiScope*const scope_;
      const string name_;
      const int kind_;
      const unsigned qual_;
      const bool signed_;
      const int shape_, size_, array_kind_;
      const class_type*const layout_;
      const size_t slot_;
      vector<__vpiRange> ranges_;
      map<int, unique_ptr<vpiClassMemberDeclaration>> event_elements_;
      vpiHandle parent_ = nullptr;
      __vpiDecConst index_;
      vpiHandle index_handle_ = &index_;
};

class vpiClassDefinition : public __vpiHandle {
    public:
      struct method_decl_t {
	    const char*name;
	    bool is_task;
	    bool is_static;
      };
      vpiClassDefinition(__vpiScope*decl, bool is_virtual)
      : decl_(decl), is_virtual_(is_virtual) { }
      ~vpiClassDefinition() override
      {
	    for (vpiHandle constraint : constraints_)
		  delete constraint;
      }

      int get_type_code() const override { return vpiClassDefn; }
      int vpi_get(int code) override
      {
	    if (code == vpiVirtual)
		  return is_virtual_;
	    if (code == vpiAutomatic)
		  return 1; // The default lifetime of class method variables (8.6).
	    return __vpiHandle::vpi_get(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName)
		  return decl_->vpi_get_str(code);
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiScope)
		  return decl_->scope;
	    if (code == vpiExtends)
		  return extends_.get();
	    return __vpiHandle::vpi_handle(code);
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiMethods)
		  return method_iter(false);
	    if (code == vpiInternalScope)
		  return method_iter(true);
	    if (code == vpiClassTypespec)
		  return specializations_.empty() ? nullptr
			: vpip_make_iterator(specializations_.size(),
					     specializations_.data(), false);
	    if (code == vpiClassDefn)
		  return class_definition_iter(decl_);
	    if (code == vpiDerivedClasses)
		  return derived_iterator();
	    if (code == vpiConstraint)
		  return constraints_.empty() ? nullptr
			: vpip_make_iterator(constraints_.size(), constraints_.data(), false);
	    if (code == vpiParameter || code == vpiTypeParameter
		|| code == vpiTypedef)
		  return make_subset_iterator_(code, decl_->intern);
	    if (code == vpiVariables || code == vpiNamedEvent || code == vpiNamedEventArray) {
		  vector<vpiHandle> members;
		  for (const auto&member : members_) {
			if (code == vpiVariables ? !member->is_event() : member->get_type_code() == code)
			      members.push_back(member.get());
		  }
		  if (members.empty()) return nullptr;
		  vpiHandle*args = static_cast<vpiHandle*>(malloc(members.size() * sizeof(vpiHandle)));
		  copy(members.begin(), members.end(), args);
		  return vpip_make_iterator(members.size(), args, true);
	    }
	    return __vpiHandle::vpi_iterate(code);
      }
      void add_method(const char*name, bool is_task, bool is_static)
      {
	    for (const method_decl_t&cur : methods_)
		  if (strcmp(cur.name, name) == 0)
			return;
	    methods_.push_back(method_decl_t{vpip_name_string(name), is_task, is_static});
      }
      void add_specialization(vpiHandle spec)
      { specializations_.push_back(spec); }
      void add_constraint(const char*name, bool is_static, bool is_pure, bool is_external)
      {
	    constraints_.push_back(new vpiConstraintDecl(decl_, name, is_static,
							is_pure, is_external));
      }
      void add_derived(vpiClassDefinition*defn)
      { derived_.insert(defn); }
      void add_member(unique_ptr<vpiClassMemberDeclaration> member)
      { members_.push_back(std::move(member)); }
      vpiClassExtends* extends() const { return extends_.get(); }
      bool create_extends(const char*name)
      {
	    if (extends_)
		  return false;
	    extends_.reset(new vpiClassExtends(name));
	    return true;
      }

    private:
	/* The emitted task/function scope for one declared method, found by
	   name among the immediate children of the class scope. */
      vpiHandle method_scope_(const method_decl_t&method) const
      {
	    const int want = method.is_task ? vpiTask : vpiFunction;
	    for (vpiHandle item : decl_->intern) {
		  if (item->get_type_code() != want)
			continue;
		  const char*name = item->vpi_get_str(vpiName);
		  if (name && strcmp(name, method.name) == 0)
			return item;
	    }
	    return nullptr;
      }
	/* vpiMethods lists every declaration; vpiInternalScope lists only the
	   method scopes this image actually emitted. */
      vpiHandle method_iter(bool scopes_only)
      {
	    vector<vpiHandle> handles;
	    for (const method_decl_t&method : methods_) {
		  vpiHandle scope = method_scope_(method);
		  if (scope)
			handles.push_back(scope);
		  else if (!scopes_only)
			handles.push_back(new vpiClassMethodDecl(
			      decl_, method.name, method.is_task, method.is_static));
	    }
	    if (handles.empty())
		  return nullptr;
	    vpiHandle*args = static_cast<vpiHandle*>(
		  calloc(handles.size(), sizeof(vpiHandle)));
	    for (unsigned idx = 0; idx < handles.size(); idx += 1)
		  args[idx] = handles[idx];
	    return vpip_make_iterator(handles.size(), args, true);
      }

      vpiHandle derived_iterator()
      {
	    set<vpiClassDefinition*> seen{this};
	    vector<vpiHandle> descendants{this};
	    for (size_t idx = 0; idx < descendants.size(); ++idx) {
		  auto*derived = static_cast<vpiClassDefinition*>(descendants[idx]);
		  for (vpiClassDefinition*child : derived->derived_)
			if (seen.insert(child).second)
			      descendants.push_back(child);
	    }
	    descendants.erase(descendants.begin());
	    return make_subset_iterator_(vpiClassDefn, descendants);
      }
    public:
	/* The lexical virtual-interface declarations of this class
	   definition (IEEE 1800-2017 37.30 detail 11). They have no
	   instance binding; the 1800-2005/2009 modes expose them as
	   reference objects (Table 36-10 rows 8-9). */
      vpiHandle vif_declaration_iter();
    private:
      __vpiScope*const decl_;
      const bool is_virtual_;
      vector<method_decl_t> methods_;
      vector<vpiHandle> specializations_;
      vector<vpiHandle> constraints_;
      unique_ptr<vpiClassExtends> extends_;
      set<vpiClassDefinition*> derived_;
      vector<unique_ptr<vpiClassMemberDeclaration>> members_;
      vector<vpiHandle> vif_decl_handles_;
      map<string, vpiHandle> vif_typespec_handles_;
};

vpiHandle vpiClassReference::vpi_handle(int code)
{
      if (code == vpiClassDefn)
	    return definition;
      if (code == vpiExtends && definition && definition->extends())
	    return &definition->extends()->base;
      return nullptr;
}

class vpiScopeClass;

/* IEEE 1800-2017/2023 37.30 detail 11 and 37.32 detail 11: a concrete class
 * typespec exposes the declared virtual-interface member slots before any
 * object exists. A handle describes one declaration (or one fixed-array
 * element). It never reads or writes a live object. */
class __vpiClassVifDecl : public __vpiHandle {
    public:
      __vpiClassVifDecl(vpiScopeClass*scope, const class_type*defn,
			unsigned prop, bool element, int index,
			vpiHandle typespec)
      : scope_(scope), defn_(defn), prop_(prop), element_(element),
	index_(index), typespec_(typespec) { }
      int get_type_code(void) const override { return vpiVirtualInterfaceVar; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      void vpi_get_value(p_vpi_value val) override;
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override;
    private:
      vpiScopeClass*scope_;
      const class_type*defn_;
      unsigned prop_;
      bool element_;
      int index_;
      vpiHandle typespec_;
};

/* A lexical virtual-interface declaration of a class definition. It
 * carries the declaration identity only and cannot resolve an instance. */
class __vpiClassVifDeclLex : public __vpiHandle {
    public:
      __vpiClassVifDeclLex(vpiClassDefinition*defn, const class_type*type,
			   unsigned prop, bool element, int index,
			   vpiHandle typespec)
      : defn_(defn), type_(type), prop_(prop), element_(element),
	index_(index), typespec_(typespec) { }
      int get_type_code(void) const override { return vpiVirtualInterfaceVar; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return 64;
		case vpiSigned: return 0;
		case vpiIndex: return element_ ? index_ : vpiUndefined;
		case vpiAutomatic: return 0;
		default: return __vpiHandle::vpi_get(code);
	    }
      }
      char* vpi_get_str(int code) override
      {
	    const std::string&nm = type_->property_name(prop_);
	    if (code == vpiName)
		  return simple_set_rbuf_str(nm.c_str());
	    if (code == vpiFullName) {
		  std::string full = defn_->vpi_get_str(vpiName);
		  full += "." + nm;
		  return simple_set_rbuf_str(full.c_str());
	    }
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiTypespec) return typespec_;
	    if (code == vpiScope || code == vpiParent)
		  return defn_->vpi_handle(vpiScope);
	    return __vpiHandle::vpi_handle(code);
      }
      void vpi_get_value(p_vpi_value val) override
      { val->format = vpiSuppressVal; }
      vpiHandle vpi_put_value(p_vpi_value, int) override { return 0; }
    private:
      vpiClassDefinition*const defn_;
      const class_type*const type_;
      unsigned prop_;
      bool element_;
      int index_;
      vpiHandle typespec_;
};

class vpiScopeClass : public __vpiScope {
    public:
      vpiScopeClass(const char*nam, const char*tnam, bool linked)
      : __vpiScope(nam,tnam), linked_(linked) { }
      int get_type_code(void) const override { return vpiClassTypespec; }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiExtends)
		  return concrete_ == 0 && definition_ && definition_->extends()
			? &definition_->extends()->base : base_;
	    if (code == vpiClassDefn) {
		  if (linked_)
			return definition_;
		  if (scope) {
			auto defn = scope->classes.find(scope_name());
			if (defn != scope->classes.end())
			      return defn->second;
		  }
	    }
	    return __vpiScope::vpi_handle(code);
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiConstraint)
		  return concrete() && definition_ ? definition_->vpi_iterate(code) : nullptr;
	    if (code == vpiVirtualInterfaceVar)
		  return class_vif_declaration_iter();
	    return __vpiScope::vpi_iterate(code);
      }
      char* vpi_get_str(int code) override
      {
	    if (code == vpiName)
		  return const_cast<char*>(scope_name());
	    // $cast uses the runtime key to distinguish specializations.
	    if (code == vpiDefName && runtime_)
		  return runtime_->vpi_get_str(code);
	    return __vpiScope::vpi_get_str(code);
      }

      bool linked() const { return linked_; }
      bool concrete() const { return concrete_ == 1; }
      vpiClassDefinition* definition() const { return definition_; }
	// Declared virtual-interface members of this concrete typespec.
      vpiHandle class_vif_declaration_iter();
      vpiHandle class_vif_typespec_(const std::string&defname,
				    const std::string&modport);
      bool bind_base(vpiHandle base)
      {
	    if (!concrete() || base_)
		  return false;
	    base_ = base;
	    return true;
      }
      vpiClassDefinition* lexical_definition() const
      { return lexical_definition_.get(); }
      vpiClassDefinition* create_definition(bool is_virtual)
      {
	    lexical_definition_.reset(new vpiClassDefinition(this, is_virtual));
	    return lexical_definition_.get();
      }
      bool set_concrete(bool concrete)
      {
	    if (concrete_ != -1)
		  return false;
	    concrete_ = concrete;
	    return true;
      }
      bool bind_definition(vpiClassDefinition*definition)
      {
	    if (definition_ || (lexical_definition_ && definition != lexical_definition_.get()))
		  return false;
	    definition_ = definition;
	    if (concrete_ == 1)
		  definition_->add_specialization(this);
	    return true;
      }
      bool bind_runtime(class_type*runtime)
      {
	    if (!linked_ || concrete_ != 1 || runtime_ || runtime->class_typespec())
		  return false;
	    runtime_ = runtime;
	    runtime_->set_class_typespec(this);
	    return true;
      }

    private:
      const bool linked_;
      int concrete_ = -1; // No .class/typespec record read yet.
      unique_ptr<vpiClassDefinition> lexical_definition_;
      vpiClassDefinition*definition_ = nullptr;
      class_type*runtime_ = nullptr;
      vpiHandle base_ = nullptr;
	// Cache declaration handles so repeated scans return the same handles.
      std::vector<vpiHandle> vif_decl_handles_;
      std::map<std::string, vpiHandle> vif_typespec_handles_;
};

int __vpiClassVifDecl::vpi_get(int code)
{
      switch (code) {
	  case vpiSize: return 64;
	  case vpiSigned: return 0;
	  case vpiIndex: return element_ ? index_ : vpiUndefined;
	  case vpiAutomatic: return 0;
	  default: return __vpiHandle::vpi_get(code);
      }
}

char* __vpiClassVifDecl::vpi_get_str(int code)
{
      const std::string&nm = defn_->property_name(prop_);
      if (code == vpiName) {
	    char*buf = (char*)need_result_buf(nm.size()+1, RBUF_STR);
	    strcpy(buf, nm.c_str());
	    return buf;
      }
      if (code == vpiFullName) {
	    const char*scope_name = scope_->vpi_get_str(vpiFullName);
	    std::string full = std::string(scope_name ? scope_name : "") + "." + nm;
	    char*buf = (char*)need_result_buf(full.size()+1, RBUF_STR);
	    strcpy(buf, full.c_str());
	    return buf;
      }
      return __vpiHandle::vpi_get_str(code);
}

vpiHandle __vpiClassVifDecl::vpi_handle(int code)
{
      switch (code) {
	  case vpiTypespec: return typespec_;
	  case vpiScope: return scope_;
	  case vpiParent: return scope_;
	  default: return __vpiHandle::vpi_handle(code);
      }
}

void __vpiClassVifDecl::vpi_get_value(p_vpi_value val)
{
	/* A declaration handle must not read an arbitrary object. */
      val->format = vpiSuppressVal;
}

vpiHandle __vpiClassVifDecl::vpi_put_value(p_vpi_value, int)
{
      return 0;
}

vpiHandle vpiScopeClass::class_vif_typespec_(const std::string&defname,
					     const std::string&modport)
{
      if (defname.empty()) return nullptr;
      std::string key = defname;
      key += '\001';
      key += modport;
      auto found = vif_typespec_handles_.find(key);
      if (found != vif_typespec_handles_.end()) return found->second;
      vpiHandle spec = vpip_make_interface_typespec(
	    defname.c_str(), modport.empty() ? nullptr : modport.c_str());
      vif_typespec_handles_[key] = spec;
      return spec;
}

vpiHandle vpiScopeClass::class_vif_declaration_iter()
{
      if (!concrete() || !runtime_) return nullptr;
      if (vif_decl_handles_.empty()) {
	    const class_type*defn = runtime_;
	    for (unsigned idx = 0; idx < defn->property_count(); idx += 1) {
		  if (!defn->property_is_virtual_interface(idx)) continue;
		  vpiHandle typespec = defn->property_typespec(idx);
		  if (!typespec)
			typespec = class_vif_typespec_(
			      defn->property_interface_defname(idx),
			      defn->property_interface_modport(idx));
		  const std::vector<std::pair<int,int> >&dims =
			defn->property_dimensions(idx);
		  if (dims.empty()) {
			vif_decl_handles_.push_back(
			      new __vpiClassVifDecl(this, defn, idx, false, 0, typespec));
			continue;
		  }
		  const int left = dims[0].first;
		  const int right = dims[0].second;
		  const int lo = left < right ? left : right;
		  const int hi = left < right ? right : left;
		  for (int index = lo; index <= hi; index += 1) {
			vif_decl_handles_.push_back(
			      new __vpiClassVifDecl(this, defn, idx, true, index, typespec));
			if (index == INT_MAX) break;
		  }
	    }
      }
      if (vif_decl_handles_.empty()) return nullptr;
      unsigned count = vif_decl_handles_.size();
      vpiHandle*args = static_cast<vpiHandle*>(calloc(count, sizeof(vpiHandle)));
      for (unsigned idx = 0; idx < count; idx += 1)
	    args[idx] = vif_decl_handles_[idx];
      return vpip_make_iterator(count, args, true);
}

/* The class_type that owns a lexical class definition is the one the
 * enclosing scope registered under the class name during elaboration. */
static const class_type* lexical_class_layout(__vpiScope*decl)
{
      if (!decl || !decl->scope) return nullptr;
      auto found = decl->scope->classes.find(decl->scope_name());
      return found == decl->scope->classes.end() ? nullptr : found->second;
}

vpiHandle vpiClassDefinition::vif_declaration_iter()
{
      if (vif_decl_handles_.empty()) {
	    const class_type*type = lexical_class_layout(decl_);
	    if (!type) return nullptr;
	    for (unsigned idx = 0; idx < type->property_count(); idx += 1) {
		  if (!type->property_is_virtual_interface(idx)) continue;
		  vpiHandle typespec = type->property_typespec(idx);
		  if (!typespec) {
			const std::string&defname =
			      type->property_interface_defname(idx);
			const std::string&modport =
			      type->property_interface_modport(idx);
			if (!defname.empty()) {
			      std::string key = defname;
			      key += '\001';
			      key += modport;
			      auto found = vif_typespec_handles_.find(key);
			      if (found != vif_typespec_handles_.end())
				    typespec = found->second;
			      else {
				    typespec = vpip_make_interface_typespec(
					  defname.c_str(),
					  modport.empty() ? nullptr : modport.c_str());
				    vif_typespec_handles_[key] = typespec;
			      }
			}
		  }
		  const std::vector<std::pair<int,int> >&dims =
			type->property_dimensions(idx);
		  if (dims.empty()) {
			vif_decl_handles_.push_back(new __vpiClassVifDeclLex(
			      this, type, idx, false, 0, typespec));
			continue;
		  }
		  const int left = dims[0].first;
		  const int right = dims[0].second;
		  const int lo = left < right ? left : right;
		  const int hi = left < right ? right : left;
		  for (int index = lo; index <= hi; index += 1) {
			vif_decl_handles_.push_back(new __vpiClassVifDeclLex(
			      this, type, idx, true, index, typespec));
			if (index == INT_MAX) break;
		  }
	    }
      }
      if (vif_decl_handles_.empty()) return nullptr;
      unsigned count = vif_decl_handles_.size();
      vpiHandle*args = static_cast<vpiHandle*>(calloc(count, sizeof(vpiHandle)));
      for (unsigned idx = 0; idx < count; idx += 1)
	    args[idx] = vif_decl_handles_[idx];
      return vpip_make_iterator(count, args, true);
}

vpiHandle vpip_lexical_vif_iter(vpiHandle defn)
{
      auto*decl = dynamic_cast<vpiClassDefinition*>(defn);
      return decl ? decl->vif_declaration_iter() : nullptr;
}

static vpiHandle class_definition_iter(__vpiScope*scope)
{
      vector<vpiHandle> definitions;
      for (vpiHandle item : scope->intern)
	    if (auto*cls = dynamic_cast<vpiScopeClass*>(item))
		  if (auto*defn = cls->lexical_definition())
			definitions.push_back(defn);
      return make_subset_iterator_(vpiClassDefn, definitions);
}

vpiHandle vpip_declared_class_typespec(const class_type*type)
{
      if (!type)
	    return nullptr;
      if (vpiHandle typespec = type->class_typespec())
	    return typespec;

      // VVP images without explicit links used the record's scope and name.
      string name = type->scope_path();
      if (!name.empty())
	    name += ".";
      name += type->class_name();
      auto*scope = dynamic_cast<vpiScopeClass*>(vpi_handle_by_name(name.c_str(), nullptr));
      return scope && !scope->linked() ? scope : nullptr;
}

void compile_vpi_class_defn(char*label, uint64_t is_virtual)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      if (!scope || !scope->linked() || scope->lexical_definition()
	  || is_virtual > 1 || vvp_lookup_handle(label)) {
	    yyerror("invalid .class/defn record");
      } else {
	    vpiHandle defn = scope->create_definition(is_virtual);
	    compile_vpi_symbol(label, defn);
	    class_definitions.push_back(defn);
      }
      free(label);
}

void compile_vpi_class_method(char*name, uint64_t is_task, uint64_t is_static)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      auto*defn = scope ? scope->lexical_definition() : nullptr;
      if (!defn || !name || !*name || is_task > 1 || is_static > 1) {
	    yyerror("invalid .class/method record");
	    compile_errors += 1;
      } else {
	    defn->add_method(name, is_task != 0, is_static != 0);
      }
      delete[] name;
}

void compile_vpi_class_constraint(char*name, uint64_t is_static,
				  uint64_t is_pure, uint64_t is_external)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      auto*defn = scope ? scope->lexical_definition() : nullptr;
      if (!defn || !*name || is_static > 1 || is_pure > 1 || is_external > 1
	  || (is_pure && is_external)) {
	    yyerror("invalid .class/constraint record");
	    compile_errors += 1;
      } else {
	    defn->add_constraint(name, is_static, is_pure, is_external);
      }
      delete[] name;
}

void compile_vpi_class_member(char*name, int64_t kind, uint64_t qual,
			      uint64_t is_signed, uint64_t shape, uint64_t size,
			      uint64_t array_kind, char*layout_label, uint64_t slot,
			      class_member_ranges*member_ranges)
{
      unique_ptr<char[]> member_name(name);
      unique_ptr<class_member_ranges> ranges(member_ranges);
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      auto*definition = scope ? scope->lexical_definition() : nullptr;
      auto*layout = layout_label ? dynamic_cast<class_type*>(vvp_lookup_handle(layout_label))
				 : nullptr;
      bool bad_layout = layout_label && (!layout || slot >= layout->property_count());
      free(layout_label);

      bool event = kind == vpiNamedEvent || kind == vpiNamedEventArray;
      if (!definition || bad_layout || qual > 63 || is_signed > 1 || shape > 2
	  || kind < vpiUndefined || kind > INT_MAX
	  || (!event && kind != vpiUndefined && !is_variable_type_code(kind))
	  || array_kind > vpiQueueArray || ((kind == vpiArrayVar) != (array_kind != 0))
	  || (event && (layout || qual > 1))
	  || (kind == vpiNamedEvent && !ranges->empty())
	  || (kind == vpiNamedEventArray && (ranges->size() != 1 || ranges->front().empty))) {
	    yyerror("invalid .class/member record");
	    compile_errors += 1;
	    return;
      }

      int member_size = size <= INT_MAX ? static_cast<int>(size) : vpiUndefined;
      definition->add_member(unique_ptr<vpiClassMemberDeclaration>(
	    new vpiClassMemberDeclaration(definition, scope, name, kind, qual,
		  is_signed, shape, member_size, array_kind, layout, slot, *ranges)));
}

class class_definition_link : public resolv_list_s {
    public:
      class_definition_link(char*label, vpiScopeClass*scope)
      : resolv_list_s(label), scope_(scope) { }
      bool resolve(bool last) override
      {
	    vpiHandle target = vvp_lookup_handle(label());
	    if (!target && !last)
		  return false;
	    auto*defn = dynamic_cast<vpiClassDefinition*>(target);
	    if (!defn || !scope_->bind_definition(defn)) {
		  fprintf(stderr, "vvp: invalid .class/typespec definition '%s'\n", label());
		  compile_errors += 1;
	    }
	    return true;
      }
    private:
      vpiScopeClass*scope_;
};

void compile_vpi_class_typespec(char*label, uint64_t concrete)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      if (!scope || !scope->linked() || concrete > 1 || !scope->set_concrete(concrete)) {
	    yyerror("invalid .class/typespec record");
	    free(label);
	    return;
      }
      resolv_submit(new class_definition_link(label, scope));
}

class class_extends_link : public resolv_list_s {
    public:
      class_extends_link(char*label, vpiClassDefinition*derived)
      : resolv_list_s(label), derived_(derived) { }
      bool resolve(bool last) override
      {
	    vpiHandle target = vvp_lookup_handle(label());
	    if (!target && !last)
		  return false;
	    if (auto*defn = dynamic_cast<vpiClassDefinition*>(target)) {
		  derived_->extends()->base.definition = defn;
		  defn->add_derived(derived_);
	    } else {
		  fprintf(stderr, "vvp: invalid .class/extends definition '%s'\n", label());
		  compile_errors += 1;
	    }
	    return true;
      }
    private:
      vpiClassDefinition*derived_;
};

void compile_vpi_class_extends(char*base, char*name)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      auto*decl = scope ? scope->lexical_definition() : nullptr;
      if (!decl || !*name || !decl->create_extends(name)) {
	    yyerror("invalid .class/extends record");
	    free(base);
      } else if (base) {
	    resolv_submit(new class_extends_link(base, decl));
      }
      free(name);
}

class class_base_link : public resolv_list_s {
    public:
      class_base_link(char*label, vpiScopeClass*derived)
      : resolv_list_s(label), derived_(derived) { }
      bool resolve(bool last) override
      {
	    vpiHandle target = vvp_lookup_handle(label());
	    auto*base = dynamic_cast<vpiScopeClass*>(target);
	    if ((!target || (base && (!base->definition() || !derived_->definition()))) && !last)
		  return false;
	    if (base && base->concrete() && base->definition()
		&& derived_->definition() && derived_->bind_base(base)) {
		  base->definition()->add_derived(derived_->definition());
	    } else {
		  fprintf(stderr, "vvp: invalid .class/base typespec '%s'\n", label());
		  compile_errors += 1;
	    }
	    return true;
      }
    private:
      vpiScopeClass*derived_;
};

void compile_vpi_class_base(char*base, char*builtin_name)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      if (!scope || !scope->linked() || !scope->concrete()) {
	    yyerror("invalid .class/base record");
	    free(base);
      } else if (builtin_name) {
	    static map<string, unique_ptr<vpiClassReference>> builtins;
	    auto&typespec = builtins[base];
	    if (!typespec)
		  typespec.reset(new vpiClassReference(builtin_name));
	    if (!scope->bind_base(typespec.get()))
		  yyerror("duplicate .class/base record");
	    free(base);
      } else {
	    resolv_submit(new class_base_link(base, scope));
      }
      free(builtin_name);
}

void compile_vpi_class_ctor(char*label, unsigned argc, vpiHandle*argv)
{
      auto*decl = dynamic_cast<vpiClassDefinition*>(vvp_lookup_handle(label));
      __vpiScope*ctor = vpip_peek_current_scope();
      auto*owner = ctor ? dynamic_cast<vpiScopeClass*>(ctor->scope) : nullptr;
      if (!owner || !decl || owner->lexical_definition() != decl
	  || ctor->get_type_code() != vpiFunction || !decl->extends()
	  || !decl->extends()->set_args(argc, argv)) {
	    yyerror("invalid .class/ctor record");
	    // Argument label lookups may still hold addresses inside argv.
      }
      free(label);
}

class class_base_param_link : public resolv_list_s {
    public:
      class_base_param_link(char*label, vpiClassReference&base, bool by_name,
			    unsigned argc, vpiHandle*argv)
      : resolv_list_s(label), base_(base), by_name_(by_name), argc_(argc), argv_(argv) { }
      ~class_base_param_link() override { free(argv_); }
      bool resolve(bool last) override
      {
	    vpiHandle lhs = vvp_lookup_handle(label());
	    vpiHandle rhs = argc_ ? argv_[0] : nullptr;
	    if ((!lhs || !base_.definition || (argc_ && !rhs)) && !last)
		  return false;
	    if (!lhs || lhs->get_type_code() != vpiParameter || !base_.definition
		|| (argc_ && !rhs)) {
		  fprintf(stderr, "vvp: invalid .class/param formal '%s'\n", label());
		  compile_errors += 1;
	    } else {
		  base_.add_parameter(lhs, rhs, by_name_);
	    }
	    return true;
      }
    private:
      vpiClassReference&base_;
      bool by_name_;
      unsigned argc_;
      vpiHandle*argv_;
};

void compile_vpi_class_param(char*label, uint64_t by_name, unsigned argc, vpiHandle*argv)
{
      auto*scope = dynamic_cast<vpiScopeClass*>(vpip_peek_current_scope());
      auto*decl = scope ? scope->lexical_definition() : nullptr;
      if (!decl || !decl->extends() || argc > 1 || by_name > 1) {
	    yyerror("invalid .class/param record");
	    free(label);
      } else {
	    resolv_submit(new class_base_param_link(label, decl->extends()->base,
						  by_name, argc, argv));
      }
}

class class_runtime_link : public resolv_list_s {
    public:
      class_runtime_link(char*label, class_type*runtime)
      : resolv_list_s(label), runtime_(runtime) { }
      bool resolve(bool last) override
      {
	    vpiHandle target = vvp_lookup_handle(label());
	    if (!target && !last)
		  return false;
	    auto*scope = dynamic_cast<vpiScopeClass*>(target);
	    if (!scope || !scope->bind_runtime(runtime_)) {
		  fprintf(stderr, "vvp: invalid .class/runtime scope '%s'\n", label());
		  compile_errors += 1;
	    }
	    return true;
      }
    private:
      class_type*runtime_;
};

void compile_vpi_class_runtime(char*label, char*scope)
{
      auto*runtime = dynamic_cast<class_type*>(vvp_lookup_handle(label));
      if (!runtime || runtime->is_struct_type() || runtime->is_covergroup()) {
	    yyerror("invalid .class/runtime record");
	    free(scope);
      } else {
	    resolv_submit(new class_runtime_link(scope, runtime));
      }
      free(label);
}

/* M12: interface instance scope (IEEE 1800-2017 clause 25). */
struct vpiScopeInterface  : public __vpiScope {
      inline vpiScopeInterface(const char*nam, const char*tnam)
      : __vpiScope(nam,tnam,false), index_(0), has_index_(false)
      {
	    /* Interface array elements are emitted with their elaborated index
	       appended to the scope name (for example, "bus[3]"). */
	    const char*open = strrchr(nam, '[');
	    if (open && nam[strlen(nam)-1] == ']') {
		  char*end;
		  errno = 0;
		  long value = strtol(open + 1, &end, 10);
		  if (!errno && end == nam + strlen(nam) - 1 &&
		      value >= INT_MIN && value <= INT_MAX) {
			index_.set_value((int)value);
			has_index_ = true;
		  }
	    }
      }
      int get_type_code(void) const override { return vpiInterface; }
      int vpi_get(int code) override
      {
	    if (code == vpiIndex && has_index_)
		  return index_.get_value();
	    return __vpiScope::vpi_get(code);
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiIndex && has_index_)
		  return &index_;
	    return __vpiScope::vpi_handle(code);
      }

    private:
      __vpiDecConst index_;
      bool has_index_;
};

/* M12: a modport declaration of an interface. M12-6 adds the port
   list: vpi_iterate(vpiIODecl) yields one handle per modport port
   with its declared direction (vpi_get(vpiDirection)). */
class __vpiModport;

class __vpiModportIO : public __vpiHandle {
    public:
      __vpiModportIO(__vpiModport*parent, const std::string&name, int dir)
      : parent_(parent), name_(name), dir_(dir) { }

      int get_type_code(void) const override { return vpiIODecl; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiDirection: return dir_;
		default: return vpiUndefined;
	    }
      }

      char* vpi_get_str(int code) override;

      vpiHandle vpi_handle(int code) override;

    private:
      __vpiModport*parent_;
      std::string name_;
      int dir_;
};

class __vpiModport : public __vpiHandle {
    public:
      __vpiModport(__vpiScope*scope, const char*name)
      : scope_(scope), name_(name) { }

      int get_type_code(void) const override { return vpiModport; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiLineNo: return 0;
		case vpiSize: return (int)ports_.size();
		default: return vpiUndefined;
	    }
      }

      char* vpi_get_str(int code) override
      { return generic_get_str(code, scope_, name_, NULL); }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiScope || code == vpiParent
		|| code == vpiInterface || code == vpiModule)
		  return scope_;
	    return 0;
      }

      vpiHandle vpi_iterate(int code) override
      {
	    if ((code != vpiIODecl && code != VPI_IODECL_LEGACY) || ports_.empty())
		  return 0;
	    vpiHandle*args = (vpiHandle*)malloc(ports_.size() * sizeof(vpiHandle));
	    for (size_t idx = 0 ; idx < ports_.size() ; idx += 1)
		  args[idx] = ports_[idx];
	    return vpip_make_iterator((unsigned)ports_.size(), args, true);
      }

      void add_port(const std::string&pname, int dir)
      { ports_.push_back(new __vpiModportIO(this, pname, dir)); }

      const char*name() const { return name_; }

    private:
      __vpiScope*scope_;
      const char*name_;
      std::vector<__vpiModportIO*> ports_;
};

char* __vpiModportIO::vpi_get_str(int code)
{
      switch (code) {
	  case vpiName: {
		char*rbuf = (char*)need_result_buf(name_.size()+1, RBUF_STR);
		strcpy(rbuf, name_.c_str());
		return rbuf;
	  }
	  case vpiFullName: {
		char*pn = parent_->vpi_get_str(vpiFullName);
		std::string full = std::string(pn ? pn : "?") + "." + name_;
		char*rbuf = (char*)need_result_buf(full.size()+1, RBUF_STR);
		strcpy(rbuf, full.c_str());
		return rbuf;
	  }
	  default:
	    return 0;
      }
}

vpiHandle __vpiModportIO::vpi_handle(int code)
{
      if (code == vpiParent || code == vpiScope)
	    return parent_;
      return 0;
}

/*
 * The current_scope is a compile time concept. As the vvp source is
 * compiled, items that have scope are placed in the current
 * scope. The ".scope" directives select the scope that is current.
 */
static __vpiScope*current_scope = 0;

/* M12: a covergroup TYPE handle for VPI introspection. Wraps the
   registered class_type; vpi_get_value returns the type coverage
   (the merged per-item weighted percentage, as a real). */
class __vpiCovergroup : public __vpiHandle {
    public:
      explicit __vpiCovergroup(const class_type*defn) : defn_(defn) { }

      int get_type_code(void) const override { return vpiCovergroup; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize:
		  return (int)defn_->covgrp_bin_count();
		default:
		  return vpiUndefined;
	    }
      }

      char* vpi_get_str(int code) override
      {
	    std::string full = defn_->scope_path() + "." + defn_->class_name();
	    const std::string&use = (code == vpiFullName) ? full
				  : defn_->class_name();
	    if (code != vpiName && code != vpiFullName)
		  return 0;
	    char*rbuf = (char*)need_result_buf(use.size()+1, RBUF_STR);
	    strcpy(rbuf, use.c_str());
	    return rbuf;
      }

      void vpi_get_value(p_vpi_value val) override
      {
	    if (val->format == vpiObjTypeVal)
		  val->format = vpiRealVal;
	    if (val->format == vpiRealVal) {
		  val->value.real = defn_->type_coverage();
		  return;
	    }
	    if (val->format == vpiIntVal) {
		  val->value.integer = (PLI_INT32)defn_->type_coverage();
		  return;
	    }
	    val->format = vpiSuppressVal;
      }

    private:
      const class_type*defn_;
};

/* M12: root iterator over all covergroup types in the design. */
vpiHandle vpip_make_covergroup_iterator(void)
{
      const std::vector<const class_type*>&reg = class_type::covgrp_registry();
      if (reg.empty())
	    return 0;
      vpiHandle*args = (vpiHandle*)malloc(reg.size() * sizeof(vpiHandle));
      for (size_t idx = 0 ; idx < reg.size() ; idx += 1)
	    args[idx] = new __vpiCovergroup(reg[idx]);
      return vpip_make_iterator(reg.size(), args, true);
}

/* M12B: a concurrent-assertion object handle (IEEE 1800-2017 clause 40).
   The synthesized checkers register themselves at time 0 through
   $ivl_register_assertion, so vpi_iterate(vpiAssertion, scope) and
   vpi_iterate(vpiAssertion, 0) return real identities carrying the
   assertion's name, file, line, and scope. */
static int assertion_cb_total = 0;

class __vpiAssertionCallback : public __vpiCallback {
    public:
      __vpiAssertionCallback(int reason, vpi_assertion_cb_func cb,
                             char* user_data)
      : reason_(reason), cb_(cb), user_data_(user_data) { }

      PLI_INT32 remove() override
      {
            if (active_) {
                  active_ = false;
                  assert(assertion_cb_total > 0);
                  assertion_cb_total -= 1;
            }
            return 1;
      }

      bool active(void) const { return active_; }
      int reason(void) const { return reason_; }
      PLI_INT32 call(p_vpi_time time, vpiHandle assertion,
                     p_vpi_attempt_info info)
      {
            if (!active_) return 0;
            return cb_(reason_, time, assertion, info,
                       (PLI_BYTE8*)user_data_);
      }

    private:
      int reason_;
      vpi_assertion_cb_func cb_;
      char* user_data_;
      bool active_ = true;
};

struct assert_cb_t {
      __vpiAssertionCallback* callback;
      vpiHandle report;            // handle the callback reports
};

/* IEEE 1800-2023 39.4.2: a boolean matched (or failed) in a step, with
   its source reference. The handle answers vpiDecompile, vpiFile and
   vpiLineNo for the source text, and once the checker registers the
   elaborated predicate it answers that predicate's type, operator, name
   and operands, so a failure names the expression that failed. */
class __vpiAssertionStepExpr : public __vpiHandle {
    public:
      __vpiAssertionStepExpr(const std::string&file, int line,
			     const std::string&text)
      : file_(file), line_(line), text_(text) { }
	/* The predicate this boolean evaluates. */
      void set_subject(vpiHandle h) { subject_ = h; }
      int get_type_code(void) const override
      {
	    	    if (subject_) return ::vpi_get(vpiType, subject_);
	    return vpiOperation;
	  }
	  int vpi_get(int code) override
	  {
	    if (code == vpiLineNo) return line_;
	      /* vpiOpType is defined for an operation only. */
	    if (subject_ && code == vpiOpType
		&& ::vpi_get(vpiType, subject_) == vpiOperation)
		  return ::vpi_get(vpiOpType, subject_);
	    return vpiUndefined;
	  }
	  char* vpi_get_str(int code) override
	  {
	    if (subject_ && code == vpiName)
		  return ::vpi_get_str(vpiName, subject_);
	    const std::string*use = code == vpiFile ? &file_
				  : code == 54 /* vpiDecompile */ ? &text_ : 0;
	    if (!use) return 0;
	    char*rbuf = (char*)need_result_buf(use->size()+1, RBUF_STR);
	    strcpy(rbuf, use->c_str());
	    return rbuf;
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (subject_ && code == vpiOperand
		&& ::vpi_get(vpiType, subject_) == vpiOperation)
		  return ::vpi_iterate(vpiOperand, subject_);
	    return 0;
      }
    private:
      std::string file_;
      int line_;
      std::string text_;
      vpiHandle subject_ = 0;
};

/* IEEE 1800-2023 39.4.2 per-assertion control callback reasons, with their
   Annex M values; sv_vpi_user.h does not name them yet (#883). */
enum {
      cbAssertionEnablePassAction_ = 645, cbAssertionEnableFailAction_ = 646,
      cbAssertionDisablePassAction_ = 647, cbAssertionDisableFailAction_ = 648,
      cbAssertionEnableNonvacuousAction_ = 649,
      cbAssertionDisableVacuousAction_ = 650,
      cbAssertionLock_ = 661, cbAssertionUnlock_ = 662
};

class __vpiAssertion;

/* IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3904): the preserved property
   expression graph. The front end captures repetition and first_match
   structure at the grammar reduction (before it expands exact repetition
   or consumes the bounds) and serializes it to a compact s-expression;
   this parses it into VPI handles. Node handles answer vpiOpType
   (vpiConsecutiveRepeatOp / vpiGotoRepeatOp / vpiRepeatOp /
   vpiFirstMatchOp), vpiRepeatLo / vpiRepeatHi (-1 = unbounded), and
   iterate vpiOperand over the ordered operand items; leaf step handles
   answer vpiDecompile with the step's source text. */
class __vpiPropNode : public __vpiHandle {
    public:
      __vpiPropNode(int optype, long lo, long hi)
	: optype_(optype), lo_(lo), hi_(hi), value_(0), bound_(false),
	  unbounded_(false), strong_(false) { }
      __vpiPropNode(long value, bool unbounded)
	: optype_(vpiUndefined), lo_(value), hi_(value), value_(value),
	  bound_(true), unbounded_(unbounded), strong_(false) { }

      int get_type_code(void) const override
      {
	    return bound_ ? vpiConstant : vpiOperation;
      }
      int vpi_get(int code) override
      {
	    if (bound_) {
		  if (code == vpiConstType)
			return unbounded_ ? vpiUnboundedConst : vpiDecConst;
		  return vpiUndefined;
	    }
	    if (code == vpiOpType) return optype_;
	    if (code == vpiRepeatLo) return lo_;
	    if (code == vpiRepeatHi) return hi_;
	    if (code == vpiOpStrong) return strong_ ? 1 : 0;
	    return vpiUndefined;
      }
      void vpi_get_value(p_vpi_value value) override
      {
	    if (!bound_ || unbounded_) return;
	    value->format = vpiIntVal;
	    value->value.integer = (PLI_INT32)value_;
      }
      char* vpi_get_str(int code) override
      {
	    if (code != 54 /* vpiDecompile */) return 0;
	    if (bound_) {
		  std::string shown = unbounded_ ? "$"
					 : std::to_string(value_);
		  char*rbuf = (char*)need_result_buf(shown.size()+1, RBUF_STR);
		  strcpy(rbuf, shown.c_str());
		  return rbuf;
	    }
	    if (text_.empty()) return 0;
	    char*rbuf = (char*)need_result_buf(text_.size()+1, RBUF_STR);
	    strcpy(rbuf, text_.c_str());
	    return rbuf;
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiOperand || kids_.empty()) return 0;
	    vpiHandle*args =
		  (vpiHandle*)malloc(sizeof(vpiHandle) * kids_.size());
	    for (size_t i = 0 ; i < kids_.size() ; i += 1)
		  args[i] = kids_[i];
	    return vpip_make_iterator((unsigned)kids_.size(), args, true);
      }

      void add_kid(__vpiPropNode*node) { kids_.push_back(node); }
      void set_text(const std::string&t) { text_ = t; }
      void set_strong(bool strong) { strong_ = strong; }

    private:
      std::vector<__vpiPropNode*>kids_;
      int optype_;
      long lo_, hi_;
      long value_;
      bool bound_;
      bool unbounded_;
      bool strong_;
      std::string text_;
};

/* #3904 graph-text parsing. Grammar (whitespace between tokens):
     chain := item*          item := '(' 'S' int int '(' 'L' str ')' ')'
                                   | '(' 'R' int int int chain ')'
                                   | '(' 'M' chain ')'   (R/M wrap one (Q))
   A parse failure yields no nodes. Nodes are owned by __vpiAssertion. */
static bool vpip_g_space_(const char*&p)
{
      while (*p == ' ' || *p == '\t' || *p == '\n')
	    p += 1;
      return *p != 0;
}

static bool vpip_g_int_(const char*&p, long&out)
{
      if (!vpip_g_space_(p)) return false;
      char*end = 0;
      long v = strtol(p, &end, 10);
      if (end == p) return false;
      out = v;
      p = end;
      return true;
}

static bool vpip_g_str_(const char*&p, std::string&out)
{
      if (!vpip_g_space_(p) || *p != '"') return false;
      p += 1;
      out.clear();
      while (*p && *p != '"') {
	    if (*p == '\\' && p[1] != 0)
		  p += 1;
	    out += *p;
	    p += 1;
      }
      if (*p != '"') return false;
      p += 1;
      return true;
}

static bool vpip_g_try_int_(const char*&p, long&out)
{
      const char*save = p;
      if (!vpip_g_space_(p)
	  || !(*p == '-' || (*p >= '0' && *p <= '9'))) {
	    p = save;
	    return false;
      }
      char*end = 0;
      long v = strtol(p, &end, 10);
      if (end == p) {
	    p = save;
	    return false;
      }
      out = v;
      p = end;
      return true;
}

static __vpiPropNode* vpip_g_node_(const char*&p)
{
      if (!vpip_g_space_(p) || *p != '(') return 0;
      p += 1;
      if (*p == 'S') {
	    p += 1;
	    long dlo = 0, dhi = 0;
	    if (!vpip_g_int_(p, dlo) || !vpip_g_int_(p, dhi)) return 0;
	    if (!vpip_g_space_(p) || *p++ != '(') return 0;
	    if (*p++ != 'L') return 0;
	    std::string text;
	    if (!vpip_g_str_(p, text)) return 0;
	    if (!vpip_g_space_(p) || *p++ != ')') return 0;
	    if (!vpip_g_space_(p) || *p++ != ')') return 0;
	    __vpiPropNode*node = new __vpiPropNode(vpiUndefined, dlo, dhi);
	    node->set_text(text);
	    return node;
      }
      if (*p == 'L') {
	    p += 1;
	    std::string text;
	    if (!vpip_g_str_(p, text)) return 0;
	    if (!vpip_g_space_(p) || *p++ != ')') return 0;
	    __vpiPropNode*node = new __vpiPropNode(vpiUndefined, 0, 0);
	    node->set_text(text);
	    return node;
      }
      if (*p == 'U' || *p == 'B') {
	    bool unary = *p == 'U';
	    p += 1;
	    long lo = 0, hi = 0;
	    if (!vpip_g_int_(p, lo)) return 0;
	    hi = lo;
	    bool has_hi = vpip_g_try_int_(p, hi);
	    __vpiPropNode*l = vpip_g_node_(p);
	    __vpiPropNode*r = unary ? 0 : vpip_g_node_(p);
	    if (!l || (!unary && !r)) {
		  delete l;
		  delete r;
		  return 0;
	    }
	    if (!vpip_g_space_(p) || *p++ != ')') {
		  delete l;
		  delete r;
		  return 0;
	    }
	    __vpiPropNode*node = new __vpiPropNode(unary ? vpiUnaryCycleDelayOp
								   : vpiCycleDelayOp, lo, hi);
	    node->add_kid(l);
	    if (r) node->add_kid(r);
	    node->add_kid(new __vpiPropNode(lo, lo == -1));
	    if (has_hi)
		  node->add_kid(new __vpiPropNode(hi, hi == -1));
	    return node;
      }
      if (*p == 'C' || *p == 'O' || *p == 'A' || *p == 'I' || *p == 'W') {
	    char tag = *p++;
	    long overlap = 0;
	    if (tag == 'C' && !vpip_g_int_(p, overlap)) return 0;
	    __vpiPropNode*l = vpip_g_node_(p);
	    __vpiPropNode*r = vpip_g_node_(p);
	    if (!l || !r) {
		  delete l;
		  delete r;
		  return 0;
	    }
	    if (!vpip_g_space_(p) || *p++ != ')') {
		  delete l;
		  delete r;
		  return 0;
	    }
	    int op = tag == 'O' ? vpiCompOrOp
		   : tag == 'A' ? vpiCompAndOp
		   : tag == 'I' ? vpiIntersectOp
		   : tag == 'W' ? vpiWithinOp
		   : (overlap ? vpiNonOverlapFollowedByOp
			      : vpiOverlapFollowedByOp);
	    __vpiPropNode*node = new __vpiPropNode(op, 0, 0);
	    node->add_kid(l);
	    node->add_kid(r);
	    return node;
      }
      if (*p == 'H') {
	    p += 1;
	    std::string text;
	    if (!vpip_g_str_(p, text)) return 0;
	    __vpiPropNode*item = vpip_g_node_(p);
	    if (!item) return 0;
	    if (!vpip_g_space_(p) || *p++ != ')') {
		  delete item;
		  return 0;
	    }
	    __vpiPropNode*node = new __vpiPropNode(vpiThroughoutOp, 0, 0);
	    __vpiPropNode*guard = new __vpiPropNode(vpiUndefined, 0, 0);
	    guard->set_text(text);
	    node->add_kid(guard);
	    node->add_kid(item);
	    return node;
      }
      if (*p == 'P' || *p == 'E') {
	    bool unary = *p == 'E';
	    p += 1;
	    long optype = vpiEventuallyOp;
	    if (!unary && !vpip_g_int_(p, optype)) return 0;
	    long strong = 0;
	    vpip_g_try_int_(p, strong);
	    __vpiPropNode*l = vpip_g_node_(p);
	    __vpiPropNode*r = unary ? 0 : vpip_g_node_(p);
	    if (!l || (!unary && !r)) {
		  delete l;
		  delete r;
		  return 0;
	    }
	    if (!vpip_g_space_(p) || *p++ != ')') {
		  delete l;
		  delete r;
		  return 0;
	    }
	    __vpiPropNode*node = new __vpiPropNode((int)optype, 0, 0);
	    node->set_strong(strong != 0);
	    node->add_kid(l);
	    if (r) node->add_kid(r);
	    return node;
      }
      if (*p != 'R' && *p != 'M') return 0;
      bool is_m = *p == 'M';
      p += 1;
      long kind = 0, lo = 0, hi = 0;
      if (!is_m) {
	    if (!vpip_g_int_(p, kind)) return 0;
	    if (!vpip_g_int_(p, lo)) return 0;
	    if (!vpip_g_int_(p, hi)) return 0;
      }
      if (!vpip_g_space_(p) || *p++ != '(') return 0;
      if (*p++ != 'Q') return 0;
      /* The single (Q ...) operand group: parse its item chain. */
      std::vector<__vpiPropNode*>kids;
      for (;;) {
	    if (!vpip_g_space_(p)) {
		  while (kids.size()) delete kids.back(), kids.pop_back();
		  return 0;
	    }
	    if (*p == ')') { p += 1; break; }
	    __vpiPropNode*node = vpip_g_node_(p);
	    if (!node) {
		  while (kids.size()) delete kids.back(), kids.pop_back();
		  return 0;
	    }
	    kids.push_back(node);
      }
      if (*p != ')') {
	    while (kids.size()) delete kids.back(), kids.pop_back();
	    return 0;
      }
      p += 1;
      int op = is_m ? vpiFirstMatchOp
		: kind == 1 ? vpiGotoRepeatOp
		: kind == 2 ? vpiRepeatOp
		: vpiConsecutiveRepeatOp;
      __vpiPropNode*node = new __vpiPropNode(op, lo, hi);
      for (size_t i = 0 ; i < kids.size() ; i += 1)
	    node->add_kid(kids[i]);
      return node;
}

static void vpip_g_free_(std::vector<__vpiPropNode*>&nodes)
{
      while (nodes.size()) {
	    delete nodes.back();
	    nodes.pop_back();
      }
}

static std::vector<__vpiPropNode*> vpip_parse_property_graph_(const char*text)
{
      std::vector<__vpiPropNode*>out;
      if (!text || !text[0]) return out;
      const char*p = text;
      while (vpip_g_space_(p)) {
	    __vpiPropNode*node = vpip_g_node_(p);
	    if (!node) {
		  vpip_g_free_(out);
		  return out;
	    }
	    out.push_back(node);
      }
      return out;
}

/* IEEE 1800-2023 39.4.2 / 37.51, 37.54: the named property or sequence
   instance that is the whole property of an assertion. It accepts the
   cbAssertionStart, cbAssertionSuccess and cbAssertionFailure callbacks,
   which then report this handle. */
class __vpiAssertionInst : public __vpiHandle {
    public:
      __vpiAssertionInst(__vpiAssertion*owner, int type, const char*name,
			 std::string full)
      : owner_(owner), type_(type), name_(name ? name : ""),
	full_(std::move(full)) { }

      int get_type_code(void) const override { return type_; }
      int vpi_get(int code) override
      {
	    return code == vpiType ? type_ : vpiUndefined;
      }
      char* vpi_get_str(int code) override
      {
	    const std::string*use = code == vpiName ? &name_
		  : code == vpiFullName ? &full_ : 0;
	    if (!use) return 0;
	    char*rbuf = (char*)need_result_buf(use->size()+1, RBUF_STR);
	    strcpy(rbuf, use->c_str());
	    return rbuf;
      }
      __vpiAssertion*owner(void) const { return owner_; }

    private:
      __vpiAssertion*owner_;
      int type_;
      std::string name_;
      std::string full_;
};

/* IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3903): one node of an
   assertion's preserved source property expression graph. The front end
   captures each plain cycle delay (`##d', `##[lo:hi]') at its grammar
   reduction -- before the bounds fold into the execution chain -- and
   serializes the source operands with it; registration carries that text
   here. A delay operator is a vpiOperation whose vpiOpType names it,
   whose vpiOperand iterator follows 1800-2017 37.52 item 3: unary
   sequence, left bound, optional right bound; binary left sequence,
   right sequence, left bound, optional right bound. Bounds are
   vpiConstant objects whose vpiConstType is vpiUnboundedConst for `$'.
   A boolean operand leaf is a vpiConstant that decompiles to its source
   text. */
class __vpiSourceNode : public __vpiHandle {
    public:
      enum kind_t { LEAF = 0, BOUND, UNARY_DELAY, BINARY_DELAY, CHAIN, OP };
      __vpiSourceNode(kind_t kind, std::string text, long lo, long hi,
                      bool unbounded,
                      std::vector<__vpiSourceNode*>operands,
                      int opcode = 0, bool repeat_bounds = false,
                      bool strong = false)
      : kind_(kind), text_(std::move(text)), lo_(lo), hi_(hi),
        unbounded_(unbounded), operands_(std::move(operands)),
        opcode_(opcode), repeat_bounds_(repeat_bounds), strong_(strong) { }
      int get_type_code(void) const override
      {
	    return kind_ == LEAF || kind_ == BOUND ? vpiConstant : vpiOperation;
      }
      int vpi_get(int code) override
      {
	    if (code == vpiOpStrong)
		  return strong_ ? 1 : 0;
	    if (kind_ == BOUND && code == vpiConstType)
		  return unbounded_ ? vpiUnboundedConst : vpiDecConst;
	    switch (code) {
	    case vpiOpType:
		  if (kind_ == OP) return opcode_;
		  return kind_ == UNARY_DELAY ? vpiUnaryCycleDelayOp
		       : kind_ == BINARY_DELAY ? vpiCycleDelayOp
		       : kind_ == CHAIN ? vpiSourceGraphOp
		       : vpiUndefined;
	    default:
		  return vpiUndefined;
	    }
      }
      void vpi_get_value(p_vpi_value value) override
      {
	    if (kind_ != BOUND || unbounded_) return;
	    value->format = vpiIntVal;
	    value->value.integer = (PLI_INT32)lo_;
      }
      char* vpi_get_str(int code) override
      {
	    if (code != vpiDecompile) return 0;
	    if (kind_ == BOUND) {
		  std::string shown = unbounded_ ? "$" : std::to_string(lo_);
		  char*rbuf = (char*)need_result_buf(shown.size()+1, RBUF_STR);
		  strcpy(rbuf, shown.c_str());
		  return rbuf;
	    }
	    if (kind_ != LEAF || text_.empty())
		  return 0;
	    char*rbuf = (char*)need_result_buf(text_.size()+1, RBUF_STR);
	    strcpy(rbuf, text_.c_str());
	    return rbuf;
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiOperand || operands_.empty())
		  return 0;
	    vpiHandle*args = (vpiHandle*)malloc(sizeof(vpiHandle)
							* operands_.size());
	    for (size_t i = 0; i < operands_.size() ; i += 1)
		  args[i] = operands_[i];
	    return vpip_make_iterator((unsigned)operands_.size(), args, true);
      }
    private:
      kind_t kind_;
      std::string text_;
      long lo_, hi_;
      bool unbounded_;
      std::vector<__vpiSourceNode*> operands_;
      int opcode_;
      bool repeat_bounds_;
      bool strong_;
};

/* Recursive-descent parse of the preserved source-graph vocabulary
   (pform.cc): `(L "text")', `(U lo [hi] item)', `(B lo [hi] left right)',
   `(R kind lo hi (Q item*))', `(M (Q item*))' and the combinator nodes
   `(O|A|I|W|C ...)'/`(H "text" item)'/`(P op left right)'. Returns the
   parsed items, or an empty vector when the text is malformed. */
class sva_graph_parser_t {
    public:
      explicit sva_graph_parser_t(const char*text) : p_(text), ok_(true) { }

      std::vector<__vpiSourceNode*> parse_all(void)
      {
	    std::vector<__vpiSourceNode*> items;
	    while (ok_) {
		  skip_ws();
		  if (!*p_) break;
		  __vpiSourceNode*item = parse_item();
		  if (!item) {
			ok_ = false;
			break;
		  }
		  items.push_back(item);
	    }
	    if (!ok_) {
		  for (size_t i = 0; i < items.size() ; i += 1)
			delete items[i];
		  items.clear();
	    }
	    return items;
      }

    private:
      void fail(void) { ok_ = false; }
      void skip_ws(void)
      {
	    while (*p_ == ' ' || *p_ == '\t' || *p_ == '\n')
		  p_ += 1;
      }
      const char* parse_tag(void)
      {
	          static const char*tags[] = { "L", "U", "B", "R", "M",
	      "O", "A", "I", "W", "H", "C", "P", "E" };
	    for (size_t i = 0; i < sizeof tags / sizeof *tags ; i += 1) {
		  size_t n = strlen(tags[i]);
		  if (strncmp(p_, tags[i], n) == 0
		      && !isalnum((unsigned char)p_[n])) {
			p_ += n;
			return tags[i];
		  }
	    }
	    fail();
	    return 0;
      }
      long parse_long(void)
      {
	    skip_ws();
	    char*end = 0;
	    long v = strtol(p_, &end, 10);
	    if (!end || end == p_) {
		  fail();
		  return 0;
	    }
	    p_ = end;
	    return v;
      }
      bool at_number(void)
      {
	    return *p_ == '-' || (*p_ >= '0' && *p_ <= '9');
      }
      std::string parse_quoted(void)
      {
	    std::string out;
	    if (*p_ != '"') {
		  fail();
		  return out;
	    }
	    p_ += 1;
	    while (ok_ && *p_ && *p_ != '"') {
		  if (*p_ == '\\' && p_[1]) {
			out += p_[1];
			p_ += 2;
		  } else
			out += *p_++;
	    }
	    if (*p_ != '"') {
		  fail();
		  return out;
	    }
	    p_ += 1;
	    return out;
      }
      void expect_close(void)
      {
	    skip_ws();
	    if (*p_ != ')') {
		  fail();
		  return;
	    }
	    p_ += 1;
      }
      std::vector<__vpiSourceNode*> parse_q(void)
      {
	    std::vector<__vpiSourceNode*> kids;
	    skip_ws();
	    if (*p_ != '(') { fail(); return kids; }
	    p_ += 1;
	    skip_ws();
	    if (*p_++ != 'Q') { fail(); return kids; }
	    for (;;) {
		  skip_ws();
		  if (!ok_ || !*p_) { fail(); break; }
		  if (*p_ == ')') { p_ += 1; break; }
		  __vpiSourceNode*node = parse_item();
		  if (!node) { fail(); break; }
		  kids.push_back(node);
	    }
	    if (!ok_) {
		  for (size_t i = 0; i < kids.size() ; i += 1) delete kids[i];
		  kids.clear();
	    }
	    return kids;
      }
      __vpiSourceNode*parse_item(void)
      {
	    skip_ws();
	    if (*p_ != '(') {
		  fail();
		  return 0;
	    }
	    p_ += 1;
	    const char*tag = parse_tag();
	    __vpiSourceNode*node = 0;
	    if (!tag)
		  return 0;
	    skip_ws();
	    if (strcmp(tag, "L") == 0) {
		  std::string text = parse_quoted();
		  if (ok_)
		  node = new __vpiSourceNode(__vpiSourceNode::LEAF,
						   text, 0, 0, false,
						   std::vector<__vpiSourceNode*>());
	    } else if (strcmp(tag, "U") == 0) {
		  long lo = parse_long();
		  long hi = lo;
		  bool has_hi = false;
		  skip_ws();
		  if (ok_ && at_number()) {
			hi = parse_long();
			has_hi = true;
		  }
		  __vpiSourceNode*op = ok_ ? parse_item() : 0;
		  if (!ok_)
			delete op;
		  else {
			std::vector<__vpiSourceNode*>ops(1, op);
			ops.push_back(new __vpiSourceNode(__vpiSourceNode::BOUND,
							 "", lo, 0, lo == -1,
							 std::vector<__vpiSourceNode*>()));
			if (has_hi)
			      ops.push_back(new __vpiSourceNode(__vpiSourceNode::BOUND,
								"", hi, 0, hi == -1,
								std::vector<__vpiSourceNode*>()));
			node = new __vpiSourceNode(__vpiSourceNode::UNARY_DELAY,
							   "", lo, hi, false, ops);
		  }
	    } else if (strcmp(tag, "B") == 0) {
		  long lo = parse_long();
		  long hi = lo;
		  skip_ws();
		  if (ok_ && at_number())
			hi = parse_long();
		  std::vector<__vpiSourceNode*>ops;
		  __vpiSourceNode*l = ok_ ? parse_item() : 0;
		  __vpiSourceNode*r = ok_ ? parse_item() : 0;
		  if (!ok_) {
			delete l;
			delete r;
		  } else {
			ops.push_back(l);
			ops.push_back(r);
			ops.push_back(new __vpiSourceNode(__vpiSourceNode::BOUND,
							 "", lo, 0, lo == -1,
							 std::vector<__vpiSourceNode*>()));
			if (hi != lo)
			      ops.push_back(new __vpiSourceNode(__vpiSourceNode::BOUND,
								"", hi, 0, hi == -1,
								std::vector<__vpiSourceNode*>()));
			node = new __vpiSourceNode(__vpiSourceNode::BINARY_DELAY,
							   "", lo, hi, false, ops);
		  }
	    } else if (strcmp(tag, "R") == 0) {
		  long kind = parse_long();
		  long lo = parse_long();
		  long hi = parse_long();
		  std::vector<__vpiSourceNode*>kids = ok_ ? parse_q() : std::vector<__vpiSourceNode*>();
		  if (!ok_) {
			for (size_t i = 0; i < kids.size() ; i += 1) delete kids[i];
		  } else {
			int op = kind == 1 ? vpiGotoRepeatOp
			      : kind == 2 ? vpiRepeatOp : vpiConsecutiveRepeatOp;
			/* 37.52 detail 3: sequence, left bound, optional
			   right bound when different. */
			kids.push_back(new __vpiSourceNode(__vpiSourceNode::BOUND,
							   "", lo, 0, lo == -1,
							   std::vector<__vpiSourceNode*>()));
			if (hi != lo)
			      kids.push_back(new __vpiSourceNode(__vpiSourceNode::BOUND,
								 "", hi, 0, hi == -1,
								 std::vector<__vpiSourceNode*>()));
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", lo, hi,
						   false, kids, op, false);
		  }
	    } else if (strcmp(tag, "M") == 0) {
		  std::vector<__vpiSourceNode*>kids = parse_q();
		  if (ok_)
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", 0, 0,
						   false, kids, vpiFirstMatchOp);
	    } else if (strcmp(tag, "H") == 0) {
		  std::string text = parse_quoted();
		  skip_ws();
		  __vpiSourceNode*a = ok_ ? parse_item() : 0;
		  if (!ok_)
			delete a;
		  else {
			std::vector<__vpiSourceNode*>kids;
			kids.push_back(new __vpiSourceNode(__vpiSourceNode::LEAF,
							   text, 0, 0, false,
							   std::vector<__vpiSourceNode*>()));
			kids.push_back(a);
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", 0, 0,
						   false, kids, vpiThroughoutOp);
		  }
	    } else if (strcmp(tag, "P") == 0) {
		  long optype = parse_long();
		  long strong = parse_long();
		  skip_ws();
		  __vpiSourceNode*l = ok_ ? parse_item() : 0;
		  __vpiSourceNode*r = ok_ ? parse_item() : 0;
		  if (!ok_) {
			delete l;
			delete r;
		  } else {
			std::vector<__vpiSourceNode*>kids;
			kids.push_back(l);
			kids.push_back(r);
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", 0, 0,
						   false, kids, (int)optype,
						   false, strong != 0);
		  }
	    } else if (strcmp(tag, "E") == 0) {
		  long strong = parse_long();
		  skip_ws();
		  __vpiSourceNode*operand = ok_ ? parse_item() : 0;
		  if (!ok_)
			delete operand;
		  else {
			std::vector<__vpiSourceNode*>kids;
			kids.push_back(operand);
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", 0, 0,
						   false, kids, vpiEventuallyOp,
						   false, strong != 0);
		  }
	    } else if (strcmp(tag, "C") == 0) {
		  long overlap = parse_long();
		  skip_ws();
		  __vpiSourceNode*l = ok_ ? parse_item() : 0;
		  __vpiSourceNode*r = ok_ ? parse_item() : 0;
		  if (!ok_) {
			delete l;
			delete r;
		  } else {
			std::vector<__vpiSourceNode*>kids;
			kids.push_back(l);
			kids.push_back(r);
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", 0, 0,
						   false, kids,
						   overlap ? vpiNonOverlapFollowedByOp
							   : vpiOverlapFollowedByOp);
		  }
	    } else {
		  int op = strcmp(tag, "O") == 0 ? vpiCompOrOp
			: strcmp(tag, "A") == 0 ? vpiCompAndOp
			: strcmp(tag, "I") == 0 ? vpiIntersectOp
			: vpiWithinOp;
		  skip_ws();
		  __vpiSourceNode*l = ok_ ? parse_item() : 0;
		  __vpiSourceNode*r = ok_ ? parse_item() : 0;
		  if (!ok_) {
			delete l;
			delete r;
		  } else {
			std::vector<__vpiSourceNode*>kids;
			kids.push_back(l);
			kids.push_back(r);
			node = new __vpiSourceNode(__vpiSourceNode::OP, "", 0, 0,
						   false, kids, op);
		  }
	    }
	    expect_close();
	    if (!ok_) {
		  delete node;
		  return 0;
	    }
	    return node;
      }

      const char*p_;
      bool ok_;
};

/* Reserved serials on $ivl_assert_step; see sva_step_wait_op in pform.cc. */
enum sva_step_wait_op { SVA_STEP_WAIT_ENTER = -1, SVA_STEP_WAIT_TICK = -2,
			SVA_STEP_WAIT_CLEAR = -3 };

class __vpiAssertion : public __vpiHandle {
      struct nexttime_attempt_t {
	    uint64_t due;
	    vvp_time64_t start;
      };
      struct nexttime_verdict_t {
	    int reason;
	    vvp_time64_t start;
      };
      struct nexttime_state_t {
	    uint64_t tick = 0;
	    uint64_t ordinal = 0;
	    unsigned kill_generation = 0;
	    std::deque<nexttime_attempt_t> targets;
	    std::deque<nexttime_attempt_t> searching;
	    std::vector<nexttime_verdict_t> verdicts;
      };

    public:
      __vpiAssertion(int idx, const char*nam, const char*file, int line,
		     __vpiScope*scope, int depth_arg, int flags,
			     int assertion_kind)
      : idx_(idx), name_(nam?nam:""), file_(file?file:""), line_(line),
	scope_(scope),
	  // M12-2: depth_arg is the fixed start->accept edge count (>=1)
	  // or 0 (variable/unknown). The attempt's real tick latency is
	  // depth_arg-1; latency_ < 0 disables start-time recovery.
	latency_(depth_arg >= 1 ? depth_arg - 1 : -1),
	  // M12-1: bit0 = a FAILURE report can only come from an attempt
	  // that ran the full latency (implications). A plain sequence
	  // also fails an attempt that dies at its FIRST step, whose
	  // start is the failing tick itself.
	fail_full_latency_((flags & 1) != 0),
	assertion_type_(assertion_kind == 4 ? vpiAssume
			: assertion_kind == 2 ? vpiCover : vpiAssert),
	coverage_source_(assertion_kind == 1 || assertion_kind == 2 || assertion_kind == 4),
	ctl_dir_(assertion_kind == 4 || assertion_kind == 2 ? assertion_kind : 1)
      {
	      // 39.4.2: bit1 = per-attempt steps, bit2 = linear unbounded wait,
	      // bits 8+ = the largest clock age a step report names.
	    steps_ok_ = (flags & 2) != 0;
	    step_wait_ = (flags & 4) != 0;
	    step_depth_ = steps_ok_ ? (flags >> 8) : -1;
      }

      void set_control_type(int type) { ctl_type_ = type; }

	/* #3903: install the preserved source property expression graph
	   carried with the registration. A single top-level item is the
	   graph root; a chain of several is wrapped in a vpiSourceGraphOp
	   container so nothing is dropped. */
      void set_source_graph(const char*text)
      {
	    if (!text || !*text) return;
	    sva_graph_parser_t parser(text);
	    std::vector<__vpiSourceNode*>items = parser.parse_all();
	    if (items.empty())
		  return;
	    if (items.size() == 1) {
		  source_graph_ = items;
	    } else {
		  source_graph_.assign(1, new __vpiSourceNode(__vpiSourceNode::CHAIN,
							       "", 0, 0, false, items));
	    }
      }

      __vpiAssertion(unsigned long source_id, __vpiScope*scope,
		     int deferred_type, const char*file, int line,
		     bool is_final)
	: idx_(-1), name_(""), file_(file ? file : ""), line_(line),
	  scope_(scope), latency_(-1), fail_full_latency_(false),
	  deferred_source_id_(source_id), deferred_type_(deferred_type),
	  ctl_type_(is_final ? 8 : 4), ctl_dir_(immediate_dir_(deferred_type)) { }

      __vpiAssertion(const char*name, const char*file, int line,
		     __vpiScope*scope, int immediate_type, int source_id = 0)
	: idx_(-1), name_(name ? name : ""), file_(file ? file : ""),
	  line_(line), scope_(scope), latency_(-1),
	  fail_full_latency_(false), immediate_source_id_(source_id),
	  immediate_type_(immediate_type),
	  ctl_type_(2), ctl_dir_(immediate_dir_(immediate_type)) { }

      static int immediate_dir_(int type)
	{
	    return type == vpiImmediateCover ? 2
		 : type == vpiImmediateAssume ? 4 : 1;
	}

      int get_type_code(void) const override { return vpiAssertion; }

	/* IEEE 1800-2023 39.3.2: the source position of the assertion item. */
      void set_source_range(int start_line, int start_column, int end_line,
			    int end_column)
	{
	    start_line_ = start_line > 0 ? start_line : line_;
	    start_col_ = start_column;
	    end_line_ = end_line;
	    end_col_ = end_column;
	}

      int vpi_get(int code) override
      {
	    if (code == vpiAssertAttemptCovered) return attempts_;
	    if (code == vpiAssertSuccessCovered) return successes_;
	    if (code == vpiAssertVacuousSuccessCovered)
		  return vacuous_successes_;
	    /* IEEE 1800-2017/2023 40.5.2: an assertion that has succeeded at
	       least once is covered, its maximum is the number of successes,
	       and the failure-covered count is the number of failures. */
	    if (code == vpiCovered) return successes_ > 0 ? 1 : 0;
	    if (code == vpiCoveredMax) return successes_;
	    if (code == vpiAssertFailureCovered) return failures_;
	    if (code == vpiType && immediate_type_ != vpiUndefined)
		  return immediate_type_;
	    if (code == vpiType && deferred_source_id_)
		  return deferred_type_;
	    if (code == vpiType)
		  return assertion_type_;
	    if (code == vpiLineNo) return line_;
	    if (code == vpiStartLine)
		  return start_line_ > 0 ? start_line_ : line_;
	    /* 39.3.2 source range.  A property lowered without a faithful
	       source position reports vpiUndefined rather than a guess. */
	    if (code == vpiColumn)
		  return start_col_ > 0 ? start_col_ : vpiUndefined;
	    if (code == vpiEndLine)
		  return end_line_ > 0 ? end_line_ : vpiUndefined;
	    if (code == vpiEndColumn)
		  return end_col_ > 0 ? end_col_ : vpiUndefined;
	    return vpiUndefined;
      }

      char* vpi_get_str(int code) override
      {
	    const std::string*use = 0;
	    std::string full;
	    if (code == vpiName || code == vpiDefName) {
		  use = &name_;
	    } else if (code == vpiFullName) {
	  if (deferred_source_id_) {
			char*scope_name = scope_ ? scope_->vpi_get_str(vpiFullName) : 0;
			full = scope_name ? scope_name : "";
		  } else {
			  /* The scope's full name, not its leaf name: an
			     assertion in u of top is top.u.x, not u.x. */
			full = (scope_ ? std::string(scope_->vpi_get_str(vpiFullName))
					 + "." : "") + name_;
		  }
		  use = &full;
	    } else if (code == vpiFile) {
		  use = &file_;
	    } else {
		  return 0;
	    }
	    char*rbuf = (char*)need_result_buf(use->size()+1, RBUF_STR);
	    strcpy(rbuf, use->c_str());
	    return rbuf;
      }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiScope || code == vpiInstance)
		  return scope_;
		/* 37.52/37.54 (#3904): the root of the preserved property
		   expression graph, when the front end captured one. */
	    if (code == vpiPropertyGraph && !prop_graph_.empty())
		  return prop_graph_[0];
	    /* #3903 / 37.52, 37.54: the preserved source property graph. */
	    if (code == vpiSourceGraph && !source_graph_.empty())
		  return source_graph_[0];
	    return 0;
      }

      vpiHandle vpi_iterate(int code) override
      {
	    if (!inst_ || code != inst_->get_type_code()) return 0;
	    vpiHandle*args = (vpiHandle*)malloc(sizeof(vpiHandle));
	    args[0] = inst_;
	    return vpip_make_iterator(1, args, true);
      }

	/* 37.52/37.54 (#3904): parse and keep the captured property graph.
	   The root handle is always a vpiSequenceOp container whose operands
	   are the top-level graph items in source order, so a caller walks
	   one uniform shape. */
      void set_property_graph(const char*text)
      {
	    std::vector<__vpiPropNode*>roots = vpip_parse_property_graph_(text);
	    if (roots.empty())
		  return;
	    __vpiPropNode*box = new __vpiPropNode(vpiSequenceOp, 0, 0);
	    for (size_t i = 0 ; i < roots.size() ; i += 1)
		  box->add_kid(roots[i]);
	    prop_graph_.push_back(box);
      }

	/* 39.4.2: the top-level property (1) or sequence (2) instance. */
      void set_instance(int kind, const char*name)
	{
	    if (kind != 1 && kind != 2) return;
	    std::string full = (scope_ ? std::string(scope_->vpi_get_str(vpiFullName))
				+ "." : std::string()) + name_ + "." + name;
	    inst_ = new __vpiAssertionInst(this, kind == 1 ? vpiPropertyInst
					   : vpiSequenceInst, name, full);
	}
      __vpiAssertionInst*instance(void) const { return inst_; }

      bool reset_deferred(void)
	{
	    if (!deferred_source_id_) return false;
	    /* Reset clears assertion evaluation state and pending reports. Keep the
	       independent enable/disable control status; an explicit enable is
	       required after a VPI disable. */
	    vpip_cancel_deferred_assertion(deferred_source_id_, scope_);
	    fire(cbAssertionReset);
	    return true;
	}

      bool reset_assertion(void)
	{
	    if (reset_deferred()) return true;
	    if (!is_concurrent()) return false;
	    /* IEEE 1800-2023 39.5.2: discard current attempts and restore the
	       initial assertion state. Control 12 is the same all-attempt kill
	       and state restore that system assertion reset applies. */
	    apply_control(12, true);
	    return true;
	}

      bool is_deferred(void) const { return deferred_source_id_ != 0; }
      bool is_concurrent(void) const { return idx_ >= 0; }
	/* 20.11: an expect statement's action controls still apply, but the
	   exact-statement pass controls are defined for assertion statements. */
      bool is_expect_assertion(void) const { return (ctl_type_ & 16) != 0; }

	/* 39.5.1: a vpi_control action operation has "no effect on any
	   existing attempts". The concurrent lowerings do not yet track
	   when an attempt started, so the change also reaches attempts in
	   progress; say so once per assertion. */
      void note_vpi_action_control(int operation)
	{
	    if (vpi_action_noted_) return;
	    vpi_action_noted_ = true;
	    vpi_printf("SVA note: vpi_control(%d) also changes the action "
		       "control of attempts of %s that are already in "
		       "progress; IEEE 1800-2023 39.5.1 exempts them, but this "
		       "assertion's lowering does not track when an attempt "
		       "started.\n", operation,
		       std::string(scope_ ? scope_->vpi_get_str(vpiFullName)
				   : "").append(".").append(name_).c_str());
	}

	/* IEEE 1800-2023 16.14.6: a procedural concurrent assertion starts
	   an attempt only for an instance its procedure queued and the
	   Observed region matured. */
      void set_proc_id(int pid, bool each)
	{ proc_id_ = pid; proc_each_ = each; }
	/* 16.14.6.1: each instance keeps the values it saved when queued. */
      void proc_matured(const std::vector<vvp_vector4_t>&saved)
	{
	    /* A pending instance can mature after Off. It cannot start an
	       attempt even if the assertion is reenabled before its clock. */
	    if (!enabled_) return;
	    proc_matured_ += 1;
	    proc_saved_.push_back(saved);
	}
	/* Saved value j of the idx-th instance taken at the last clock. */
      const vvp_vector4_t* taken_value(PLI_INT32 idx, PLI_INT32 j) const
	{
	    if (idx < 0 || (size_t)idx >= proc_taken_.size()) return 0;
	    const std::vector<vvp_vector4_t>&v = proc_taken_[idx];
	    if (j < 0 || (size_t)j >= v.size()) return 0;
	    return &v[j];
	}
	/* The checker takes every matured instance at its leading clock. */
      PLI_INT32 take_matured(void)
	{
	    PLI_INT32 n = proc_matured_;
	    proc_matured_ = 0;
	    proc_taken_.swap(proc_saved_);
	    proc_saved_.clear();
	    if (!enabled_) { proc_taken_.clear(); return 0; }
	    if (n > 1 && !proc_each_ && !proc_multi_noted_) {
		  proc_multi_noted_ = true;
		  vpi_printf("SVA note: %d pending instances of procedural "
			     "assertion %s matured for one clock; this "
			     "assertion's lowering starts one attempt for "
			     "them.\n", (int)n,
			     std::string(scope_ ? scope_->vpi_get_str(vpiFullName)
					 : "").append(".").append(name_).c_str());
	    }
	    return n;
	}

      void nexttime_clear()
	{
	    if (!nexttime_) return;
	    nexttime_->targets.clear();
	    nexttime_->searching.clear();
	    nexttime_->tick = nexttime_->ordinal = 0;
	    nexttime_->kill_generation = kill_generation_;
	}

      bool nexttime_tick(int sample, uint64_t starts, uint64_t offset,
			 uint64_t lower)
	{
	    if (!nexttime_) nexttime_.reset(new nexttime_state_t);
	    nexttime_state_t&s = *nexttime_;
	    if (s.kill_generation != kill_generation_) nexttime_clear();

	    const uint64_t max = std::numeric_limits<uint64_t>::max();
	    if (s.tick == max) return nexttime_overflow_("tick");
	    ++s.tick;
	    for (uint64_t k = 0 ; k < starts && enabled_ ; ++k) {
		  if (offset > max - s.tick) return nexttime_overflow_("target tick");
		  s.targets.push_back({s.tick + offset, schedule_simtime()});
		  fire(cbAssertionStart);
		  if (s.kill_generation != kill_generation_) {
			nexttime_clear();
			return !s.verdicts.empty();
		  }
	    }

	      /* All starts use the same offset and lower bound. Both due
		 keys are monotonic, so only the due prefix needs processing.
		 Mature before sampling to include the target tick itself. */
	    while (!s.targets.empty() && s.targets.front().due == s.tick) {
		  if (lower > max - s.ordinal)
			return nexttime_overflow_("match ordinal");
		  s.searching.push_back({s.ordinal + lower, s.targets.front().start});
		  s.targets.pop_front();
	    }
	    if (!s.searching.empty()) {
		  if (sample == vpi1) {
			if (s.ordinal == max) return nexttime_overflow_("sample ordinal");
			++s.ordinal;
			while (!s.searching.empty() && s.searching.front().due == s.ordinal) {
			      s.verdicts.push_back({cbAssertionSuccess, s.searching.front().start});
			      s.searching.pop_front();
			}
		  } else if (sample != vpi0) {
			/* Neither b nor !b matches an unknown sample. */
			nexttime_fail_(s.searching);
		  }
	    }
	    if (s.searching.empty()) s.ordinal = 0;
	    return !s.verdicts.empty();
	}

      void nexttime_finish(bool outer_strong, bool child_strong)
	{
	    if (!nexttime_) return;
	    if (nexttime_->kill_generation != kill_generation_) nexttime_clear();
	    if (child_strong) nexttime_fail_(nexttime_->searching);
	    if (outer_strong) nexttime_fail_(nexttime_->targets);
	    nexttime_clear();
	}

      void nexttime_dispatch(uint64_t&passes, uint64_t&failures)
	{
	    if (!nexttime_) return;
	    for (const nexttime_verdict_t&verdict : nexttime_->verdicts) {
		  fire_(verdict.reason, -1, nullptr, nullptr, &verdict.start);
		  if (verdict.reason == cbAssertionSuccess) ++passes;
		  else ++failures;
	    }
	    nexttime_->verdicts.clear();
	}

	/* IEEE 1800-2023 20.11: a rule selects this assertion by its
	   assertion_type (Table 20-6) and directive_type (Table 20-7)
	   bits, then by the hierarchical selector. A selector names either
	   the assertion itself or a scope; scope levels count module
	   instances, as for $dumpvars (21.7.1.2). */
      bool control_selected(int atype, int dtype, const char*selector,
			    int levels) const
	{
	      /* Table 20-7 directive selection applies only to assertions. */
	    if (!(atype & ctl_type_)
		|| (!(ctl_type_ & 224) && !(dtype & ctl_dir_))) return false;
	    if (!selector) return true;
	    if (!name_.empty() && scope_
		&& std::string(scope_->vpi_get_str(vpiFullName)) + "." + name_
		   == selector)
		  return true;
	    return vpip_deferred_assert_scope_matches(scope_, selector, levels);
	}

	/* Apply one control_type (Table 20-5), or one of the 39.5.1 system
	   controls vpiAssertionSysReset (12) and vpiAssertionSysEnd (13).
	   Lock and Unlock always apply; every other control skips a locked
	   assertion. Reset restores the initial state, lock included; after
	   End nothing applies. Callbacks keep the
	   reasons each assertion kind reported before 20.11 control existed:
	   concurrent assertions report enable changes and kill/reset,
	   deferred ones report enable changes and reset (fired by the
	   caller once every selected report is flushed), immediate ones none.
	   Returns true when a deferred assertion was killed. */
      bool apply_control(int ctl, bool callbacks)
	{
	    if (ended_) return false;
	    if (ctl == 12 || ctl == 13) {
		  bool killed;
		  locked_ = false;
		  if (ctl == 12) reset_generation_ += 1;
		  killed = apply_control(5, callbacks);
		    /* 39.5.1: the initial state; "By default, stepping is
		       disabled for all assertions" (39.5.2). */
		  step_ctl_.clear();
		  serial_start_.clear();
		  if (ctl == 13) {
			ended_ = true;
			fail_action_ = pass_nonvacuous_ = pass_vacuous_ = false;
			remove_callbacks(false);
		  } else {
			enabled_ = true;
			fail_action_ = pass_nonvacuous_ = pass_vacuous_ = true;
			remove_callbacks(true);
		  }
		  return killed;
	    }
	    bool notify = callbacks && (idx_ >= 0 || deferred_source_id_
				 || immediate_source_id_);
	    if (ctl == 1 || ctl == 2) {
		  bool was_locked = locked_;
		  locked_ = ctl == 1;
		  if (notify && was_locked != locked_)
			fire(locked_ ? cbAssertionLock : cbAssertionUnlock);
		  return false;
	    }
	    if (locked_) return false;
	    /* IEEE 1800-2017 20.12 / 1800-2023 20.11: On, Off, and Kill
	       do not affect expect statements. Action controls still do. */
	    if ((ctl_type_ & 16) && (ctl == 3 || ctl == 4 || ctl == 5))
		  return false;
	    bool was = enabled_;
	    bool was_fail = fail_action_, was_pass = pass_nonvacuous_,
		 was_vac = pass_vacuous_;
	    switch (ctl) {
		case 3:
		case 4:
		  enabled_ = ctl == 3;
		  if (!enabled_ && proc_id_) {
			proc_matured_ = 0;
			proc_saved_.clear();
		  }
		  if (notify && was != enabled_)
			fire(enabled_ ? cbAssertionEnable : cbAssertionDisable);
		  return false;
		case 5:
		  enabled_ = false;
		  kill_generation_ += 1;
		  if (step_wait_) clear_wait_steps_();
		  if (until_cohort_) until_cohort_->live.clear();
		    /* 20.11 Kill flushes the pending procedural instances;
		       matured ones still waiting for their clock are
		       discarded too (default pending a ruling). */
		  if (proc_id_) {
			proc_matured_ = 0;
			proc_saved_.clear();
			vpip_cancel_proc_asserts(proc_id_, scope_);
		  }
		  if (notify && was) fire(cbAssertionDisable);
		  if (deferred_source_id_) {
			vpip_cancel_deferred_assertion(deferred_source_id_, scope_);
			return true;
		  }
		  if (notify) {
			fire(cbAssertionKill);
			fire(cbAssertionReset);
		  }
		  return false;
		case 6:  pass_nonvacuous_ = pass_vacuous_ = true;  break;
		case 7:  pass_nonvacuous_ = pass_vacuous_ = false; break;
		case 8:  fail_action_ = true;  break;
		case 9:  fail_action_ = false; break;
		case 10: pass_nonvacuous_ = true; break;
		case 11: pass_vacuous_ = false; break;
		default: return false;
	    }
	      /* 39.4.2 per-assertion action callbacks, on a change. */
	    if (notify && (was_fail != fail_action_ || was_pass != pass_nonvacuous_
			   || was_vac != pass_vacuous_)) {
		  static const int reason[] = {
			cbAssertionEnablePassAction, cbAssertionDisablePassAction,
			cbAssertionEnableFailAction, cbAssertionDisableFailAction,
			cbAssertionEnableNonvacuousAction,
			cbAssertionDisableVacuousAction };
		  fire(reason[ctl - 6]);
	    }
	    return false;
	}

	/* 39.5.1: Reset removes the step callbacks, End removes them all. */
      void remove_callbacks(bool steps_only)
	{
	    for (size_t i = 0 ; i < cbs_.size() ; i += 1) {
		  int reason = cbs_[i].callback->reason();
		  if (!steps_only || reason == cbAssertionStepSuccess
		      || reason == cbAssertionStepFailure)
			cbs_[i].callback->remove();
	    }
	}

      PLI_INT32 control_state(int what) const
	{
	    switch (what) {
		case vpipAssertStateEnabled:        return enabled_;
		case vpipAssertStateKillGeneration: return (PLI_INT32)kill_generation_;
		case vpipAssertStateFailAction:     return fail_action_;
		case vpipAssertStatePassAction:     return pass_nonvacuous_;
		case vpipAssertStateVacuousAction:  return pass_vacuous_;
		case vpipAssertStateResetGenerationLo:
		  return (PLI_INT32)(uint32_t)(reset_generation_ & UINT64_C(0xffffffff));
		case vpipAssertStateResetGenerationHi:
		  return (PLI_INT32)(uint32_t)(reset_generation_ >> 32);
		default: return -1;
	    }
	}

	/* A probe that stands for an assertion whose registration has not
	   run yet: it has the kind's assertion_type bit and matches every
	   directive. */
      void make_control_probe(int type_bit)
	{
	    ctl_type_ = type_bit;
	    ctl_dir_ = 7;
	}

      void report_control_reset(void)
	{
	    if (deferred_source_id_) fire(cbAssertionReset);
	}

      vpiHandle add_cb(int reason, vpi_assertion_cb_func cb, char*data,
		       vpiHandle report = 0)
      {
            __vpiAssertionCallback*callback =
                  new __vpiAssertionCallback(reason, cb, data);
            assert_cb_t c;
            c.callback = callback;
	    c.report = report ? report : this;
	    cbs_.push_back(c);
            return callback;
      }

      void report_immediate_cover(bool success)
      {
	    attempts_ += 1;
	    if (success) {
		  successes_ += 1;
		  coverage_success();
	    }
      }

      __vpiScope* coverage_scope() const { return scope_; }
      bool coverable() const
      {
	      // Concurrent and immediate assert, cover and assume. The other
	      // control types include expect and nonassertion violation checks.
	    return scope_ && coverage_source_ && (ctl_type_ & (1 | 2 | 4 | 8));
      }
      void coverage_start(bool enabled) { coverage_enabled_ = enabled; }
      void coverage_reset() { coverage_hit_ = false; }
      bool coverage_hit() const { return coverage_hit_; }
      void coverage_merge_hit() { coverage_hit_ = true; }
      string coverage_identity() const
      {
	    // Length-delimit path components, since escaped identifiers can
	    // contain a dot. Source ordinals separate assertions on one line.
	    string key;
	    auto field = [&key](const string&value) {
		  key += to_string(value.size()) + ':' + value;
	    };
	    for (auto*scope = scope_; scope; scope = scope->scope)
		  field(scope->scope_name());
	    key += '|';
	    field(file_);
	    field(to_string(line_));
	    field(name_);
	    field(to_string(ctl_type_));
	    field(to_string(ctl_dir_));
	    field(to_string(idx_ >= 0 ? idx_ : deferred_source_id_
				 ? deferred_source_id_ : immediate_source_id_));
	    return key;
      }

      void report_immediate_assertion(bool success,
				      vpiHandle fail_expr = nullptr)
      {
	    attempts_ += 1;
	    if (success)
		  fire(cbAssertionSuccess);
	    else
		  fire_(cbAssertionFailure, -1, fail_expr);
      }

      bool report_deferred_cover_failure(void)
      {
	    if (!deferred_source_id_ || deferred_type_ != vpiImmediateCover)
		  return false;
	    attempts_ += 1;
	    return true;
      }

	/* Record every sampled checker clock, even when assertion control
	   suppresses a new start. Ages then index real raw simulation times
	   instead of assuming a fixed clock period or a gapless START ring. */
      void clock_tick()
      {
	    int depth = latency_ > step_depth_ ? latency_ : step_depth_;
	    if (depth < 0) return;
	    clocks_.push_back(schedule_simtime());
	    while ((int)clocks_.size() > depth + 1)
		  clocks_.erase(clocks_.begin());
	    if (step_wait_)
		  step_ctl_.erase(step_ctl_.begin(), step_ctl_.lower_bound(clocks_.front()));
      }

	/* IEEE 1800-2023 39.5.2 with the 2026-11-12 ruling (SVA Q7): an
	   EnableStep/DisableStep names an attempt by its start time and
	   applies when issued before that attempt starts, or during its own
	   cbAssertionStart callback; later it has no effect. step_ctl_ maps
	   start time -> whether that attempt has started. */
      PLI_INT32 step_control(vvp_time64_t start, bool enable)
      {
	    if (!steps_ok_) {
		  if (!steps_refused_)
			vpi_printf("sorry: %s:%d: per-attempt step callbacks are "
				   "not supported for this assertion form; "
				   "vpiAssertionEnableStep has no effect.\n",
				   file_.c_str(), line_);
		  steps_refused_ = true;
		  return 0;
	    }
	    vvp_time64_t now = schedule_simtime();
	    bool open = start > now
		  || (start == now && (in_start_ || start_now_ != now));
	    if (!open) return 0;
	    if (enable)
		  step_ctl_[start] = (start == now && in_start_);
	    else
		  step_ctl_.erase(start);
	    return 1;
      }

      int serial(void) const { return attempts_; }

      void step_row(int row, int reason, int from, int to, int n,
		    const char*const*files, const PLI_INT32*lines,
		    const char*const*texts)
      {
	    if (row < 1) return;
	    if ((size_t)row > step_rows_.size()) step_rows_.resize(row);
	    step_row_t&r = step_rows_[row-1];
	    r.reason = reason;
	    r.from = from;
	    r.to = to;
	    for (int i = 0 ; i < n ; i += 1)
		  r.exprs.push_back(expr_handle_(files[i], lines[i], texts[i]));
      }

      void step(int row, int age, int serial)
      {
	    if (step_wait_ && serial == SVA_STEP_WAIT_CLEAR) {
		  clear_wait_steps_();
		  return;
	    }
	    if (row < 1 || (size_t)row > step_rows_.size()) return;
	    step_row_t&r = step_rows_[row-1];
	    if (step_wait_ && serial == SVA_STEP_WAIT_TICK) {
		    /* A callback can kill/reset the checker and clear the list.
		       Copy each start time and recheck the size after delivery. */
		  const size_t count = wait_starts_.size();
		  for (size_t i = 0; i < count && i < wait_starts_.size(); ++i)
			deliver_(r.reason, wait_starts_[i], r.from, r.to, r.exprs);
		  if (r.to == 1) wait_starts_.clear();
		  return;
	    }
	    if (step_ctl_.empty()) return;
	    vvp_time64_t start_raw;
	    if (serial > 0) {
		  std::map<int,vvp_time64_t>::const_iterator it =
			serial_start_.find(serial);
		  if (it == serial_start_.end()) return;
		  start_raw = it->second;
	    } else if (age >= 0 && (size_t)age < clocks_.size()) {
		  start_raw = clocks_[clocks_.size() - 1 - age];
	    } else {
		  return;
	    }
	    auto on = step_ctl_.find(start_raw);
	    if (on == step_ctl_.end() || !on->second) return;
	    if (step_wait_ && serial == SVA_STEP_WAIT_ENTER) {
		    /* At the first eligible tick, acceptance ends the attempt.
		       A miss hands its identity off from the clock history. */
		  if (r.reason == cbAssertionStepSuccess && r.to != 1)
			wait_starts_.push_back(start_raw);
		  step_ctl_.erase(on);
	    }
	    deliver_(r.reason, start_raw, r.from, r.to, r.exprs);
      }

	/* The automaton checker's description, for nfa_step(). */
      void nfa(int nstates, int start, int accept, int nguards,
	       const char*const*files, const PLI_INT32*lines,
	       const char*const*texts, int nwords, const PLI_INT32*words)
      {
	    const bool side = nfa_.nstates != 0;
	    nfa_desc_t&d = side ? nfa_side_ : nfa_;
	    d.nstates = nstates;
	    d.start = start;
	    d.accept = accept;
	    d.is_side = side;
	    if (!side) {
		  nfa_.guards.clear();
		  for (int g = 0 ; g < nguards ; g += 1)
			nfa_.guards.push_back(expr_handle_(files[g], lines[g],
						     texts[g]));
		  d.offset = 0;
	    } else {
		  /* Consequence states are numbered after the antecedent states. */
		  d.offset = nfa_.nstates;
	    }
	    d.edges.clear();
	    for (int w = 0 ; w + 2 < nwords ; ) {
		  nfa_edge_t e;
		  e.from = words[w++];
		  e.to = words[w++];
		  int n = words[w++];
		  for (int i = 0 ; i < n && w < nwords ; i += 1)
			e.guards.push_back(words[w++]);
		  d.edges.push_back(e);
	    }
      }

	/* 39.4.2: replace one step row expression's source-text wrapper
	   with the boolean itself. */
      void step_row_expr(int row, int index, vpiHandle expr)
      {
	    if (!expr || row < 1 || (size_t)row > step_rows_.size()) return;
	    step_row_t&r = step_rows_[row-1];
	    if (index < 0 || (size_t)index >= r.exprs.size()) return;
	    if (__vpiAssertionStepExpr*w =
		dynamic_cast<__vpiAssertionStepExpr*>(r.exprs[index]))
	      w->set_subject(expr);
      }

	/* 39.4.2: give a guard's handle its elaborated predicate, so
	   cbAssertionFailure's detail.failExpr identifies the expression. */
      void nfa_guard(int guard, vpiHandle expr)
      {
	    if (!expr || guard < 0 || (size_t)guard >= nfa_.guards.size()) return;
	    if (__vpiAssertionStepExpr*w =
		dynamic_cast<__vpiAssertionStepExpr*>(nfa_.guards[guard]))
	      w->set_subject(expr);
      }

	/* IEEE 1800-2017/2023 39.4.2, one tick of the slot holding the
	   attempt named by `serial': pre/nx are its state bits before and
	   after the tick, gv the guard values (binary strings, bit 0 last).
	   ob is true for a sequence or a completed implication antecedent.
	   Step reasons describe sequence progress for cover and negation too.
	   A live attempt reports one taken edge: into accept first, else from
	   the lowest state id. A dying one reports its lowest active state's
	   first guarded edge, ending with the guard that failed. An implication
	   whose antecedent died ends vacuously (a success into state 1).
	   State ids: start 0, accept 1, state j otherwise j+2. */
      void nfa_step(int serial, const char*pre, const char*nx,
		    const char*gv, int mode)
      {
	    if (mode >= 20) {
		  auto pending = fanout_pending_.find(serial);
		  if (pending == fanout_pending_.end()) return;
		  fanout_slot_t slot = std::move(pending->second);
		  fanout_pending_.erase(pending);
		  fanout_step_t cand;
		  if (mode == 22) {
			if (slot.side_dead.valid
			    && slot.side_dead.reason == cbAssertionStepFailure)
			      cand = slot.side_dead;
			else if (slot.main_dead.valid
				 && slot.main_dead.reason == cbAssertionStepFailure)
			      cand = slot.main_dead;
			else if (slot.side_dead.valid)
			      cand = slot.side_dead;
			else if (slot.main_dead.valid)
			      cand = slot.main_dead;
		  } else if (mode == 21) {
			if (slot.side_accept.valid)
			      cand = slot.side_accept;
			else if (slot.main.valid)
			      cand = slot.main;
			else if (slot.main_dead.valid)
			      cand = slot.main_dead;
			else if (slot.side.valid)
			      cand = slot.side;
			else if (slot.side_dead.valid)
			      cand = slot.side_dead;
			if (cand.valid) {
			      cand.reason = cbAssertionStepSuccess;
			      cand.to = 1;
			}
		  } else {
			if (slot.main.valid) cand = slot.main;
			if (slot.side.valid
			    && (!cand.valid || slot.side.from_id < cand.from_id))
			      cand = slot.side;
			if (cand.valid) cand.reason = cbAssertionStepSuccess;
		  }
		  if (!cand.valid) return;
		  auto it = serial_start_.find(serial);
		  if (it == serial_start_.end()) return;
		  auto on = step_ctl_.find(it->second);
		  if (on == step_ctl_.end() || !on->second) return;
		  deliver_(cand.reason, it->second, cand.from, cand.to, cand.exprs);
		  return;
	    }
	    if (step_ctl_.empty()) return;
	    std::map<int,vvp_time64_t>::const_iterator it =
		  serial_start_.find(serial);
	    if (it == serial_start_.end()) return;
	    std::map<vvp_time64_t,bool>::const_iterator on =
		  step_ctl_.find(it->second);
	    if (on == step_ctl_.end() || !on->second) return;
	    if (mode < 10) {
		  fanout_step_t cand;
		  if (nfa_candidate_(nfa_, pre, nx, gv, mode != 0, cand))
			deliver_(cand.reason, it->second, cand.from, cand.to,
				 cand.exprs);
		  return;
	    }
	    const bool side = mode >= 12;
	    const bool ob = (mode & 1) != 0;
	    fanout_step_t cand;
	    if (!nfa_candidate_(side ? nfa_side_ : nfa_, pre, nx, gv, ob, cand))
		  return;
	    fanout_slot_t&slot = fanout_pending_[serial];
	    auto keep = [](fanout_step_t&dst, const fanout_step_t&src) {
		  if (!dst.valid || src.from_id < dst.from_id) dst = src;
	    };
	    if (!side) {
		  if (cand.alive) keep(slot.main, cand);
		  else keep(slot.main_dead, cand);
	    } else {
		  if (cand.alive) {
			keep(slot.side, cand);
			if (cand.accept) keep(slot.side_accept, cand);
		  } else {
			keep(slot.side_dead, cand);
		  }
	    }
      }

      void nfa_failure(int record, const char*pre, const char*gv,
		       const s_vpi_time*start)
      {
	    if (record < 0) return;
	    if (start) {
		  int from;
		  size_t passed;
		  const nfa_edge_t*edge = nfa_dying_edge_(nfa_, pre, gv, from, passed);
		  vpiHandle expr = edge && passed < edge->guards.size()
				? nfa_.guards[edge->guards[passed]] : nullptr;
		    /* The checker uses one index per verdict, bounded by its
		       slot count. A canceled dispatch can leave an index to
		       be overwritten when a new verdict uses it. */
		  nfa_failures_[record] = {vpip_timestruct_to_time(start),
					   schedule_simtime(), expr};
	    } else {
		  auto it = nfa_failures_.find(record);
		  if (it == nfa_failures_.end()) return;
		  const nfa_failure_t failure = it->second;
		  nfa_failures_.erase(it);
		  fire_(cbAssertionFailure, -1, failure.expr, &failure);
	    }
      }

    private:
      void clear_wait_steps_()
      {
	    wait_starts_.clear();
	      /* Preserve requests for attempts that have yet to begin. */
	    const vvp_time64_t now = schedule_simtime();
	    auto end = step_ctl_.lower_bound(now);
	    if (end != step_ctl_.end() && end->first == now && end->second) ++end;
	    step_ctl_.erase(step_ctl_.begin(), end);
      }

      void deliver_(int reason, vvp_time64_t start_raw, int from, int to,
		    const std::vector<vpiHandle>&exprs)
      {
	    s_vpi_assertion_step_info stepinfo;
	    stepinfo.matched_expression_count = (PLI_INT32)exprs.size();
	    stepinfo.matched_exprs = exprs.empty() ? 0
				   : const_cast<vpiHandle*>(&exprs[0]);
	    stepinfo.stateFrom = from;
	    stepinfo.stateTo = to;
	    s_vpi_attempt_info info;
	    info.detail.step = &stepinfo;
	    info.attemptStartTime.type = vpiSimTime;
	    vpip_time_to_timestruct(&info.attemptStartTime, start_raw);
	    info.attemptStartTime.real = 0.0;
	    s_vpi_time t;
	    t.type = vpiSimTime;
	    vpip_time_to_timestruct(&t, schedule_simtime());
	    t.real = 0.0;
	    for (size_t i = 0 ; i < cbs_.size() ; i += 1)
		  if (cbs_[i].callback->reason() == reason
		      && cbs_[i].callback->active())
			cbs_[i].callback->call(&t, this, &info);
      }

      vpiHandle expr_handle_(const char*file_arg, int line, const char*text)
      {
	    std::string file = file_arg && file_arg[0] ? file_arg : file_;
	    vpiHandle&h = step_exprs_[file + ":" + std::to_string(line)
				      + ":" + text];
	    if (!h) h = new __vpiAssertionStepExpr(file, line, text);
	    return h;
      }

    public:

	/* Bookkeeping around one attempt's cbAssertionStart dispatch: forget
	   requests for start times that passed without a start, mark this
	   start time's request as started, and name the attempt by serial
	   for checkers that cannot recover its start from a clock age. */
      void fire(int reason, int age = -1, int row = 0)
      {
	    switch (reason) {
		case vpipAssertReportCoverageSuccess:
		  coverage_explicit_ = true;
		  coverage_success();
		  return;
		case cbAssertionSuccess:
		case cbAssertionVacuousSuccess:
		  if (!coverage_explicit_) coverage_success();
		  break;
		case vpipAssertReportDispatchSuccess:
		  reason = cbAssertionSuccess;
		  break;
		case vpipAssertReportDispatchVacuousSuccess:
		  reason = cbAssertionVacuousSuccess;
		  break;
	    }
	    if (reason == cbAssertionStepSuccess
		|| reason == cbAssertionStepFailure)
		  return;  // steps go through step() only, per attempt
	    if (reason != cbAssertionStart) {
		  vpiHandle expr = nullptr;
		  if (reason == cbAssertionFailure && row > 0
		      && (size_t)row <= step_rows_.size()) {
			const step_row_t&entry = step_rows_[row-1];
			if (entry.reason == reason && !entry.exprs.empty())
			      expr = entry.exprs.back();
		  }
		  fire_(reason, age, expr);
		  return;
	    }
	    vvp_time64_t now = schedule_simtime();
	    for (std::map<vvp_time64_t,bool>::iterator it = step_ctl_.begin();
		 it != step_ctl_.end() && it->first <= now ; ) {
		  if (it->first == now) it->second = true;
		  if (it->first < now && !it->second) step_ctl_.erase(it++);
		  else ++it;
	    }
	    start_now_ = now;
	    in_start_ = true;
	    fire_(reason, age);
	    in_start_ = false;
	    if (!step_wait_ && step_ctl_.count(now)) serial_start_[attempts_] = now;
      }

    private:
      void coverage_success()
      {
	    if (coverage_enabled_) coverage_hit_ = true;
      }

    public:
      struct nfa_failure_t {
	    vvp_time64_t start, verdict;
	    vpiHandle expr;
      };

	/* All live Boolean-until attempts see the same verdict. Transfer their
	   start times as a group, then consume them one at a time in Reactive. */
      PLI_UINT64 until_cohort(int op, int reason)
      {
	    if (op == vpipAssertCohortStart) {
		  if (!until_cohort_) until_cohort_.reset(new until_cohort_t);
		  until_cohort_->live.push_back(schedule_simtime());
		  fire(cbAssertionStart);
		  return 0;
	    }
	    if (!until_cohort_) return 0;
	    if (op == vpipAssertCohortClear) {
		  until_cohort_->live.clear();
		  return 0;
	    }
	    if (reason != cbAssertionSuccess && reason != cbAssertionFailure)
		  return 0;
	    auto&due = reason == cbAssertionSuccess ? until_cohort_->passed
						  : until_cohort_->failed;
	    if (op == vpipAssertCohortPublish) {
		  auto&live = until_cohort_->live;
		  const auto count = live.size();
		  due.splice(due.end(), live);
		  return count;
	    }
	    if (op == vpipAssertCohortReport && !due.empty()) {
		  const vvp_time64_t start = due.front();
		  due.pop_front();
		  fire_(reason, -1, nullptr, nullptr, &start);
	    }
	    return 0;
      }

      void fire_source_at(int reason, const s_vpi_time*source)
      {
	    fire_(reason, -1, nullptr, nullptr, nullptr, source);
      }

    private:
	/* Fire every registered callback whose reason matches. age < 0 keeps
	   the established two-argument report behavior for other checkers. */
      void fire_(int reason, int age, vpiHandle fail_expr = nullptr,
		 const nfa_failure_t*failure = nullptr,
		 const vvp_time64_t*start = nullptr,
		 const s_vpi_time*source = nullptr)
      {
	      /* A passing deferred immediate cover is reported only after its
	         result survives the assertion report queue. A failing cover's
	         matured evaluation is counted separately without a failure event. */
	      if (deferred_source_id_ && deferred_type_ == vpiImmediateCover
	          && reason == cbAssertionSuccess)
		    attempts_ += 1;
	    if (reason == cbAssertionStart) attempts_ += 1;
	    else if (reason == cbAssertionSuccess) successes_ += 1;
	    else if (reason == cbAssertionVacuousSuccess) vacuous_successes_ += 1;
	    else if (reason == cbAssertionFailure) failures_ += 1;
	    if (cbs_.empty()) return;
	    /* Control and action-state events are not associated with a
	       particular assertion attempt. IEEE 1800-2017/2023 39.4.2
	       requires a NULL attempt-info pointer for these reasons. */
	    bool no_attempt_info = false;
	    switch (reason) {
	      case cbAssertionDisable:
	      case cbAssertionEnable:
	      case cbAssertionReset:
	      case cbAssertionKill:
	      case cbAssertionLock:
	      case cbAssertionUnlock:
	      case cbAssertionEnablePassAction:
	      case cbAssertionEnableFailAction:
	      case cbAssertionDisablePassAction:
	      case cbAssertionDisableFailAction:
	      case cbAssertionEnableNonvacuousAction:
	      case cbAssertionDisableVacuousAction:
		  no_attempt_info = true;
		  break;
	      default:
		  break;
	    }
	    vvp_time64_t now_raw = failure ? failure->verdict : schedule_simtime();
	    s_vpi_time t;
	    t.type = vpiSimTime;
	    if (source)
		  t = *source;
	    else
		  vpip_time_to_timestruct(&t, now_raw);
	    t.real = 0.0;

	      /* M12-2: recover a completing attempt's real start time.
		 For a fixed-latency automaton every attempt takes
		 exactly latency_ ticks, so the START-time ring (kept to
		 the last latency_+1 launch times) has the completing
		 attempt's start at its front. START launches now, so its
		 attemptStartTime is now. Variable/unknown latency
		 (latency_ < 0) reports now, which is exact for same-tick
		 assertions. */
	    vvp_time64_t start_raw = now_raw;
	    if (source) {
		  start_raw = (vvp_time64_t(source->high) << 32) | source->low;
	    } else if (failure) {
		  start_raw = failure->start;
	    } else if (start) {
		  start_raw = *start;
	    } else if (age >= 0) {
		  if ((size_t)age < clocks_.size())
			start_raw = clocks_[clocks_.size() - 1 - age];
		  else {
			vpi_printf("SVA internal error: missing clock for assertion "
				   "attempt age %d.\n", age);
			return;
		  }
	    } else if (reason == cbAssertionStart) {
		  if (latency_ >= 0) {
			starts_.push_back(now_raw);
			while ((int)starts_.size() > latency_ + 1)
			      starts_.erase(starts_.begin());
		  }
	    } else if ((reason == cbAssertionSuccess
			|| (reason == cbAssertionFailure && fail_full_latency_))
		       && latency_ >= 0
		       && (int)starts_.size() == latency_ + 1) {
		    // An accept always consumes the full latency, so the
		    // ring front is this attempt's launch. A failure only
		    // does when the checker guarantees it (an early death
		    // would otherwise be attributed to an older start).
		  start_raw = starts_.front();
	    }
	    s_vpi_time st;
	    st.type = vpiSimTime;
	    vpip_time_to_timestruct(&st, start_raw);
	    st.real = 0.0;

	    s_vpi_attempt_info info;
	    info.detail.failExpr = reason == cbAssertionFailure ? fail_expr : nullptr;
	    info.attemptStartTime = st;
	    for (size_t i = 0 ; i < cbs_.size() ; i += 1) {
		  if (cbs_[i].callback->reason() == reason
		      && cbs_[i].callback->active())
		  cbs_[i].callback->call(&t, cbs_[i].report,
				 no_attempt_info ? 0 : &info);
	    }
      }

    private:
      bool nexttime_overflow_(const char*counter)
	{
	    vpi_printf("SVA runtime error: nexttime repetition %s overflow in %s.\n",
		       counter, vpi_get_str(vpiFullName));
	    nexttime_clear();
	    vpip_set_return_value(1);
	    schedule_finish(0);
	    return false;
	}

      void nexttime_fail_(std::deque<nexttime_attempt_t>&attempts)
	{
	    for (const nexttime_attempt_t&attempt : attempts)
		  nexttime_->verdicts.push_back({cbAssertionFailure, attempt.start});
	    attempts.clear();
	}

      std::unique_ptr<nexttime_state_t> nexttime_;
      int idx_;
      std::string name_;
      std::string file_;
      int line_;
      __vpiScope*scope_;
      std::vector<assert_cb_t> cbs_;
      int attempts_ = 0;
      int successes_ = 0;
      int vacuous_successes_ = 0;
      int failures_ = 0;
      bool coverage_enabled_ = true;
      bool coverage_hit_ = false;
      bool coverage_explicit_ = false;
      int latency_;                    // M12-2: fixed tick latency, or -1
      bool fail_full_latency_;         // M12-1: failures run full latency
      int assertion_type_ = vpiAssert;
      bool coverage_source_ = true;
      unsigned long deferred_source_id_ = 0;
      int deferred_type_ = vpiUndefined;
      int immediate_source_id_ = 0;
      int immediate_type_ = vpiUndefined;
	/* IEEE 1800-2023 39.3.2 source range; <= 0 means unknown. */
      int start_line_ = 0;
      int start_col_ = -1;
      int end_line_ = 0;
      int end_col_ = -1;
	/* IEEE 1800-2023 20.11 control state. */
      int ctl_type_ = 1;                 // Table 20-6 assertion_type bit
      int ctl_dir_ = 1;                  // Table 20-7 directive_type bit
      int proc_id_ = 0;
      PLI_INT32 proc_matured_ = 0;
      bool proc_each_ = false;
      bool proc_multi_noted_ = false;
      std::vector< std::vector<vvp_vector4_t> > proc_saved_;
      std::vector< std::vector<vvp_vector4_t> > proc_taken_;
      bool locked_ = false;
      bool ended_ = false;
      bool vpi_action_noted_ = false;
      __vpiAssertionInst*inst_ = 0;
	/* 37.52/37.54 (#3904): preserved property expression graph roots. */
      std::vector<__vpiPropNode*> prop_graph_;
	/* #3903: the preserved source property expression graph; empty when
	   the property has no plain cycle delay to preserve. */
      std::vector<__vpiSourceNode*> source_graph_;
      bool enabled_ = true;
      unsigned kill_generation_ = 0;
      uint64_t reset_generation_ = 0;
      bool fail_action_ = true;
      bool pass_nonvacuous_ = true;
      bool pass_vacuous_ = true;
      std::vector<vvp_time64_t> starts_;  // M12-2: recent attempt starts
      std::vector<vvp_time64_t> clocks_;  // Raw sampled times, including off gaps
      struct until_cohort_t {
	    std::list<vvp_time64_t> live, passed, failed;
      };
      std::unique_ptr<until_cohort_t> until_cohort_;
	/* 39.5.2 per-attempt stepping. Linear final waits retire requests
	   at handoff or when the clock history ages out. Serial callers
	   retain the existing start records for the run. */
      bool steps_ok_ = false;
      bool step_wait_ = false;
      bool steps_refused_ = false;
      int step_depth_ = -1;
      bool in_start_ = false;
      vvp_time64_t start_now_ = ~(vvp_time64_t)0;
      std::map<vvp_time64_t,bool> step_ctl_;
      std::vector<vvp_time64_t> wait_starts_;  // Mature, step-enabled attempts
      std::map<int,vvp_time64_t> serial_start_;
      std::map<std::string,vpiHandle> step_exprs_;
      struct step_row_t {
	    int reason = 0, from = 0, to = 0;
	    std::vector<vpiHandle> exprs;
      };
      std::vector<step_row_t> step_rows_;
      struct nfa_edge_t {
	    int from = 0, to = 0;
	    std::vector<int> guards;
      };
      struct nfa_desc_t {
	    int nstates = 0, start = 0, accept = 0, offset = 0;
	    bool is_side = false;
	    std::vector<vpiHandle> guards;
	    std::vector<nfa_edge_t> edges;
      };
      struct fanout_step_t {
	    bool valid = false, alive = false, accept = false;
	    int reason = 0, from = 0, to = 0, from_id = 0;
	    std::vector<vpiHandle> exprs;
      };
      struct fanout_slot_t {
	    fanout_step_t main, main_dead, side, side_accept, side_dead;
      };
      nfa_desc_t nfa_, nfa_side_;
      std::map<int,fanout_slot_t> fanout_pending_;
      std::map<int,nfa_failure_t> nfa_failures_;

      static bool nfa_bit_(const char*value, int index)
      {
	    const size_t len = strlen(value);
	    return index >= 0 && (size_t)index < len && value[len-1-index] == '1';
      }

      int nfa_state_id_(const nfa_desc_t&d, int state) const
      {
	    if (d.is_side)
		  return d.offset + state + 2;
	    if (nfa_side_.nstates != 0)
		  return state == d.start ? 0 : state + 2;
	    return state == d.start ? 0 : state == d.accept ? 1 : state + 2;
      }

      const nfa_edge_t* nfa_dying_edge_(const nfa_desc_t&d,
				       const char*pre, const char*gv,
				       int&from, size_t&passed) const
      {
	    from = -1;
	    for (int j = 0 ; j < d.nstates ; j += 1)
		  if (nfa_bit_(pre, j)
		      && (from < 0
			  || nfa_state_id_(d, j) < nfa_state_id_(d, from)))
			from = j;
	    const nfa_edge_t*first = nullptr;
	    for (const nfa_edge_t&e : d.edges)
		  if (e.from == from
		      && (!first || (first->guards.empty() && !e.guards.empty())))
			first = &e;
	    passed = 0;
	    if (first)
		  for (int g : first->guards) {
			if (!nfa_bit_(gv, g)) break;
			++passed;
		  }
	    return first;
      }

      std::vector<vpiHandle> nfa_exprs_(const nfa_edge_t&e, size_t n) const
      {
	    std::vector<vpiHandle> r;
	    for (size_t i = 0 ; i < n && i < e.guards.size() ; i += 1)
		  r.push_back(nfa_.guards[e.guards[i]]);
	    return r;
      }

      bool nfa_candidate_(const nfa_desc_t&d, const char*pre, const char*nx,
			  const char*gv, bool ob, fanout_step_t&out) const
      {
	    bool alive = false;
	    for (int j = 0 ; j < d.nstates ; j += 1)
		  alive = alive || nfa_bit_(nx, j);
	    if (alive) {
		  const nfa_edge_t*best = 0;
		  for (const nfa_edge_t&e : d.edges) {
			bool taken = nfa_bit_(pre, e.from) && nfa_bit_(nx, e.to);
			for (int g : e.guards) taken = taken && nfa_bit_(gv, g);
			if (!taken) continue;
			if (!best
			    || (e.to == d.accept && best->to != d.accept)
			    || ((e.to == d.accept) == (best->to == d.accept)
				&& nfa_state_id_(d, e.from)
				< nfa_state_id_(d, best->from)))
			      best = &e;
		  }
		  if (!best) return false;
		  out.valid = true;
		  out.alive = true;
		  out.accept = best->to == d.accept;
		  out.reason = cbAssertionStepSuccess;
		  out.from = nfa_state_id_(d, best->from);
		  out.to = nfa_state_id_(d, best->to);
		  out.from_id = out.from;
		  out.exprs = nfa_exprs_(*best, best->guards.size());
		  return true;
	    }
	    int from;
	    size_t passed;
	    const nfa_edge_t*edge = nfa_dying_edge_(d, pre, gv, from, passed);
	    if (from < 0) return false;
	    out.valid = true;
	    out.alive = false;
	    out.accept = false;
	    out.reason = ob ? cbAssertionStepFailure : cbAssertionStepSuccess;
	    out.from = nfa_state_id_(d, from);
	    out.to = !ob || !edge ? nfa_state_id_(d, d.accept)
				  : nfa_state_id_(d, edge->to);
	    out.from_id = out.from;
	    if (edge) out.exprs = nfa_exprs_(*edge, passed + 1);
	    return true;
      }

      static bool nfa_better_(const fanout_step_t&a,
			      const fanout_step_t&b)
      {
	    if (a.alive != b.alive) return a.alive;
	    if (a.alive && a.accept != b.accept) return a.accept;
	    if (a.from_id != b.from_id) return a.from_id < b.from_id;
	    return false;
      }
};

static std::vector<__vpiAssertion*> assertion_registry;

static string coverage_design_signature;

bool compile_coverage_design(const char*signature)
{
      if (!coverage_design_signature.empty() || strlen(signature) != 16
	  || strspn(signature, "0123456789abcdef") != 16)
	    return false;
      coverage_design_signature = signature;
      return true;
}

// Clause 40 snapshots contain one coverage type. Rows are in canonical
// identity order, followed by a checksum of the header and rows.
static const char coverage_snapshot_magic[] = "IVL_COVERAGE_DB 1\n";
static const PLI_INT32 coverage_assertion_type = 20;
static const PLI_INT32 coverage_statement_type = 22;
static const PLI_INT32 coverage_toggle_type = 23;

static string coverage_snapshot_type_name(PLI_INT32 type)
{
      if (type == coverage_toggle_type) return "TOGGLE\n";
      if (type == coverage_statement_type) return "STATEMENT\n";
      return "ASSERTION\n";
}

static string coverage_snapshot_prefix(PLI_INT32 type)
{
      return coverage_snapshot_magic + coverage_design_signature + "\n"
           + coverage_snapshot_type_name(type);
}

static int coverage_snapshot_stat(const char*path, struct stat*status)
{
#if defined(_WIN32)
      return stat(path, status);
#else
      return lstat(path, status);
#endif
}

static void coverage_snapshot_remove(const char*path)
{
      struct stat status;
      if (path && coverage_snapshot_stat(path, &status) == 0 && S_ISREG(status.st_mode))
	    unlink(path);
}

static bool coverage_snapshot_write(const char*path, const string&contents)
{
      struct stat status;
      int found = coverage_snapshot_stat(path, &status);
      if (found == 0 ? !S_ISREG(status.st_mode) : errno != ENOENT)
	    return false;

      string temp = string(path) + ".tmp." + to_string(getpid());
      int flags = O_WRONLY | O_CREAT | O_EXCL;
#ifdef O_BINARY
      flags |= O_BINARY;
#endif
      int fd = open(temp.c_str(), flags, 0666);
      if (fd >= 0) {
	    FILE*file = fdopen(fd, "wb");
	    bool written = false;
	    if (file) {
		  written = fwrite(contents.data(), 1, contents.size(), file) == contents.size();
		  if (fclose(file) != 0) written = false;
	    } else {
		  close(fd);
	    }
	    if (written) {
#if defined(_WIN32)
		  if (MoveFileExA(temp.c_str(), path, MOVEFILE_REPLACE_EXISTING))
#else
		  if (rename(temp.c_str(), path) == 0)
#endif
			return true;
	    }
	    unlink(temp.c_str());
      }

      // Clause 40.3.2.5 removes the named entry on a failed save,
      // including an earlier snapshot that the call tried to overwrite.
      coverage_snapshot_remove(path);
      return false;
}

static bool coverage_snapshot_match(FILE*file, const string&expected)
{
      char buffer[256];
      for (size_t pos = 0; pos < expected.size(); ) {
	    size_t size = min(sizeof buffer, expected.size() - pos);
	    if (fread(buffer, 1, size, file) != size
		|| memcmp(buffer, expected.data() + pos, size) != 0)
		  return false;
	    pos += size;
      }
      return true;
}

using coverage_rows = map<string, __vpiAssertion*>;

struct toggle_snapshot_row {
      vvp_toggle_point* point;
      unsigned word_index;
      unsigned word_width;
};
using toggle_rows = map<string, toggle_snapshot_row>;

static bool coverage_assertion_rows(coverage_rows&rows)
{
      for (auto*assertion : assertion_registry) {
	    if (assertion->coverable() &&
		!rows.emplace(assertion->coverage_identity(), assertion).second)
		  return false;
      }
      return true;
}

static bool coverage_toggle_rows(toggle_rows&rows)
{
      if (!toggle_inventory) return true;
      for (auto&owner : *toggle_inventory) {
	    for (auto&point : owner.second.points) {
		  unsigned width = point.seen_zero.size();
		  unsigned word_width = point.snapshot_word_width;
		  unsigned word_count = point.snapshot_word_count;
		  if (!word_width || !word_count || word_count > UINT_MAX / word_width
		      || width != word_width * word_count)
			return false;
		  for (unsigned word = 0; word < word_count; word += 1) {
			string key = point.snapshot_identity + "|word=" + to_string(word)
			             + "|width=" + to_string(word_width);
			toggle_snapshot_row row = {&point, word, word_width};
			if (!rows.emplace(key, row).second) return false;
		  }
	    }
      }
      return true;
}

static string coverage_toggle_mask_hex(const vvp_vector2_t&mask,
				       unsigned base, unsigned width)
{
      static const char digits[] = "0123456789abcdef";
      string hex((width + 3) / 4, '0');
      for (size_t nibble = 0; nibble < hex.size(); nibble += 1) {
	    unsigned value = 0;
	    for (unsigned bit = 0; bit < 4; bit += 1) {
		  unsigned pos = nibble * 4 + bit;
		  if (pos < width && mask.value(base + pos)) value |= 1u << bit;
	    }
	    hex[nibble] = digits[value];
      }
      return hex;
}

static int coverage_toggle_hex_value(char ch)
{
      if (ch >= '0' && ch <= '9') return ch - '0';
      if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
      if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
      return -1;
}

static bool coverage_toggle_mask_valid(const char*text, unsigned width)
{
      size_t hexlen = (width + 3) / 4;
      for (size_t idx = 0; idx < hexlen; idx += 1) {
	    int value = coverage_toggle_hex_value(text[idx]);
	    if (value < 0) return false;
	    if (idx + 1 == hexlen && (width & 3) != 0
		&& (value >> (width & 3)) != 0)
		  return false;
      }
      return true;
}

static void coverage_toggle_mask_apply(vvp_vector2_t&mask, unsigned base,
				       unsigned width, const char*text)
{
      size_t hexlen = (width + 3) / 4;
      for (size_t nibble = 0; nibble < hexlen; nibble += 1) {
	    int value = coverage_toggle_hex_value(text[nibble]);
	    for (unsigned bit = 0; bit < 4; bit += 1) {
		  unsigned pos = nibble * 4 + bit;
		  if (pos < width && (value & (1 << bit)))
			mask.set_bit(base + pos, 1);
	    }
      }
}

static bool coverage_snapshot_read_header(FILE*input, coverage_hash&checksum,
					  PLI_INT32&file_type)
{
      if (coverage_design_signature.empty()) return false;
      const string magic = coverage_snapshot_magic;
      const string signature = coverage_design_signature + '\n';
      if (!coverage_snapshot_match(input, magic)
	  || !coverage_snapshot_match(input, signature))
	    return false;
      checksum.add(magic.data(), magic.size());
      checksum.add(signature.data(), signature.size());

      char type[16];
      size_t len = 0;
      int ch;
      while ((ch = fgetc(input)) != EOF && ch != '\n') {
	    if (len + 1 >= sizeof type) return false;
	    type[len++] = static_cast<char>(ch);
      }
      if (ch != '\n') return false;
      if (len == 9 && memcmp(type, "ASSERTION", 9) == 0)
	    file_type = coverage_assertion_type;
      else if (len == 9 && memcmp(type, "STATEMENT", 9) == 0)
	    file_type = coverage_statement_type;
      else if (len == 6 && memcmp(type, "TOGGLE", 6) == 0)
	    file_type = coverage_toggle_type;
      else
	    return false;
      type[len++] = '\n';
      checksum.add(type, len);
      return true;
}

static bool coverage_snapshot_finish(FILE*input, coverage_hash&checksum)
{
      return coverage_snapshot_match(input, "END " + checksum.hex() + '\n')
	    && fgetc(input) == EOF && !ferror(input);
}

static bool coverage_snapshot_read_assertion(FILE*input, coverage_hash&checksum,
					     const coverage_rows&rows,
					     vector<__vpiAssertion*>&hits)
{
      for (const auto&row : rows) {
	    if (!coverage_snapshot_match(input, row.first)) return false;
	    char bit[2];
	    if (fread(bit, 1, sizeof bit, input) != sizeof bit
		|| (bit[0] != '0' && bit[0] != '1') || bit[1] != '\n')
		  return false;
	    checksum.add(row.first.data(), row.first.size());
	    checksum.add(bit, sizeof bit);
	    if (bit[0] == '1') hits.push_back(row.second);
      }
      return true;
}

struct stmt_snapshot_row {
      bool* hit;
      uint64_t* hits;
};
using stmt_rows = map<string, stmt_snapshot_row>;

static bool coverage_statement_rows(stmt_rows&rows);
static bool coverage_snapshot_read_statement(FILE*input, coverage_hash&checksum,
					     const stmt_rows&rows,
					     vector<stmt_snapshot_row>&hits);
static void coverage_statement_merge(const stmt_snapshot_row&row);

struct toggle_snapshot_pending {
      toggle_snapshot_row row;
      string zero;
      string one;
};

static bool coverage_snapshot_read_toggle(FILE*input, coverage_hash&checksum,
					  const toggle_rows&rows,
					  vector<toggle_snapshot_pending>&pending)
{
      for (const auto&row : rows) {
	    if (!coverage_snapshot_match(input, row.first)) return false;
	    checksum.add(row.first.data(), row.first.size());
	    unsigned width = row.second.word_width;
	    size_t hexlen = (width + 3) / 4;
	    string tail(2 * hexlen + 3, '\0');
	    if (fread(&tail[0], 1, tail.size(), input) != tail.size()
		|| tail[0] != ' ' || tail[1 + hexlen] != ' '
		|| tail[tail.size() - 1] != '\n'
		|| !coverage_toggle_mask_valid(tail.data() + 1, width)
		|| !coverage_toggle_mask_valid(tail.data() + 2 + hexlen, width))
		  return false;
	    checksum.add(tail.data(), tail.size());
	    toggle_snapshot_pending entry;
	    entry.row = row.second;
	    entry.zero = tail.substr(1, hexlen);
	    entry.one = tail.substr(2 + hexlen, hexlen);
	    pending.push_back(entry);
      }
      return true;
}

PLI_INT32 vpip_coverage_snapshot(PLI_INT32 save, PLI_INT32 type,
			       const char*name)
{
      bool is_assertion = type == coverage_assertion_type;
      bool is_statement = type == coverage_statement_type;
      bool is_toggle = type == coverage_toggle_type;
      if (save && !is_assertion && !is_statement && !is_toggle) return 0;

      coverage_rows arows;
      stmt_rows srows;
      toggle_rows trows;
      if (!save || is_assertion) {
	    if (!coverage_assertion_rows(arows)) {
		  if (save) coverage_snapshot_remove(name);
		  return -1;
	    }
      }
      if (!save || is_statement) {
	    if (!coverage_statement_rows(srows)) {
		  if (save) coverage_snapshot_remove(name);
		  return -1;
	    }
      }
      if (!save || is_toggle) {
	    if (!coverage_toggle_rows(trows)) {
		  if (save) coverage_snapshot_remove(name);
		  return -1;
	    }
      }

      if (save) {
	    size_t count = is_toggle ? trows.size()
	                 : is_statement ? srows.size() : arows.size();
	    if (count == 0) return 0;
	    if (coverage_design_signature.empty() || !name || !*name) {
		  coverage_snapshot_remove(name);
		  return -1;
	    }
	    string contents = coverage_snapshot_prefix(type);
	    if (is_toggle) {
		  for (const auto&row : trows) {
			const toggle_snapshot_row&ref = row.second;
			unsigned width = ref.word_width;
			unsigned base = ref.word_index * width;
			contents += row.first;
			contents += ' ';
			contents += coverage_toggle_mask_hex(ref.point->seen_zero, base, width);
			contents += ' ';
			contents += coverage_toggle_mask_hex(ref.point->seen_one, base, width);
			contents += '\n';
		  }
	    } else if (is_statement) {
		  for (const auto&row : srows)
			contents += row.first + (*row.second.hit ? "1\n" : "0\n");
	    } else {
		  for (const auto&row : arows)
			contents += row.first + (row.second->coverage_hit() ? "1\n" : "0\n");
	    }
	    coverage_hash checksum;
	    checksum.add(contents.data(), contents.size());
	    contents += "END " + checksum.hex() + '\n';
	    return coverage_snapshot_write(name, contents) ? 1 : -1;
      }

      if (coverage_design_signature.empty() || !name || !*name) return -1;

      int flags = O_RDONLY;
#ifdef O_BINARY
      flags |= O_BINARY;
#endif
#ifdef O_NONBLOCK
      flags |= O_NONBLOCK;
#endif
      int fd = open(name, flags);
      if (fd < 0) return -1;
      struct stat status;
      FILE*input = fstat(fd, &status) == 0 && S_ISREG(status.st_mode)
		  ? fdopen(fd, "rb") : nullptr;
      if (!input) {
	    close(fd);
	    return -1;
      }
      unique_ptr<FILE, decltype(&fclose)> file(input, fclose);

      coverage_hash checksum;
      PLI_INT32 file_type = 0;
      if (!coverage_snapshot_read_header(input, checksum, file_type))
	    return -1;

      if (file_type == coverage_assertion_type) {
	    vector<__vpiAssertion*> hits;
	    if (!coverage_snapshot_read_assertion(input, checksum, arows, hits)
		|| !coverage_snapshot_finish(input, checksum))
		  return -1;
	    if (!is_assertion) return 0;
	    for (auto*assertion : hits)
		  assertion->coverage_merge_hit();
	    return 1;
      }

      if (file_type == coverage_statement_type) {
	    vector<stmt_snapshot_row> hits;
	    if (!coverage_snapshot_read_statement(input, checksum, srows, hits)
		|| !coverage_snapshot_finish(input, checksum))
		  return -1;
	    if (!is_statement) return 0;
	    for (const auto&row : hits)
		  coverage_statement_merge(row);
	    return 1;
      }

      if (file_type == coverage_toggle_type) {
	    vector<toggle_snapshot_pending> pending;
	    if (!coverage_snapshot_read_toggle(input, checksum, trows, pending)
		|| !coverage_snapshot_finish(input, checksum))
		  return -1;
	    if (!is_toggle) return 0;
	    for (const auto&entry : pending) {
		  const toggle_snapshot_row&ref = entry.row;
		  unsigned width = ref.word_width;
		  unsigned base = ref.word_index * width;
		  coverage_toggle_mask_apply(ref.point->seen_zero, base, width,
					     entry.zero.c_str());
		  coverage_toggle_mask_apply(ref.point->seen_one, base, width,
					     entry.one.c_str());
	    }
	    return 1;
      }

      return -1;
}

static bool coverage_instance_(const __vpiScope*scope)
{
      int type = scope->get_type_code();
      return type == vpiModule || type == vpiInterface || type == vpiProgram;
}

PLI_INT32 vpip_assertion_coverage(PLI_INT32 op, PLI_INT32 hierarchical,
				 vpiHandle instance, const char*definition)
{
      if (op < vpipCovStart || op > vpipCovGetMax) return -1;

      std::set<const __vpiScope*> selected;
      bool root = definition && strcmp(definition, "$root") == 0;
      if (instance) {
	    auto*module = dynamic_cast<vpiScopeModule*>(instance);
	    if (!module || definition) return -1;
	    selected.insert(module);
      } else if (!root) {
	    if (!definition || !*definition) return -1;
	    std::vector<__vpiScope*> matched;
	    if (!resolve_coverage_definition(definition, matched)) return -1;
	    for (auto*module : matched)
		  selected.insert(module);
      }

      bool available = false;
      uint64_t count = 0;
      for (auto*assertion : assertion_registry) {
	    if (!assertion->coverable()) continue;
	    if (!root || !hierarchical) {
		  const __vpiScope*scope = assertion->coverage_scope();
		  while (scope && !selected.count(scope)) {
			if (!hierarchical && coverage_instance_(scope)) break;
			scope = scope->scope;
		  }
		  if (root ? scope != nullptr : !scope || !selected.count(scope))
			continue;
	    }

	    available = true;
	    switch (op) {
		case vpipCovStart: assertion->coverage_start(true); break;
		case vpipCovStop: assertion->coverage_start(false); break;
		case vpipCovReset: assertion->coverage_reset(); break;
		case vpipCovCheck: return 1;
		case vpipCovGet: count += assertion->coverage_hit(); break;
		case vpipCovGetMax: count += 1; break;
	    }
	    if (count > INT32_MAX) return -2;
      }
      if (op == vpipCovGet || op == vpipCovGetMax) return (PLI_INT32)count;
      if (op == vpipCovStart || op == vpipCovCheck) return available ? 1 : 0;
      return 1;
}

static std::map<std::pair<__vpiScope*,int>, __vpiAssertion*> assertion_by_key;
static std::map<std::pair<__vpiScope*,unsigned long>, __vpiAssertion*>
      deferred_assertion_by_key;
static std::map<std::pair<__vpiScope*,int>, __vpiAssertion*>
      immediate_cover_by_key;
static std::map<std::pair<__vpiScope*,int>, __vpiAssertion*>
      immediate_assertion_by_key;
static bool selector_path_prefix_(const char*path, const char*prefix)
{
      size_t len;
      if (!path || !prefix) return false;
      len = strlen(prefix);
      return strncmp(path, prefix, len) == 0
	    && (path[len] == 0 || path[len] == '.');
}

static bool scope_is_hierarchy_level_(const __vpiScope*scope)
{
      return scope->is_cell || scope->get_type_code() == vpiModule;
}

bool vpip_deferred_assert_scope_matches(__vpiScope*scope,
				       const char*selector,
				       int levels)
{
      __vpiScope*cur;
      __vpiScope*selected_module = 0;
      int depth = 0;
      const char*full;
      if (!selector) return true;
      if (!scope) return false;
      full = scope->vpi_get_str(vpiFullName);
      if (!selector_path_prefix_(full, selector)) return false;
      if (levels == 0) return true;

      /* Find the deepest module/cell scope that contains the selector. A
	 named block, task, or process in the path does not consume a level. */
      for (cur = scope; cur; cur = cur->scope) {
	    const char*cur_name;
	    if (!scope_is_hierarchy_level_(cur)) continue;
	    cur_name = cur->vpi_get_str(vpiFullName);
	    if (selector_path_prefix_(selector, cur_name)) {
		  selected_module = cur;
		  break;
	    }
      }
      if (!selected_module) return false;

      for (cur = scope; cur; cur = cur->scope) {
	    if (scope_is_hierarchy_level_(cur)) depth += 1;
	    if (cur == selected_module) break;
      }
      return cur == selected_module && depth <= levels;
}

static void replay_assertion_control_(__vpiAssertion*obj);

void vpip_register_assertion(PLI_INT32 idx, const char*name, const char*file,
			     PLI_INT32 line, vpiHandle scope, PLI_INT32 depth_arg,
			     PLI_INT32 flags, PLI_INT32 assertion_kind,
			     PLI_INT32 inst_kind, const char*inst_name,
			     PLI_INT32 control_type, const char*property_graph,
			     const char*source_graph)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      auto key = std::make_pair(sc, (int)idx);
      if (sc && assertion_by_key.find(key) != assertion_by_key.end())
	    return;
      __vpiAssertion*obj = new __vpiAssertion((int)idx, name, file, (int)line,
					      sc, (int)depth_arg, (int)flags,
					      (int)assertion_kind);
      if (inst_name && inst_name[0])
	    obj->set_instance((int)inst_kind, inst_name);
      obj->set_control_type(control_type);
	/* 37.52/37.54 (#3904): the preserved property expression graph. */
      if (property_graph && property_graph[0])
	    obj->set_property_graph(property_graph);
      /* #3903 / 37.52, 37.54: preserved source cycle-delay graph. */
      if (source_graph && source_graph[0])
	    obj->set_source_graph(source_graph);
      assertion_registry.push_back(obj);
      replay_assertion_control_(obj);
      if (sc) {
	    vpip_attach_to_scope(sc, obj);
	    assertion_by_key[key] = obj;
      }
}

void vpip_register_assertion_range(PLI_INT32 idx, PLI_INT32 start_line,
				   PLI_INT32 start_column,
				   PLI_INT32 end_line, PLI_INT32 end_column,
				   vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc)
	    return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it == assertion_by_key.end())
	    return;
      it->second->set_source_range((int)start_line, (int)start_column,
				   (int)end_line, (int)end_column);
}

void vpip_register_deferred_assertion(unsigned long source_id,
				     unsigned assertion_kind,
				     unsigned file_idx,
				     unsigned line,
				     vpiHandle scope,
				     bool is_final,
				     PLI_INT32 start_line,
				     PLI_INT32 start_column,
				     PLI_INT32 end_line,
				     PLI_INT32 end_column)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      int deferred_type;
      if (!source_id || !sc || !line || file_idx >= file_names.size())
	    return;
      /* assertion_kind is the IEEE assertion-control selector retained by
	 the front end: assert=1, cover=2, assume=4. */
      switch (assertion_kind) {
	    case 1: deferred_type = vpiImmediateAssert; break;
	    case 2: deferred_type = vpiImmediateCover; break;
	    case 4: deferred_type = vpiImmediateAssume; break;
	    default: return;
      }
      std::pair<__vpiScope*,unsigned long>key(sc, source_id);
      if (deferred_assertion_by_key.find(key) != deferred_assertion_by_key.end())
	    return;
      __vpiAssertion*obj = new __vpiAssertion(source_id, sc, deferred_type,
						      file_names[file_idx],
						      line, is_final);
      if (start_line > 0 && start_column > 0
          && end_line > 0 && end_column > 0)
            obj->set_source_range(start_line, start_column,
                                  end_line, end_column);
      assertion_registry.push_back(obj);
      replay_assertion_control_(obj);
      deferred_assertion_by_key[key] = obj;
      vpip_attach_to_scope(sc, obj);
}

void vpip_register_immediate_cover(PLI_INT32 source_id, const char*name,
				   const char*file, PLI_INT32 line,
				   PLI_INT32 start_line, PLI_INT32 start_column,
				   PLI_INT32 end_line, PLI_INT32 end_column,
				   vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!source_id || !sc || !line) return;
      std::pair<__vpiScope*,int>key(sc, (int)source_id);
      if (immediate_cover_by_key.find(key) != immediate_cover_by_key.end())
	    return;
      __vpiAssertion*obj = new __vpiAssertion(name, file, line, sc,
					      vpiImmediateCover, source_id);
      if (start_column > 0 && end_line > 0 && end_column > 0)
	    obj->set_source_range(start_line, start_column, end_line, end_column);
      assertion_registry.push_back(obj);
      replay_assertion_control_(obj);
      immediate_cover_by_key[key] = obj;
      vpip_attach_to_scope(sc, obj);
}

void vpip_report_immediate_cover(PLI_INT32 source_id, PLI_INT32 success,
				 vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      while (sc) {
	    std::map<std::pair<__vpiScope*,int>, __vpiAssertion*>::iterator it =
		  immediate_cover_by_key.find(std::make_pair(sc, (int)source_id));
	    if (it != immediate_cover_by_key.end()) {
		  it->second->report_immediate_cover(success != 0);
		  return;
	    }
	    sc = sc->scope;
      }
}

void vpip_register_immediate_assertion(PLI_INT32 source_id, const char*name,
				      const char*file, PLI_INT32 line,
				      PLI_INT32 assertion_kind,
				      PLI_INT32 start_line, PLI_INT32 start_column,
				      PLI_INT32 end_line, PLI_INT32 end_column,
				      vpiHandle scope)
{
      if (assertion_kind == 2) {
	    vpip_register_immediate_cover(source_id, name, file, line,
					  start_line, start_column,
					  end_line, end_column, scope);
	    return;
      }
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      int immediate_type;
      if (source_id <= 0 || !sc || !line) return;
      switch (assertion_kind) {
	    case 1: immediate_type = vpiImmediateAssert; break;
	    case 4: immediate_type = vpiImmediateAssume; break;
	    default: return;
      }
      std::pair<__vpiScope*,int>key(sc, (int)source_id);
      if (immediate_assertion_by_key.find(key)
	  != immediate_assertion_by_key.end())
	    return;
      __vpiAssertion*obj = new __vpiAssertion(name, file, line, sc,
					      immediate_type, source_id);
      if (start_column > 0 && end_line > 0 && end_column > 0)
	    obj->set_source_range(start_line, start_column, end_line, end_column);
      assertion_registry.push_back(obj);
      replay_assertion_control_(obj);
      immediate_assertion_by_key[key] = obj;
      vpip_attach_to_scope(sc, obj);
}

void vpip_report_immediate_assertion(PLI_INT32 source_id, PLI_INT32 success,
				     vpiHandle scope, vpiHandle fail_expr)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      while (sc) {
	    std::map<std::pair<__vpiScope*,int>, __vpiAssertion*>::iterator it =
		  immediate_assertion_by_key.find(
			std::make_pair(sc, (int)source_id));
	    if (it != immediate_assertion_by_key.end()) {
		  it->second->report_immediate_assertion(success != 0, fail_expr);
		  return;
	    }
	    sc = sc->scope;
      }
}

/* IEEE 1800-2023 20.11 assertion control. Every request is kept as a
   chronological rule, so an assertion that registers after a time-zero
   control call (its registration runs in an initial process) still sees it. */
struct assert_ctl_rule_t {
      bool all;
      std::string selector;
      int levels;
      int ctl;
      int atype;
      int dtype;
};
static std::vector<assert_ctl_rule_t> assert_ctl_rules;
static const size_t assert_ctl_rule_limit = 4096;

static void replay_assertion_control_(__vpiAssertion*obj)
{
      for (size_t i = 0 ; i < assert_ctl_rules.size() ; i += 1) {
	    const assert_ctl_rule_t&r = assert_ctl_rules[i];
	    if (obj->control_selected(r.atype, r.dtype,
				      r.all ? 0 : r.selector.c_str(), r.levels))
		  obj->apply_control(r.ctl, false);
      }
}

PLI_INT32 vpip_assertion_control(PLI_INT32 ctl, PLI_INT32 atype,
				 PLI_INT32 dtype, PLI_INT32 levels,
				 const char*const*selectors, PLI_INT32 nsel)
{
      size_t first = assert_ctl_rules.size();
      if (ctl < 1 || ctl > 13) return 0;
      for (PLI_INT32 i = 0 ; i < (nsel > 0 ? nsel : 1) ; i += 1) {
	    if (assert_ctl_rules.size() >= assert_ctl_rule_limit) {
		  vpi_printf("SVA runtime error: assertion-control history "
			     "exceeded %zu entries; the control request was not "
			     "applied.\n", assert_ctl_rule_limit);
		  break;
	    }
	    assert_ctl_rule_t r;
	    r.all = nsel <= 0;
	    r.selector = r.all ? "" : selectors[i];
	    r.levels = levels;
	    r.ctl = ctl;
	    r.atype = atype;
	    r.dtype = dtype;
	    assert_ctl_rules.push_back(r);

	      /* Deferred assertions first, as before: every enable change,
		 then every flush and its reset callback, in the order of
		 deferred_assertion_by_key that their callbacks always used. */
	    std::vector<__vpiAssertion*> killed;
	    for (auto cur = deferred_assertion_by_key.begin() ;
		 cur != deferred_assertion_by_key.end() ; ++cur) {
		  __vpiAssertion*obj = cur->second;
		  if (obj->control_selected(atype, dtype,
					    r.all ? 0 : r.selector.c_str(),
					    levels)
		      && obj->apply_control(ctl, true))
			killed.push_back(obj);
	    }
	    for (size_t j = 0 ; j < killed.size() ; j += 1)
		  killed[j]->fire(cbAssertionReset);
      }
      for (size_t i = first ; i < assert_ctl_rules.size() ; i += 1) {
	    const assert_ctl_rule_t&r = assert_ctl_rules[i];
	    for (size_t j = 0 ; j < assertion_registry.size() ; j += 1) {
		  __vpiAssertion*obj = assertion_registry[j];
		  if (!obj->is_deferred()
		      && obj->control_selected(atype, dtype,
					       r.all ? 0 : r.selector.c_str(),
					       levels))
			obj->apply_control(ctl, true);
	    }
      }
      return assert_ctl_rules.size() > first;
}

/* IEEE 1800-2017/2023 39.5.2: vpi_control(vpiAssertionLock, assertion) and
   vpi_control(vpiAssertionUnlock, assertion) lock or unlock one assertion
   statement. While locked, every other control except reset/end is ignored. */
PLI_INT32 vpip_assertion_lock_control(PLI_INT32 operation, vpiHandle handle)
{
      __vpiAssertion*obj = dynamic_cast<__vpiAssertion*>(handle);
      if (!obj) {
	    vpi_printf("VPI error: vpi_control(%d) needs an assertion handle.\n",
		       (int)operation);
	    return 0;
      }
      obj->apply_control(operation == vpiAssertionLock ? 1 : 2, true);
      return 1;
}

/* IEEE 1800-2017/2023 39.5.2: vpi_control(vpiAssertionDisablePassAction,
   assertion), vpiAssertionEnablePassAction, vpiAssertionDisableFailAction,
   and vpiAssertionEnableFailAction apply to one exact assertion statement
   and return 1. They change the same per-assertion action bits the system
   forms (639-642) and the HDL tasks (20.12) use, so the synthesized
   checker, immediate-deferred report, or procedural guard sees the new
   value. Concurrent, deferred, immediate and immediate-cover assertion
   statement handles are accepted; scopes and property/sequence instance
   handles are not. */
PLI_INT32 vpip_assertion_action_control(PLI_INT32 operation, vpiHandle handle)
{
      int ctl;
      switch (operation) {
	  case vpiAssertionEnablePassAction:  ctl = 6; break;
	  case vpiAssertionDisablePassAction: ctl = 7; break;
	  case vpiAssertionEnableFailAction:  ctl = 8; break;
	  case vpiAssertionDisableFailAction: ctl = 9; break;
	  default: return 0;
      }
      __vpiAssertion*obj = dynamic_cast<__vpiAssertion*>(handle);
      if (!obj) {
	    vpi_printf("VPI error: vpi_control(%d) needs an assertion "
		       "statement handle.\n", (int)operation);
	    return 0;
      }
      if (obj->is_concurrent())
	    obj->note_vpi_action_control((int)operation);
      obj->apply_control(ctl, true);
      return 1;
}

/* IEEE 1800-2017/2023 39.5.2: vpi_control(vpiAssertionDisableVacuousAction,
   assertion) and vpi_control(vpiAssertionEnableNonvacuousAction,
   assertion) apply to one exact assertion statement and return 1. They change
   the same per-assertion pass bits the system forms (643/644) and the HDL
   tasks (20.12) use, so the synthesized checker, immediate-deferred report,
   or procedural guard sees the new value. Concurrent, deferred, immediate
   and immediate-cover assertion statement handles are accepted. A scope, an
   expect, or a property/sequence instance handle is a VPI error, not a
   silent success. */
PLI_INT32 vpip_assertion_exact_control(PLI_INT32 operation, vpiHandle handle)
{
      int ctl = operation == vpiAssertionDisableVacuousAction ? 11 : 10;
      __vpiAssertion*obj = dynamic_cast<__vpiAssertion*>(handle);
      if (!obj || obj->is_expect_assertion()) {
	    vpi_printf("VPI error: vpi_control(%d) needs an assertion "
		       "statement handle.\n", (int)operation);
	    return 0;
      }
	/* 39.5.1 exempts attempts already in progress; this lowering does not
	   record when an attempt started, so say so once, as the system form
	   does. */
      if (obj->is_concurrent())
	    obj->note_vpi_action_control((int)operation);
      obj->apply_control(ctl, true);
      return 1;
}

PLI_INT32 vpip_assertion_sys_control(PLI_INT32 operation, vpiHandle scope)
{
      int ctl;
      switch (operation) {
	  case vpiAssertionSysLock:   ctl = 1;  break;
	  case vpiAssertionSysUnlock: ctl = 2;  break;
	  case vpiAssertionSysOn:     ctl = 3;  break;
	  case vpiAssertionSysOff:    ctl = 4;  break;
	  case vpiAssertionSysKill:   ctl = 5;  break;
	  case vpiAssertionSysReset:  ctl = 12; break;
	  case vpiAssertionSysEnd:    ctl = 13; break;
	  case vpiAssertionSysEnablePassAction:       ctl = 6;  break;
	  case vpiAssertionSysDisablePassAction:      ctl = 7;  break;
	  case vpiAssertionSysEnableFailAction:       ctl = 8;  break;
	  case vpiAssertionSysDisableFailAction:      ctl = 9;  break;
	  case vpiAssertionSysEnableNonvacuousAction: ctl = 10; break;
	  case vpiAssertionSysDisableVacuousAction:   ctl = 11; break;
	  default: return 0;
      }
      if (scope && !dynamic_cast<__vpiScope*>(scope)) {
	    vpi_printf("VPI error: vpi_control(%d) needs a scope handle or "
		       "NULL.\n", (int)operation);
	    return 0;
      }
      const char*selector = scope ? scope->vpi_get_str(vpiFullName) : 0;
      std::string copy = selector ? selector : "";
      const char*sel = copy.c_str();
      if (ctl >= 6 && ctl <= 11) {
	    for (size_t j = 0 ; j < assertion_registry.size() ; j += 1) {
		  __vpiAssertion*obj = assertion_registry[j];
		  if (obj->is_concurrent()
		      && obj->control_selected(255, 7, selector ? sel : 0, 0))
			obj->note_vpi_action_control(operation);
	    }
      }
      PLI_INT32 rc = vpip_assertion_control(ctl, 255, 7, 0,
					    selector ? &sel : 0,
					    selector ? 1 : 0);
	/* 39.4.1: the matching assertion system callback. */
      static const struct { int op, reason; } sys_reasons[] = {
	    { vpiAssertionSysLock, cbAssertionSysLock },   { vpiAssertionSysUnlock, cbAssertionSysUnlock },
	    { vpiAssertionSysOn, cbAssertionSysOn },     { vpiAssertionSysOff, cbAssertionSysOff },
	    { vpiAssertionSysKill, cbAssertionSysKill },   { vpiAssertionSysReset, cbAssertionSysReset },
	    { vpiAssertionSysEnd, cbAssertionSysEnd },
	    { vpiAssertionSysEnablePassAction, cbAssertionSysEnablePassAction },
	    { vpiAssertionSysEnableFailAction, cbAssertionSysEnableFailAction },
	    { vpiAssertionSysDisablePassAction, cbAssertionSysDisablePassAction },
	    { vpiAssertionSysDisableFailAction, cbAssertionSysDisableFailAction },
	    { vpiAssertionSysEnableNonvacuousAction, cbAssertionSysEnableNonvacuousAction },
	    { vpiAssertionSysDisableVacuousAction, cbAssertionSysDisableVacuousAction },
      };
      for (size_t i = 0 ; i < sizeof sys_reasons / sizeof *sys_reasons ; i += 1)
	    if (sys_reasons[i].op == operation)
		  vpip_fire_assertion_sys_cb(sys_reasons[i].reason);
      return rc;
}

template <class Key> static __vpiAssertion* find_assertion_up_(
      const std::map<std::pair<__vpiScope*,Key>, __vpiAssertion*>&map,
      __vpiScope*sc, Key id, bool walk_up)
{
      for ( ; sc ; sc = walk_up ? sc->scope : 0) {
	    auto it = map.find(std::make_pair(sc, id));
	    if (it != map.end()) return it->second;
      }
      return 0;
}

/* Procedural concurrent assertions by (checker scope, procedural id). */
static std::map<std::pair<__vpiScope*,int>, __vpiAssertion*>
      proc_assertion_by_key;

void vpip_register_proc_assertion(PLI_INT32 idx, PLI_INT32 pid,
				  PLI_INT32 each, vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc || pid <= 0) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it == assertion_by_key.end()) return;
      it->second->set_proc_id((int)pid, each != 0);
      proc_assertion_by_key[std::make_pair(sc, (int)pid)] = it->second;
}

bool vpip_proc_assert_may_queue(PLI_INT32 pid, __vpiScope*scope)
{
      __vpiAssertion*obj = find_assertion_up_(proc_assertion_by_key, scope,
					      (int)pid, true);
      return !obj || obj->control_state(vpipAssertStateEnabled) != 0;
}

void vpip_proc_assert_matured(PLI_INT32 pid, __vpiScope*scope,
			      const std::vector<vvp_vector4_t>&saved)
{
      __vpiAssertion*obj = find_assertion_up_(proc_assertion_by_key, scope,
					      (int)pid, true);
      if (obj) obj->proc_matured(saved);
}

/* $ivl_sva_proc_cap(pid, idx, j, dest): the checker loads saved value j of
   the idx-th instance it took into dest before starting its attempt. */
void vpip_proc_assert_cap(vpiHandle callh)
{
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      if (!argv) return;
      PLI_INT32 n[3] = { 0, 0, 0 };
      for (unsigned k = 0 ; k < 3 ; k += 1) {
	    vpiHandle arg = vpi_scan(argv);
	    if (!arg) return;
	    s_vpi_value v;
	    v.format = vpiIntVal;
	    vpi_get_value(arg, &v);
	    n[k] = v.value.integer;
      }
      vpiHandle dest = vpi_scan(argv);
      if (!dest) return;
      vpi_free_object(argv);
      __vpiScope*scope = dynamic_cast<__vpiScope*>(vpi_handle(vpiScope, callh));
      __vpiAssertion*obj = find_assertion_up_(proc_assertion_by_key, scope,
					      (int)n[0], true);
      const vvp_vector4_t*val = obj ? obj->taken_value(n[1], n[2]) : 0;
      if (!val) return;
      unsigned wid = vpi_get(vpiSize, dest);
      s_vpi_value out;
      out.format = vpiVectorVal;
      vpip_vec4_get_value(*val, wid, false, &out);
      vpi_put_value(dest, &out, 0, vpiNoDelay);
}

PLI_INT32 vpip_assertion_state(vpiHandle scope, PLI_INT32 space,
			       PLI_INT32 id, PLI_INT32 what)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      __vpiAssertion*obj = 0;
      int type_bit = 1;
      if (space == vpipAssertSpaceProcedural) {
	    obj = find_assertion_up_(proc_assertion_by_key, sc, (int)id, true);
	    if (what == vpipAssertStateTakeMatured)
		  return obj ? obj->take_matured() : 0;
	    return obj ? obj->control_state(what) : 1;
      }
      switch (space) {
	  case vpipAssertSpaceConcurrent:
	    obj = find_assertion_up_(assertion_by_key, sva_action_parent_(sc),
				     (int)id, false);
	    break;
	  case vpipAssertSpaceImmediate:
	    obj = find_assertion_up_(immediate_assertion_by_key, sc, (int)id, true);
	    type_bit = 2;
	    break;
	  case vpipAssertSpaceDeferred:
	    obj = find_assertion_up_(deferred_assertion_by_key, sc,
				     (unsigned long)id, true);
	    type_bit = 4 | 8;
	    break;
	  case vpipAssertSpaceImmediateCover:
	    obj = find_assertion_up_(immediate_cover_by_key, sc, (int)id, true);
	    type_bit = 2;
	    break;
	  case vpipAssertSpaceExpect:
	    obj = find_assertion_up_(assertion_by_key, sc, (int)id, false);
	    type_bit = 16;
	    break;
	  default:
	    return -1;
      }
      if (obj) return obj->control_state(what);

	/* Not registered yet: fold the rule history over a probe in the
	   calling scope. */
      __vpiAssertion probe("", "", 0, sc, vpiUndefined);
      probe.make_control_probe(type_bit);
      replay_assertion_control_(&probe);
      return probe.control_state(what);
}

PLI_INT32 vpip_violation_state(vpiHandle scope, int type, int what)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      __vpiAssertion probe("", "", 0, sc, vpiUndefined);
      probe.make_control_probe(type);
      replay_assertion_control_(&probe);
      return probe.control_state(what);
}

/* A matured deferred report runs its pass or fail action only when the
   assertion's action control allows it (20.11). The report itself and its
   callbacks are statistics and stay unconditional. */
bool vpip_deferred_action_enabled(unsigned long source_id, __vpiScope*scope,
				  unsigned result)
{
      __vpiAssertion*obj = find_assertion_up_(deferred_assertion_by_key, scope,
					      source_id, true);
      if (!obj) return true;
      return obj->control_state(result == 2 ? vpipAssertStateFailAction
					    : vpipAssertStatePassAction) != 0;
}

PLI_INT32 vpip_reset_assertion(vpiHandle assertion)
{
      __vpiAssertion*obj = dynamic_cast<__vpiAssertion*>(assertion);
      return obj && obj->reset_assertion();
}

void vpip_deferred_assertion_report(unsigned long source_id,
                                    PLI_INT32 reason, vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      std::map<std::pair<__vpiScope*,unsigned long>, __vpiAssertion*>::iterator it =
	    deferred_assertion_by_key.find(std::make_pair(sc, source_id));
      if (it == deferred_assertion_by_key.end()) return;
      if (reason == cbAssertionFailure
	  && it->second->report_deferred_cover_failure())
	    return;
      it->second->fire((int)reason);
}

/* M12B-cb: fire success/failure callbacks for the (scope, idx) assertion. */
void vpip_assertion_report(PLI_INT32 idx, PLI_INT32 reason, vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (__vpiAssertion*obj = find_assertion_up_(assertion_by_key,
				    sva_action_parent_(sc), (int)idx, false))
	    obj->fire((int)reason);
}

PLI_UINT64 vpip_assertion_cohort(PLI_INT32 idx, vpiHandle scope,
                                PLI_INT32 op, PLI_INT32 reason)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (__vpiAssertion*obj = find_assertion_up_(assertion_by_key,
				    sva_action_parent_(sc), (int)idx, false))
	    return obj->until_cohort(op, reason);
      return 0;
}

void vpip_assertion_clock(PLI_INT32 idx, vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end()) it->second->clock_tick();
}

void vpip_assertion_report_age(PLI_INT32 idx, PLI_INT32 reason,
                               vpiHandle scope, PLI_INT32 age, PLI_INT32 row)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end()) it->second->fire(reason, age, row);
}

static uint64_t nexttime_read_uint_(vpiHandle arg)
{
      s_vpi_value value;
      value.format = vpiVectorVal;
      const bool wide = vpi_get(vpiSize, arg) > 32;
      vpi_get_value(arg, &value);
      uint64_t number = PLI_UINT32(value.value.vector[0].aval);
      if (wide) number |= uint64_t(PLI_UINT32(value.value.vector[1].aval)) << 32;
      return number;
}

static void nexttime_write_uint_(vpiHandle arg, uint64_t number)
{
      s_vpi_vecval words[2] = {{PLI_INT32(number), 0},
			    {PLI_INT32(number >> 32), 0}};
      s_vpi_value value;
      value.format = vpiVectorVal;
      value.value.vector = words;
      vpi_put_value(arg, &value, nullptr, vpiNoDelay);
}

void vpip_assertion_nexttime(vpiHandle callh, PLI_INT32 op)
{
      unsigned nargs;
      switch (op) {
	  case vpipSvaNexttimeTick:     nargs = 6; break;
	  case vpipSvaNexttimeClear:    nargs = 1; break;
	  case vpipSvaNexttimeFinish:   nargs = 3; break;
	  case vpipSvaNexttimeDispatch: nargs = 3; break;
	  default: return;
      }
      vpiHandle argv = vpi_iterate(vpiArgument, callh);
      if (!argv) return;
      vpiHandle args[6];
      for (unsigned k = 0 ; k < nargs ; ++k) {
	    args[k] = vpi_scan(argv);
	    if (!args[k]) return;
      }
      vpi_free_object(argv);
      __vpiScope*scope = dynamic_cast<__vpiScope*>(vpi_handle(vpiScope, callh));
      auto it = assertion_by_key.find({scope, int(nexttime_read_uint_(args[0]))});
      if (it == assertion_by_key.end()) return;
      __vpiAssertion*obj = it->second;

      switch (op) {
	  case vpipSvaNexttimeTick: {
	    s_vpi_value sample;
	    sample.format = vpiScalarVal;
	    vpi_get_value(args[1], &sample);
	    bool ready = obj->nexttime_tick(sample.value.scalar,
			nexttime_read_uint_(args[2]), nexttime_read_uint_(args[3]),
			nexttime_read_uint_(args[4]));
	    nexttime_write_uint_(args[5], ready);
	    break;
	  }
	  case vpipSvaNexttimeClear:
	    obj->nexttime_clear();
	    break;
	  case vpipSvaNexttimeFinish:
	    obj->nexttime_finish(nexttime_read_uint_(args[1]),
				 nexttime_read_uint_(args[2]));
	    break;
	  case vpipSvaNexttimeDispatch: {
	    uint64_t passes = 0, failures = 0;
	    obj->nexttime_dispatch(passes, failures);
	    nexttime_write_uint_(args[1], passes);
	    nexttime_write_uint_(args[2], failures);
	    break;
	  }
      }
}

void vpip_assertion_report_at(PLI_INT32 idx, PLI_INT32 reason,
			      vpiHandle scope, const s_vpi_time*source)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (__vpiAssertion*obj = find_assertion_up_(assertion_by_key,
				    sva_action_parent_(sc), (int)idx, false))
	    obj->fire_source_at((int)reason, source);
}

void vpip_assertion_step_row(PLI_INT32 idx, vpiHandle scope, PLI_INT32 row,
			     PLI_INT32 reason, PLI_INT32 from, PLI_INT32 to,
			     PLI_INT32 n, const char*const*files,
			     const PLI_INT32*lines, const char*const*texts)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end())
	    it->second->step_row(row, reason, from, to, n, files, lines, texts);
}

void vpip_assertion_step(PLI_INT32 idx, vpiHandle scope, PLI_INT32 row,
			 PLI_INT32 age, PLI_INT32 serial)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end()) it->second->step(row, age, serial);
}

void vpip_assertion_step_row_expr(PLI_INT32 idx, vpiHandle scope,
				  PLI_INT32 row, PLI_INT32 index,
				  vpiHandle expr)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end())
	    it->second->step_row_expr(row, index, expr);
}

void vpip_assertion_nfa(PLI_INT32 idx, vpiHandle scope, PLI_INT32 nstates,
			PLI_INT32 start, PLI_INT32 accept, PLI_INT32 nguards,
			const char*const*files, const PLI_INT32*lines,
			const char*const*texts, PLI_INT32 nwords,
			const PLI_INT32*words)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end())
	    it->second->nfa(nstates, start, accept, nguards, files, lines, texts,
			    nwords, words);
}

void vpip_assertion_nfa_guard(PLI_INT32 idx, vpiHandle scope,
			      PLI_INT32 guard, vpiHandle expr)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end())
	    it->second->nfa_guard(guard, expr);
}

void vpip_assertion_nfa_step(PLI_INT32 idx, vpiHandle scope, PLI_INT32 serial,
			     const char*pre, const char*nx, const char*guards,
			     PLI_INT32 ob)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      if (it != assertion_by_key.end())
	    it->second->nfa_step(serial, pre, nx, guards, ob);
}

void vpip_assertion_nfa_failure(PLI_INT32 idx, vpiHandle scope, PLI_INT32 record,
			       const char*pre, const char*guards,
			       const s_vpi_time*start)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (__vpiAssertion*obj = find_assertion_up_(assertion_by_key,
				    sva_action_parent_(sc), (int)idx, false))
	    obj->nfa_failure(record, pre, guards, start);
}

PLI_INT32 vpip_assertion_serial(PLI_INT32 idx, vpiHandle scope)
{
      __vpiScope*sc = dynamic_cast<__vpiScope*>(scope);
      if (!sc) return 0;
      auto it = assertion_by_key.find(std::make_pair(sc, (int)idx));
      return it != assertion_by_key.end() ? it->second->serial() : 0;
}

PLI_INT32 vpip_assertion_enable_control(vpiHandle assertion, bool enable)
{
      __vpiAssertion*obj = dynamic_cast<__vpiAssertion*>(assertion);
      if (!obj || !obj->is_concurrent()) {
	    vpi_printf("ERROR: vpi_control requires a concurrent assertion handle.\n");
	    return 0;
      }
      obj->apply_control(enable ? 3 : 4, true);
      return 1;
}

PLI_INT32 vpip_assertion_step_control(vpiHandle assertion,
				      const s_vpi_time*start, bool enable,
				      PLI_INT32 mode)
{
      __vpiAssertion*obj = dynamic_cast<__vpiAssertion*>(assertion);
      if (!obj || !start || mode != vpiAssertionClockSteps) {
	    vpi_printf("ERROR: vpi_control(%s) needs a concurrent assertion "
		       "handle, an attempt start time and "
		       "vpiAssertionClockSteps.\n",
		       enable ? "vpiAssertionEnableStep"
			      : "vpiAssertionDisableStep");
	    return 0;
      }
      vvp_time64_t t;
      if (start->type == vpiSimTime) {
	    t = vpip_timestruct_to_time(start);
      } else {
	    vpi_printf("ERROR: vpi_control(%s) takes a vpiSimTime attempt "
		       "start time.\n",
		       enable ? "vpiAssertionEnableStep"
			      : "vpiAssertionDisableStep");
	    return 0;
      }
      return obj->step_control(t, enable);
}

PLI_INT32 vpip_assertion_cb_active(void)
{
      return assertion_cb_total > 0 ? 1 : 0;
}

/* M12B-rest: fire a reason on every registered assertion. Used by the
   global assertion-control tasks: $assertoff -> cbAssertionDisable,
   $asserton -> cbAssertionEnable, $assertkill -> cbAssertionReset
   (IEEE 1800-2017 40.5.2). */
void vpip_assertion_report_all(PLI_INT32 reason)
{
      for (size_t i = 0 ; i < assertion_registry.size() ; i += 1)
	    assertion_registry[i]->fire((int)reason);
}

vpiHandle vpi_register_assertion_cb(vpiHandle assertion, PLI_INT32 reason,
				    vpi_assertion_cb_func cb_rtn,
				    PLI_BYTE8*user_data)
{
      if (!assertion || !cb_rtn) return 0;
      vpiHandle report = 0;
      __vpiAssertion*a = dynamic_cast<__vpiAssertion*>(assertion);
      if (__vpiAssertionInst*inst = dynamic_cast<__vpiAssertionInst*>(assertion)) {
	      /* 39.4.2: only these three reasons on a property or sequence
		 instance. */
	    if (reason != cbAssertionStart && reason != cbAssertionSuccess
		&& reason != cbAssertionFailure)
		  return 0;
	    a = inst->owner();
	    report = inst;
      }
      if (!a) return 0;
      vpiHandle callback = a->add_cb((int)reason, cb_rtn, (char*)user_data,
				     report);
      assertion_cb_total += 1;
      return callback;
}

/* M12B: root iterator over all registered assertions
   (vpi_iterate(vpiAssertion, 0)). Scope-scoped iteration is served
   directly from the scope's intern list by module_iter. */
/* 39.4.2: every top-level property (vpiPropertyInst) or sequence
   (vpiSequenceInst) instance of an assertion in the design. */
vpiHandle vpip_make_assertion_inst_iterator(int type)
{
      std::vector<vpiHandle> found;
      for (size_t idx = 0 ; idx < assertion_registry.size() ; idx += 1) {
	    __vpiAssertionInst*inst = assertion_registry[idx]->instance();
	    if (inst && inst->get_type_code() == type) found.push_back(inst);
      }
      if (found.empty()) return 0;
      vpiHandle*args = (vpiHandle*)malloc(found.size() * sizeof(vpiHandle));
      for (size_t idx = 0 ; idx < found.size() ; idx += 1)
	    args[idx] = found[idx];
      return vpip_make_iterator(found.size(), args, true);
}

vpiHandle vpip_make_assertion_iterator(void)
{
      if (assertion_registry.empty())
	    return 0;
      vpiHandle*args =
	    (vpiHandle*)malloc(assertion_registry.size() * sizeof(vpiHandle));
      for (size_t idx = 0 ; idx < assertion_registry.size() ; idx += 1)
	    args[idx] = assertion_registry[idx];
      return vpip_make_iterator(assertion_registry.size(), args, true);
}

/* M12: attach a modport declaration to the current (interface)
   scope. M12-6: subsequent compile_modport_port calls append the
   directive's (port, direction) pairs to the modport just declared. */
static __vpiModport*last_modport_decl_ = 0;

void compile_modport_decl(char*name)
{
      assert(current_scope);
      const char*use_name = vpip_name_string(name);
      __vpiModport*obj = new __vpiModport(current_scope, use_name);
      vpip_attach_to_current_scope(obj);
      last_modport_decl_ = obj;
      delete[] name;
}

void compile_modport_port(char*name, uint64_t dir)
{
      assert(last_modport_decl_);
      last_modport_decl_->add_port(std::string(name), (int)dir);
      delete[] name;
}

void vpip_attach_to_scope(__vpiScope*scope, vpiHandle obj)
{
      assert(scope);
      scope->intern.push_back(obj);
}

void compile_stmt_node(uint64_t id, uint64_t parent, uint64_t type, char*name, int blocking)
{
      __vpiScope*scope = vpip_peek_current_scope();
      assert(id != 0 && type <= INT_MAX);
      assert(scope);
      __vpiStmtNode*obj = new __vpiStmtNode(static_cast<int>(type), name,
						       scope, blocking);
      assert(scope->statement_node_by_id.find(id)
	     == scope->statement_node_by_id.end());
      if (parent == UINT64_MAX) {
	    /* Hidden task/function entry block: it has an execution handle, but
	       the established vpiStmt relation exposes its only child as root. */
	  } else if (parent == 0) {
	    if ((scope->get_type_code() == vpiTask
		 || scope->get_type_code() == vpiFunction)
		&& scope->statement_root == 0)
		  scope->statement_root = obj;
      } else {
	    std::map<uint64_t, vpiHandle>::iterator par =
		  scope->statement_node_by_id.find(parent);
	    assert(par != scope->statement_node_by_id.end());
	    if (!static_cast<__vpiStmtNode*>(par->second)->add_child(obj)) {
		  yyerror("unexpected child after .stmt_expect metadata");
		  compile_errors += 1;
	    }
      }
      scope->statement_node_by_id[id] = obj;
      scope->statement_nodes.push_back(obj);
      delete[] name;
}

static __vpiStmtNode* find_stmt_node_(uint64_t id)
{
      __vpiScope*scope = vpip_peek_current_scope();
      while (scope) {
	    std::map<uint64_t, vpiHandle>::iterator found =
		  scope->statement_node_by_id.find(id);
	    if (found != scope->statement_node_by_id.end())
		  return dynamic_cast<__vpiStmtNode*>(found->second);
	    scope = scope->scope;
      }
      return nullptr;
}

void compile_stmt_expect(uint64_t id, uint64_t pass_id, uint64_t fail_id,
			 uint64_t line, char*file)
{
      std::unique_ptr<char[]> source_file(file);
      __vpiStmtNode*node = find_stmt_node_(id);
      __vpiStmtNode*pass = pass_id ? find_stmt_node_(pass_id) : nullptr;
      __vpiStmtNode*fail = fail_id ? find_stmt_node_(fail_id) : nullptr;
      if (node && node->scope_ == vpip_peek_current_scope()
	  && (!pass_id || pass) && (!fail_id || fail) && line <= INT_MAX
	  && node->attach_expect(pass, fail, static_cast<unsigned>(line), file))
	    return;

      yyerror("invalid .stmt_expect metadata");
      compile_errors += 1;
}

void compile_stmt_expect_spec(uint64_t id, char*clock_label,
			      char*expr_label)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (!node || node->scope_ != vpip_peek_current_scope()
	  || !clock_label || !expr_label) {
	    delete[] clock_label;
	    delete[] expr_label;
	    yyerror("invalid .stmt_expect_spec metadata");
	    compile_errors += 1;
	    return;
      }
      __vpiPropertySpec*spec = new __vpiPropertySpec(node->scope_);
      if (!node->attach_expect_spec(spec)) {
	    delete spec;
	    delete[] clock_label;
	    delete[] expr_label;
	    yyerror("invalid .stmt_expect_spec metadata");
	    compile_errors += 1;
	    return;
      }
      node->scope_->property_specs.push_back(spec);
      compile_vpi_lookup(&spec->clock_, clock_label);
      compile_vpi_lookup(&spec->expr_, expr_label);
}

void compile_vpi_stmt_body(uint64_t owner, uint64_t body)
{
      __vpiStmtNode*node = find_stmt_node_(owner);
      __vpiStmtNode*child = find_stmt_node_(body);
      if (node && child && node->attach_body(child)) return;
      yyerror("invalid .stmt_body metadata");
      compile_errors += 1;
}

bool __vpiScope::attach_loop_body(__vpiStmtNode*body)
{
      if (!body || (get_type_code() != vpiFor
				 && get_type_code() != vpiForeachStmt))
	    return false;
      if (loop_body)
	    return true; /* ignore duplicate attach */
      loop_body = body;
      return true;
}

class scope_loop_body_link : public resolv_list_s {
    public:
      scope_loop_body_link(char*label, __vpiStmtNode*body)
      : resolv_list_s(label), body_(body) { }
      bool resolve(bool last) override
      {
	    vpiHandle target = vvp_lookup_handle(label());
	    if (!target && !last)
		  return false;
	    auto*scope = dynamic_cast<__vpiScope*>(target);
	    if (!scope || !scope->attach_loop_body(body_)) {
		  fprintf(stderr, "vvp: invalid .vpi_stmt_for_scope '%s'\n",
			  label());
		  compile_errors += 1;
	    }
	    return true;
      }
    private:
      __vpiStmtNode*body_;
};

void compile_vpi_stmt_for_scope(char*scope_label, uint64_t body_id)
{
      __vpiStmtNode*body = find_stmt_node_(body_id);
      if (!body) {
	    free(scope_label);
	    yyerror("invalid .vpi_stmt_for_scope metadata");
	    compile_errors += 1;
	    return;
      }
      resolv_submit(new scope_loop_body_link(scope_label, body));
}

void compile_vpi_3041_condition(uint64_t id, char*symbol, vpiHandle expr)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (node && node->attach_condition(symbol, expr)) return;
      free(symbol);
      yyerror("invalid .vpi_3041_condition metadata");
      compile_errors += 1;
}

void compile_vpi_3042_operand(uint64_t id, uint64_t code, char*symbol,
			      vpiHandle expr)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (node && node->attach_operand(code, symbol, expr)) return;
      free(symbol);
      yyerror("invalid .vpi_3042_operand metadata");
      compile_errors += 1;
}

void compile_vpi_3047_repeat(uint64_t id, char*symbol, vpiHandle expr)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (node && node->attach_repeat(symbol, expr)) return;
      free(symbol);
      yyerror("invalid .vpi_3047_repeat metadata");
      compile_errors += 1;
}

/* Source objects owned by the assignment node. This event control has no
   statement body and has no connection to the scheduler's event handle. */
class __vpiNBAControl : public __vpiHandle {
    public:
      __vpiNBAControl(int type, vpiHandle parent, __vpiScope*scope,
		      uint64_t file, int line)
      : type_(type), parent_(parent), scope_(scope), file_(file), line_(line) { }

      int get_type_code() const override { return type_; }
      int vpi_get(int code) override
      { return code == vpiLineNo ? line_ : vpiUndefined; }
      char* vpi_get_str(int code) override
      {
	    return code == vpiFile && valid_file()
		  ? simple_set_rbuf_str(file_names[file_]) : nullptr;
      }
      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiParent) return parent_;
	    if (code == vpiScope) return scope_;
	    return nullptr;
      }
      bool valid_file() const { return file_ < file_names.size(); }

    private:
      int type_;
      vpiHandle parent_;
      __vpiScope*scope_;
      uint64_t file_;
      int line_;
};

class __vpiNBARepeatControl : public __vpiNBAControl {
    public:
      __vpiNBARepeatControl(vpiHandle parent, __vpiScope*scope,
			    uint64_t repeat_file, int repeat_line,
			    uint64_t event_file, int event_line)
      : __vpiNBAControl(vpiRepeatControl, parent, scope,
			repeat_file, repeat_line),
	event_(vpiEventControl, this, scope, event_file, event_line) { }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiExpr) return count;
	    if (code == vpiEventControl) return &event_;
	    return __vpiNBAControl::vpi_handle(code);
      }
      bool valid_files() const { return valid_file() && event_.valid_file(); }

      void own_count(vpiHandle expr)
      {
	    count = expr;
	    owned_count_.reset(expr);
      }

      vpiHandle count = nullptr;

    private:
      __vpiNBAControl event_;
      std::unique_ptr<__vpiHandle> owned_count_;
};

static bool valid_nba_repeat_count_(vpiHandle expr)
{
      if (!expr || dynamic_cast<__vpiNullConst*>(expr)
	  || dynamic_cast<__vpiNullOp*>(expr))
	    return false;
      vpip_vthr_stack_kind_t kind;
      unsigned depth;
      if (vpip_get_vthr_stack_ref(expr, &kind, &depth)) return false;
      if (dynamic_cast<__vpiSignal*>(expr)) return true;
      switch (expr->get_type_code()) {
	  case vpiConstant:
	  case vpiParameter:
	  case vpiOperation:
	  case vpiRealVar:
	  case vpiMemoryWord:
	  case vpiBitSelect:
	  case vpiPartSelect:
	  case vpiIndexedPartSelect:
	    return true;
	  default:
	    return false;
      }
}

/* File indices are available after the footer. Count handles use the usual
   VPI argument lookup, whose unresolved-symbol fallback is invalid here. */
class nba_repeat_resolve : public resolv_list_s {
    public:
      nba_repeat_resolve(__vpiNBARepeatControl*control, bool has_count,
			 char*array, uint64_t word)
      : resolv_list_s(array ? array : strdup(".vpi_nba_repeat")),
	control_(control), has_count_(has_count), array_word_(array != nullptr),
	word_(word) { }

      bool resolve(bool last) override
      {
	    if (control_->valid_files()) {
		  if (array_word_ && !control_->count) {
			vvp_array_t array = array_find(label());
			if (array && word_ < array->get_size())
			      control_->own_count(vpip_make_vthr_A(strdup(label()), word_));
		  }
		  if (!has_count_ || valid_nba_repeat_count_(control_->count))
			return true;
	    }
	    if (!last) return false;
	    fprintf(stderr, "vvp: invalid .vpi_nba_repeat source location or count reference\n");
	    compile_errors += 1;
	    return true;
      }

    private:
      __vpiNBARepeatControl*control_;
      bool has_count_;
      bool array_word_;
      uint64_t word_;
};

void compile_vpi_nba_repeat(uint64_t id, uint64_t repeat_file, uint64_t repeat_line,
			    uint64_t event_file, uint64_t event_line,
			    char*symbol, vpiHandle expr, bool array_word, uint64_t word)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (node && repeat_line && repeat_line <= INT_MAX && event_line && event_line <= INT_MAX) {
	    std::unique_ptr<__vpiNBARepeatControl> control(new __vpiNBARepeatControl(
		  node, vpip_peek_current_scope(), repeat_file, repeat_line,
		  event_file, event_line));
	    if (node->attach_repeat_control(control.get())) {
		  auto*obj = control.release();
		  obj->own_count(expr);
		  bool has_count = symbol || expr;
		  if (symbol && !array_word) compile_vpi_lookup(&obj->count, symbol);
		  resolv_submit(new nba_repeat_resolve(obj, has_count,
							array_word ? symbol : nullptr, word));
		  return;
	    }
      }
      delete expr;
      free(symbol);
      yyerror("invalid .vpi_nba_repeat metadata");
      compile_errors += 1;
}

void compile_stmt_at(uint64_t id)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (!node) {
	    yyerror("invalid .stmt_at metadata");
	    compile_errors += 1;
	    return;
      }

      vvp_code_t code = codespace_next();
      for (size_t idx = 0; idx < node->code_addresses_.size(); idx += 1)
	    if (node->code_addresses_[idx] == code) return;
      node->code_addresses_.push_back(code);
      vpip_note_statement_code(code, node);
}

void compile_stmt_call(uint64_t id)
{
      __vpiStmtNode*node = find_stmt_node_(id);
      if (!node) {
	    yyerror("invalid .stmt_call metadata");
	    compile_errors += 1;
	    return;
      }

      vvp_code_t code = codespace_next();
      vpip_note_call_site_code(code, node);
}

namespace {

struct stmt_coverage_owner {
      bool enabled;
      bool collecting;
      uint64_t maximum = 0;
      uint64_t hits = 0;
      /* Generate iterations share lexical ordinals, but have distinct
	 elaborated scopes. Each declared point has a stable hit bit. */
      std::map<__vpiScope*, std::map<unsigned, bool>> points;

      explicit stmt_coverage_owner(bool enable)
      : enabled(enable), collecting(enable) {}
};

struct stmt_coverage_entry {
      stmt_coverage_owner* owner;
      bool* hit;
};

std::map<__vpiScope*, stmt_coverage_owner> stmt_coverage_owners;
std::unordered_map<vvp_code_t, stmt_coverage_entry> stmt_coverage_entries;

stmt_coverage_owner* find_stmt_coverage_owner(__vpiScope*scope)
{
      while (scope && scope->get_type_code() != vpiModule) {
	    int type = scope->get_type_code();
	    if (type != vpiGenScope && type != vpiNamedBegin
		&& type != vpiFor && type != vpiForeachStmt
		&& type != vpiTask && type != vpiFunction)
		  return nullptr;
	    scope = scope->scope;
      }
      auto found = stmt_coverage_owners.find(scope);
      return found == stmt_coverage_owners.end() ? nullptr : &found->second;
}

} // namespace

bool vpip_stmt_coverage_active = false;

void compile_stmt_cov_owner(uint64_t enabled)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || scope->get_type_code() != vpiModule || enabled > 1
	  || !stmt_coverage_owners.emplace(scope, stmt_coverage_owner(enabled != 0)).second) {
	    yyerror("invalid .stmt_cov_owner metadata");
	    compile_errors += 1;
      }
}

void compile_stmt_cov_point(uint64_t ordinal)
{
      __vpiScope*scope = vpip_peek_current_scope();
      stmt_coverage_owner*owner = find_stmt_coverage_owner(scope);
      if (!owner || !owner->enabled || ordinal == 0 || ordinal > UINT_MAX
	  || (scope->get_type_code() != vpiModule
	      && scope->get_type_code() != vpiGenScope
	      && scope->get_type_code() != vpiTask
	      && scope->get_type_code() != vpiFunction)) {
	    yyerror("invalid .stmt_cov_point metadata");
	    compile_errors += 1;
	    return;
      }
      if (owner->points[scope].emplace(static_cast<unsigned>(ordinal), false).second)
	    ++owner->maximum;
}

void compile_stmt_cov_at(uint64_t ordinal)
{
      __vpiScope*scope = vpip_peek_current_scope();
      stmt_coverage_owner*owner = find_stmt_coverage_owner(scope);
      if (owner && owner->enabled && ordinal != 0 && ordinal <= UINT_MAX) {
	    for (__vpiScope*cur = scope; cur; cur = cur->scope) {
		  auto declaration = owner->points.find(cur);
		  if (declaration != owner->points.end()) {
			auto point = declaration->second.find(static_cast<unsigned>(ordinal));
			if (point != declaration->second.end()) {
			      /* Give each entry its own address, including empty
				 blocks and other points with no emitted opcode. */
			      vvp_code_t code = codespace_allocate();
			      code->opcode = of_NOOP;
			      stmt_coverage_entries.emplace(code,
				    stmt_coverage_entry{owner, &point->second});
			      vpip_stmt_coverage_active = true;
			      return;
			}
		  }
		  if (cur->get_type_code() == vpiModule) break;
	    }
      }
      yyerror("invalid .stmt_cov_at reference");
      compile_errors += 1;
}

void vpip_record_stmt_coverage(vvp_code_t code)
{
      auto entry = stmt_coverage_entries.find(code);
      if (entry == stmt_coverage_entries.end()) return;
      const auto& point = entry->second;
      if (point.owner->collecting && !*point.hit) {
	    *point.hit = true;
	    ++point.owner->hits;
      }
}

int vpip_stmt_coverage(int op, int hierarchy, vpiHandle instance,
		       const char*definition)
{
      enum { SV_COV_START, SV_COV_STOP, SV_COV_RESET, SV_COV_CHECK };
      enum { SV_COV_OVERFLOW = -2, SV_COV_ERROR = -1, SV_COV_NOCOV = 0,
	     SV_COV_OK = 1, SV_COV_PARTIAL = 2 };
      std::set<__vpiScope*> selected;
      bool all_roots = !instance && definition && strcmp(definition, "$root") == 0;
      if (instance && instance->get_type_code() == vpiModule) {
	    auto*scope = static_cast<__vpiScope*>(instance);
	    if (hierarchy)
		  collect_design_module_subtree(scope, true, selected);
	    else
		  selected.insert(scope);
      } else if (definition && *definition) {
	    if (all_roots) {
		  for (vpiHandle root : vpip_root_table) {
			auto*scope = dynamic_cast<__vpiScope*>(root);
			if (!scope) continue;
			if (hierarchy)
			      collect_design_module_subtree(scope, true, selected);
			else if (scope->get_type_code() == vpiModule)
			      selected.insert(scope);
		  }
	    } else {
		  vector<__vpiScope*> matched;
		  if (!resolve_coverage_definition(definition, matched))
			return SV_COV_ERROR;
		  for (auto*module : matched) {
			if (hierarchy)
			      collect_design_module_subtree(module, true, selected);
			else
			      selected.insert(module);
		  }
	    }
      }
      if (selected.empty() && !all_roots) return SV_COV_ERROR;

      size_t enabled = 0;
      uint64_t count = 0;
      for (__vpiScope*scope : selected) {
	    auto found = stmt_coverage_owners.find(scope);
	    if (found == stmt_coverage_owners.end() || !found->second.enabled)
		  continue;
	    auto& owner = found->second;
	    ++enabled;
	    switch (op) {
		case SV_COV_START: owner.collecting = true; break;
		case SV_COV_STOP: owner.collecting = false; break;
		case SV_COV_RESET:
		  if (owner.hits) {
			for (auto& scoped_points : owner.points)
			      for (auto& point : scoped_points.second)
				    point.second = false;
			owner.hits = 0;
		  }
		  break;
		case SV_COV_CHECK: break;
		case VPIP_STMT_COV_GET: count += owner.hits; break;
		case VPIP_STMT_COV_GET_MAX: count += owner.maximum; break;
		default: return SV_COV_ERROR;
	    }
	    if (count > INT_MAX) return SV_COV_OVERFLOW;
      }

      switch (op) {
	  case SV_COV_START:
	  case SV_COV_CHECK:
	    if (enabled == 0) return SV_COV_NOCOV;
	    return enabled == selected.size() ? SV_COV_OK : SV_COV_PARTIAL;
	  case SV_COV_STOP:
	  case SV_COV_RESET:
	    return SV_COV_OK;
	  case VPIP_STMT_COV_GET:
	  case VPIP_STMT_COV_GET_MAX:
	    return enabled ? static_cast<int>(count) : VPIP_STMT_COV_UNAVAILABLE;
	  default:
	    return SV_COV_ERROR;
      }
}

static bool coverage_statement_rows(stmt_rows&rows)
{
      for (auto&entry : stmt_coverage_owners) {
	    __vpiScope*owner_scope = entry.first;
	    auto&owner = entry.second;
	    if (!owner.enabled) continue;
	    const char*raw = owner_scope ? owner_scope->vpi_get_str(vpiFullName) : nullptr;
	    string instance = raw ? raw : "";
	    raw = owner_scope ? owner_scope->coverage_definition_key() : nullptr;
	    string definition = raw ? raw : "";
	    for (auto&scoped : owner.points) {
		  __vpiScope*decl_scope = scoped.first;
		  raw = decl_scope ? decl_scope->vpi_get_str(vpiFullName) : nullptr;
		  string scope = raw ? raw : "";
		  for (auto&point : scoped.second) {
			string key = coverage_identity_field_(instance)
			           + coverage_identity_field_(definition)
			           + coverage_identity_field_(scope)
			           + "|ordinal=" + to_string(point.first);
			stmt_snapshot_row row = {&point.second, &owner.hits};
			if (!rows.emplace(key, row).second) return false;
		  }
	    }
      }
      return true;
}

static bool coverage_snapshot_read_statement(FILE*input, coverage_hash&checksum,
					     const stmt_rows&rows,
					     vector<stmt_snapshot_row>&hits)
{
      for (const auto&row : rows) {
	    if (!coverage_snapshot_match(input, row.first)) return false;
	    char bit[2];
	    if (fread(bit, 1, sizeof bit, input) != sizeof bit
		|| (bit[0] != '0' && bit[0] != '1') || bit[1] != '\n')
		  return false;
	    checksum.add(row.first.data(), row.first.size());
	    checksum.add(bit, sizeof bit);
	    if (bit[0] == '1') hits.push_back(row.second);
      }
      return true;
}

static void coverage_statement_merge(const stmt_snapshot_row&row)
{
      if (!*row.hit) {
	    *row.hit = true;
	    ++*row.hits;
      }
}

/*
 * When the compiler encounters a scope declaration, this function
 * creates and initializes a __vpiScope object with the requested name
 * and within the addressed parent. The label is used as a key in the
 * symbol table and the name is used to construct the actual object.
 */
void
compile_scope_decl(char*label, char*type, char*name, char*tname,
                   char*parent, long file_idx, long lineno,
                   long def_file_idx, long def_lineno, long is_cell)
{
      int join_type = vpiUndefined;
      int access_type = vpiUndefined;
      int dpi_pure = 0;
      int dpi_context = 0;
      int dpi_cstr = vpiUndefined;
      std::string dpi_c_identifier;
      char*dpi = strstr(type, ".dpi");
      if (dpi && strlen(dpi) >= 8 && dpi[7] == '_'
	  && (dpi[4] == '0' || dpi[4] == '1')
	  && (dpi[5] == '0' || dpi[5] == '1')
	  && (dpi[6] == '1' || dpi[6] == '2')) {
	    bool valid_identifier = true;
	    const char*cur = dpi + 8;
	    while (*cur) {
	          unsigned char hi, lo;
	          char upper = *cur++;
	          if (upper >= '0' && upper <= '9') hi = upper - '0';
	          else if (upper >= 'a' && upper <= 'f') hi = upper - 'a' + 10;
	          else { valid_identifier = false; break; }
	          if (!*cur) { valid_identifier = false; break; }
	          char lower = *cur++;
	          if (lower >= '0' && lower <= '9') lo = lower - '0';
	          else if (lower >= 'a' && lower <= 'f') lo = lower - 'a' + 10;
	          else { valid_identifier = false; break; }
	          dpi_c_identifier.push_back((hi << 4) | lo);
	    }
	    if (valid_identifier) {
	          dpi_pure = dpi[4] - '0';
	          dpi_context = dpi[5] - '0';
	          dpi_cstr = dpi[6] - '0';
	          *dpi = 0;
	    } else {
	          dpi_c_identifier.clear();
	    }
      }
      char*join = strstr(type, ".join");
      if (join && join[5] >= '0' && join[5] <= '2') {
	    join_type = join[5] - '0';
	    memmove(join, join + 6, strlen(join + 6) + 1);
      }
      char*access = strstr(type, ".acc");
      if (access && access[4] >= '1' && access[4] <= '4') {
	    access_type = access[4] - '0';
	    memmove(access, access + 5, strlen(access + 5) + 1);
      }
      const bool randsequence_production =
	    strcmp(type, "autotask.randseq") == 0
	    || strcmp(type, "autofunction.void.randseq") == 0;
      if (randsequence_production)
	    *strrchr(type, '.') = 0;
      count_vpi_scopes += 1;
      char vec_type;
      char sign_flag;
      unsigned wid;

        /* A mixed-lifetime static function uses the ordinary static VPI
           function class, with a separate context-owner bit. Canonicalize
           its type spelling before the existing return-type decoder. */
      bool mixed_lifetime_function = false;
      if (strncmp(type, "function.ctx.", 13) == 0) {
	    memmove(type + 8, type + 12, strlen(type + 12) + 1);
	    mixed_lifetime_function = true;
      }

      __vpiScope*scope;
      if (strcmp(type,"module") == 0) {
	    scope = new vpiScopeModule(name, tname);
      } else if ( sscanf(type, "function.vec%c.%c%u", &vec_type, &sign_flag, &wid) == 3 ) {
	    int type_code;
	    if (sign_flag=='s') {
		  type_code = vpiSizedSignedFunc;
	    } else if (sign_flag=='u') {
		  type_code = vpiSizedFunc;
	    } else if (sign_flag=='i') {
		  type_code = vpiIntFunc;
	    } else {
		  assert(0);
		  type_code = vpiSizedFunc;
	    }
	    vvp_bit4_t init_val = vec_type == '4' ? BIT4_X : BIT4_0;
	    scope = new vpiScopeFunction(name, tname, false, type_code, wid, init_val);

      } else if ( sscanf(type, "autofunction.vec%c.%c%u", &vec_type, &sign_flag, &wid) == 3 ) {
	    int type_code;
	    switch (sign_flag) {
		case 's':
		  type_code = vpiSizedSignedFunc;
		  break;
		case 'u':
		  type_code = vpiSizedFunc;
		  break;
		default:
		  assert(0);
		  type_code = vpiSizedFunc;
		  break;
	    }
	    vvp_bit4_t init_val = vec_type == '4' ? BIT4_X : BIT4_0;
	    scope = new vpiScopeFunction(name, tname, true, type_code, wid, init_val);

      } else if (strcmp(type,"function.obj") == 0) {
	    scope = new vpiScopeFunction(name, tname, false, vpiSizedFunc, 0, BIT4_0);
      } else if (strcmp(type,"autofunction.obj") == 0) {
	    scope = new vpiScopeFunction(name, tname, true, vpiSizedFunc, 0, BIT4_0);
      } else if (strcmp(type,"function.real") == 0) {
	    scope = new vpiScopeFunction(name, tname, false, vpiRealFunc, 0, BIT4_0);
      } else if (strcmp(type,"autofunction.real") == 0) {
	    scope = new vpiScopeFunction(name, tname, true, vpiRealFunc, 0, BIT4_0);
      } else if (strcmp(type,"function.str") == 0) {
	    scope = new vpiScopeFunction(name, tname, false, vpiOtherFunc, 0, BIT4_0);
      } else if (strcmp(type,"autofunction.str") == 0) {
	    scope = new vpiScopeFunction(name, tname, true, vpiOtherFunc, 0, BIT4_0);
      } else if (strcmp(type,"function.void") == 0) {
	    scope = new vpiScopeFunction(name, tname, false, vpiOtherFunc, 0, BIT4_0);
      } else if (strcmp(type,"autofunction.void") == 0) {
	    scope = new vpiScopeFunction(name, tname, true, vpiOtherFunc, 0, BIT4_0);
      } else if (strcmp(type,"task") == 0) {
	    scope = new vpiScopeTask(name, tname);
      } else if (strcmp(type,"task.ctx") == 0) {
	    scope = new vpiScopeTask(name, tname);
	    scope->set_owns_automatic_context();
      } else if (strcmp(type,"autotask") == 0) {
	    scope = new vpiScopeTaskAuto(name, tname);
      } else if (strcmp(type,"fork") == 0) {
	    scope = new vpiScopeFork(name, tname);
      } else if (strcmp(type,"fork.ctx") == 0) {
	    scope = new vpiScopeFork(name, tname);
	    scope->set_owns_automatic_context();
      } else if (strcmp(type,"autofork") == 0) {
	    scope = new vpiScopeForkAuto(name, tname);
      } else if (strcmp(type,"autofork.shared") == 0) {
	      /* Automatic fork scope collapsed into the enclosing
	         activation frame: locals ride the frame-owning ancestor
	         scope; no %alloc/%free is emitted for it. */
	    scope = new vpiScopeForkAuto(name, tname);
	    scope->set_shares_parent_frame();
      } else if (strcmp(type,"begin") == 0) {
	    scope = new vpiScopeBegin(name, tname);
      } else if (strcmp(type,"begin.ctx") == 0) {
	    scope = new vpiScopeBegin(name, tname);
	    scope->set_owns_automatic_context();
      } else if (strcmp(type,"autobegin") == 0) {
	    scope = new vpiScopeBeginAuto(name, tname);
      } else if (strcmp(type,"autobegin.shared") == 0) {
	    scope = new vpiScopeBeginAuto(name, tname);
	    scope->set_shares_parent_frame();
      } else if (strcmp(type,"for") == 0 || strcmp(type,"for.ctx") == 0) {
	    scope = new vpiScopeLoop(name, tname, false, false, vpiFor);
	    if (strcmp(type,"for.ctx") == 0)
	          scope->set_owns_automatic_context();
      } else if (strcmp(type,"autofor") == 0
	         || strcmp(type,"autofor.ctx") == 0) {
	    scope = new vpiScopeLoop(name, tname, true, false, vpiFor);
	    if (strcmp(type,"autofor.ctx") == 0)
	          scope->set_owns_automatic_context();
      } else if (strcmp(type,"autofor.shared") == 0) {
	    scope = new vpiScopeLoop(name, tname, true, true, vpiFor);
      } else if (strcmp(type,"foreach") == 0 || strcmp(type,"foreach.ctx") == 0) {
	    scope = new vpiScopeLoop(name, tname, false, false, vpiForeachStmt);
	    if (strcmp(type,"foreach.ctx") == 0)
	          scope->set_owns_automatic_context();
      } else if (strcmp(type,"autoforeach") == 0
	         || strcmp(type,"autoforeach.ctx") == 0) {
	    scope = new vpiScopeLoop(name, tname, true, false, vpiForeachStmt);
	    if (strcmp(type,"autoforeach.ctx") == 0)
	          scope->set_owns_automatic_context();
      } else if (strcmp(type,"autoforeach.shared") == 0) {
	    scope = new vpiScopeLoop(name, tname, true, true, vpiForeachStmt);
      } else if (strcmp(type,"generate") == 0 || strcmp(type,"generate.array") == 0) {
	    scope = new vpiScopeGenerate(name, tname, strcmp(type,"generate.array") == 0);
      } else if (strcmp(type,"package") == 0) {
	    scope = new vpiScopePackage(name, tname);
      } else if (strcmp(type,"class") == 0 || strcmp(type,"class.linked") == 0) {
	    scope = new vpiScopeClass(name, tname, strcmp(type,"class.linked") == 0);
      } else if (strcmp(type,"program") == 0) {
	    scope = new vpiScopeProgram(name, tname);
      } else if (strcmp(type,"interface") == 0) {
	    scope = new vpiScopeInterface(name, tname);
      } else {
	    scope = new vpiScopeModule(name, tname);
	    assert(0);
      }

      if (mixed_lifetime_function)
	    scope->set_owns_automatic_context();
      scope->randsequence_production = randsequence_production;
      scope->join_type = join_type;
      scope->access_type = access_type;
      scope->dpi_pure = dpi_pure;
      scope->dpi_context = dpi_context;
      scope->dpi_cstr = dpi_cstr;
      if (dpi_cstr != vpiUndefined && !dpi_c_identifier.empty())
	    scope->dpi_c_identifier = vpip_name_string(dpi_c_identifier.c_str());

      scope->file_idx = (unsigned) file_idx;
      scope->lineno  = (unsigned) lineno;
      scope->def_file_idx = (unsigned) def_file_idx;
      scope->def_lineno  = (unsigned) def_lineno;
      scope->item = 0;
      scope->nitem = 0;
      scope->live_contexts = 0;
      scope->free_contexts = 0;

      if (is_cell) scope->is_cell = true;
      else scope->is_cell = false;

      current_scope = scope;

      compile_vpi_symbol(label, scope);

      free(label);
      free(type);
      delete[] name;
      delete[] tname;

      if (parent) {
	    static vpiHandle obj;
	    compile_vpi_lookup(&obj, parent);
	    assert(obj);
	    __vpiScope*sp = dynamic_cast<__vpiScope*>(obj);
	    vpip_attach_to_scope(sp, scope);
	    scope->scope = dynamic_cast<__vpiScope*>(obj);

	      /* Inherit time units and precision from the parent scope. */
	    scope->time_units = sp->time_units;
	    scope->time_precision = sp->time_precision;

      } else {
	    scope->scope = 0x0;

	    vpip_root_table.push_back(scope);

	      /* Root scopes inherit time_units and precision from the
	         system precision. */
	    scope->time_units = vpip_get_time_precision();
	    scope->time_precision = vpip_get_time_precision();
      }
}

void compile_scope_recall(char*symbol)
{
	/* A __vpiScope starts with a __vpiHandle structure so this is
	   a safe cast. We need the (void*) to avoid a dereferenced
	   type punned pointer warning from some gcc compilers. */
      compile_vpi_lookup((vpiHandle*)(void*)&current_scope, symbol);
      assert(current_scope);
}

void compile_scope_binding(char*library, char*config)
{
      auto*scope = dynamic_cast<vpiScopeModule*>(current_scope);
      if (scope && *library) {
	    scope->set_binding(library, config);
      } else {
	    yyerror("invalid .scope/binding metadata");
	    compile_errors += 1;
      }
      delete[] library;
      delete[] config;
}

void compile_scope_defkey(char*key)
{
      auto*scope = dynamic_cast<vpiScopeModule*>(current_scope);
      if (scope && *key) {
	    scope->set_definition_key(key);
      } else {
	    yyerror("invalid .scope/defkey metadata");
	    compile_errors += 1;
      }
      delete[] key;
}

void compile_vpi_process(long type, long subtype, uint64_t root,
			 bool has_root)
{
      __vpiScope*scope = current_scope;
      bool valid_scope = false;
      if (scope) {
	    switch (scope->get_type_code()) {
		case vpiModule:
		case vpiInterface:
		case vpiProgram:
		case vpiGenScope:
		  valid_scope = true;
		  break;
		default:
		  break;
	    }
      }
      bool valid_pair = false;
      if (type == vpiInitial || type == vpiFinal)
	    valid_pair = subtype == 0;
      else if (type == vpiAlways)
	    valid_pair = subtype >= 1 && subtype <= 4;
      if (!valid_scope || !valid_pair) {
	    yyerror("invalid .vpi_process record");
	    compile_errors += 1;
	    return;
      }
      __vpiStmtNode*stmt = nullptr;
      if (has_root) {
	    if (root == 0) {
		  yyerror("invalid .vpi_process root");
		  compile_errors += 1;
		  return;
	    }
	    std::map<uint64_t, vpiHandle>::iterator found =
		  scope->statement_node_by_id.find(root);
	    stmt = found == scope->statement_node_by_id.end()
		  ? nullptr : dynamic_cast<__vpiStmtNode*>(found->second);
	    if (!stmt || stmt->scope_ != scope) {
		  yyerror("invalid .vpi_process root");
		  compile_errors += 1;
		  return;
	    }
      }
      scope->intern.push_back(new __vpiSourceProcess(scope, (int)type,
						      (int)subtype, stmt));
}

/*
 * This function handles the ".timescale" directive in the vvp
 * source. It sets in the current scope the specified units value.
 */
void compile_timescale(long units, long precision)
{
      assert(current_scope);
      current_scope->time_units = units;
      current_scope->time_precision = precision;
}

__vpiScope* vpip_peek_current_scope(void)
{
      return current_scope;
}

void vpip_attach_to_current_scope(vpiHandle obj)
{
      vpip_attach_to_scope(current_scope, obj);
}

static bool scope_has_own_automatic_context_(__vpiScope*scope)
{
      if (!(scope && scope->has_automatic_context()))
            return false;

      switch (scope->get_type_code()) {
          case vpiTask:
          case vpiFunction:
            return true;
          case vpiNamedBegin:
          case vpiNamedFork:
              /* The compiler marks automatic begin/fork scopes that are
                 collapsed into the enclosing frame with ".shared" scope
                 types: their statement runs to completion before the
                 parent resumes, so their locals ride the enclosing
                 task/function (or frame-owning fork) frame and no %alloc
                 is emitted for them. Unmarked automatic block scopes own
                 a frame: join_any/join_none forks (detached branches
                 outlive the statement) and blocks with a static parent
                 (no enclosing frame exists to ride). */
            return !scope->shares_parent_frame();
          default:
            return false;
      }
}

__vpiScope* vpip_peek_context_scope(void)
{
      __vpiScope*scope = current_scope;

        /* A context is allocated for each automatic task or function.
           Storage for nested scopes (named blocks) is allocated in
           the parent context. */
      while (!scope_has_own_automatic_context_(scope)
             && scope->scope && scope->scope->has_automatic_context())
            scope = scope->scope;

      return scope;
}

unsigned vpip_add_item_to_context(automatic_hooks_s*item,
                                  __vpiScope*scope)
{
      assert(scope);
      assert(scope->has_automatic_context());

      unsigned idx = scope->nitem++;

      if (scope->item == 0)
	    scope->item = static_cast<automatic_hooks_s**>
	                  (malloc(sizeof(automatic_hooks_s*)));
      else
	    scope->item = static_cast<automatic_hooks_s**>
	                  (realloc(scope->item,
	                   sizeof(automatic_hooks_s*)*scope->nitem));

      scope->item[idx] = item;

        /* Offset the context index by 2 to leave space for the list links. */
      return 2 + idx;
}


vpiPortComponentInfo::vpiPortComponentInfo()
: index(0), width(0), name(0), left(0), right(0), fixture_width(0),
  fixture_base(0), fixture_drivers(0), fixture_ref(0),
  fixture_handle(0), dut_width(0), dut_drivers(0), dut_ref(0),
  dut_handle(0)
{
}

vpiPortComponentInfo::~vpiPortComponentInfo()
{
#ifdef CHECK_WITH_VALGRIND
      /* These private handles are non-owning views of resolver nodes, not
       * enumerated scope signals. Reclaim only the handle storage; their
       * shared nodes are cleaned through the ordinary scope signal. */
      if (fixture_handle) signal_handle_delete(fixture_handle);
      if (dut_handle) signal_handle_delete(dut_handle);
#endif
      delete[] name;
}

vpiPortInfo::vpiPortInfo( __vpiScope *parent,
              unsigned index,
              int vpi_direction,
              int vpi_port_type,
              unsigned width,
              const char *name,
              char* buffer) :
      parent_(parent),
      index_(index),
      direction_(vpi_direction),
      vpi_port_type_(vpi_port_type),
      width_(width),
      name_(name)
{
      if (buffer != nullptr) functor_ref_lookup(&ref_, buffer, direction_ == vpiInput);
      else ref_ = nullptr;
}

vpiPortInfo::~vpiPortInfo()
{
      for (std::vector<vpiPortComponentInfo*>::iterator cur =
                 evcd_components_.begin(); cur != evcd_components_.end(); ++cur)
            delete *cur;
      delete[] name_;
}

#ifdef CHECK_WITH_VALGRIND
void port_delete(__vpiHandle *handle)
{
      delete dynamic_cast<vpiPortInfo *>(handle);
}
#endif

int vpiPortInfo::vpi_get(int code)
{
      switch( code ) {

        case vpiDirection :
          return direction_;
        case 611: // vpiPortType (IEEE 1800-2017/2023 Annex M)
          return vpi_port_type_;
        case vpiPortIndex :
          return index_;
        case vpiSize :
          return width_;
        case vpiScalar :
          return width_ == 1;
        case vpiVector :
          return width_ > 1;
        default :
          return vpiUndefined;
      }

}


char *vpiPortInfo::vpi_get_str(int code)
{
      switch( code ) {
        case vpiName :
          return simple_set_rbuf_str(name_);
        default :
          return NULL;
      }

}


/* vpiLowConn (IEEE 1800-2023 37.14 detail 4): the module's own signal
   of an ordinary port's name. A null port has none (detail 10). An
   interface or modport port needs a ref obj (detail 5), not built yet. */
vpiHandle vpiPortInfo::low_conn_(void)
{
      if (low_argc_) return low_argv_[low_argc_-1];
      if (!name_ || !*name_ || vpi_port_type_ != vpiPort)
	    return 0;
      for (vpiHandle item : parent_->intern) {
	    switch (item->get_type_code()) {
		case vpiNet:
		case vpiReg:
		case vpiIntegerVar:
		case vpiBitVar:
		case vpiByteVar:
		case vpiShortIntVar:
		case vpiIntVar:
		case vpiLongIntVar:
		case vpiRealVar:
		case vpiStringVar:
		case vpiStructVar:
		case vpiStructNet:
		case vpiUnionNet:
		case vpiEnumVar:
		  {
			const char*name = item->vpi_get_str(vpiName);
			if (name && strcmp(name, name_) == 0)
			      return item;
		  }
		  break;
		default:
		  break;
	    }
      }
      return 0;
}

/*
 * A vpiRefObj connection of an interface port (IEEE 1800-2023 37.14
 * detail 5, 37.15): the high one stands for the actual in the
 * instantiating module, the low one for the formal in the instance. Both
 * have the interface instance, or its selected modport, as vpiActual.
 */
class __vpiPortRefObj : public __vpiHandle {
    public:
      __vpiPortRefObj(vpiPortInfo*port, bool high)
      : port_(port), high_(high) { }
      int get_type_code(void) const override { return VPI_REF_OBJ_TYPE; }
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;

    private:
      vpiHandle actual_(void);
      __vpiScope*scope_(void) const;
      vpiPortInfo*port_;
      bool high_;
};

__vpiScope* __vpiPortRefObj::scope_(void) const
{
      __vpiScope*inst = port_->parent_scope();
      return high_ ? inst->scope : inst;
}

vpiHandle __vpiPortRefObj::actual_(void)
{
      __vpiScope*inst = port_->iface_argc_
	    ? dynamic_cast<__vpiScope*>(port_->iface_argv_[0]) : 0;
      if (!inst || port_->iface_argc_ < 2) return inst;
      s_vpi_value val;
      val.format = vpiStringVal;
      port_->iface_argv_[1]->vpi_get_value(&val);
      for (vpiHandle item : inst->intern)
	    if (item->get_type_code() == vpiModport) {
		  const char*name = item->vpi_get_str(vpiName);
		  if (name && strcmp(name, val.value.str) == 0) return item;
	    }
      return 0;
}

char* __vpiPortRefObj::vpi_get_str(int code)
{
      if (code != vpiName && code != vpiFullName) return 0;
	/* The low one is named for the port. The high one is named for the
	   actual as the instantiating module sees it: its own interface port
	   bound to the same instance when it forwards one, otherwise the
	   instance. */
      const char*name = port_->vpi_get_str(vpiName);
      std::string text = name ? name : "";
      vpiHandle inst = port_->iface_argv_[0];
      __vpiScope*outer = scope_();
      if (high_ && inst) {
	    text = inst->vpi_get_str(vpiName);
	    for (size_t idx = 0; outer && idx < outer->intern.size(); idx += 1) {
		  vpiPortInfo*fwd = dynamic_cast<vpiPortInfo*>(outer->intern[idx]);
		  if (fwd && fwd->iface_argc_ && fwd->iface_argv_[0] == inst) {
			text = fwd->vpi_get_str(vpiName);
			break;
		  }
	    }
      }
      if (code == vpiFullName) {
	    __vpiScope*scope = scope_();
	    const char*base = scope ? scope->vpi_get_str(vpiFullName) : 0;
	    if (base) text = std::string(base) + "." + text;
      }
      return simple_set_rbuf_str(text.c_str());
}

vpiHandle __vpiPortRefObj::vpi_handle(int code)
{
      switch (code) {
	  case VPI_ACTUAL_RELATION:
	    return actual_();
	  case vpiPort:
	    return port_;
	  case vpiParent:
	  case vpiScope:
	  case vpiModule:
	    return scope_();
	  default:
	    return 0;
      }
}

vpiHandle vpiPortInfo::vpi_handle(int code)
{
	/* An interface or modport port connects through ref objects. */
      if (iface_argc_ && (code == vpiHighConn || code == vpiLowConn)) {
	    unsigned side = code == vpiHighConn ? 0 : 1;
	    if (!iface_refs_[side])
		  iface_refs_[side] = new __vpiPortRefObj(this, side == 0);
	    return iface_refs_[side];
      }

      switch (code) {

	  case vpiHighConn: {
	    vpiHandle high = high_argc_ ? high_argv_[high_argc_-1] : 0;
	    if (vpiHandle word = vpip_array_word_handle(high))
		  return word;
	    return high;
	  }

	  case vpiLowConn:
	    return low_conn_();

          case vpiParent:
          case vpiScope:
          case vpiModule:
            return parent_;
          default :
            break;
      }

      return 0;
}

static vpiHandle portinfo_iterate(int code, vpiHandle ref)
{
      vpiPortInfo*rfp = dynamic_cast<vpiPortInfo*>(ref);
      assert(rfp);
      unsigned width = rfp->get_width();

      switch (code) {
	  case vpiBit: {
	    vpiHandle*args = static_cast<vpiHandle*>(calloc(width, sizeof(vpiHandle*)));

	    for (unsigned i = 0; i<rfp->port_bits_.size(); i++) {
		  args[i] = rfp->port_bits_[i];
	    }

	    return vpip_make_iterator(width, args, true);
	  }
      }
      return 0;
}

vpiHandle vpiPortInfo::vpi_iterate(int code)
{
      return portinfo_iterate(code, this);
}


vpiPortBitInfo::vpiPortBitInfo(vpiPortInfo *parent,
                               unsigned bit) :
      parent_(parent),
      bit_(bit)
{
}

vpiPortBitInfo::~vpiPortBitInfo()
{
}

#ifdef CHECK_WITH_VALGRIND
void port_bit_delete(__vpiHandle *handle)
{
      delete dynamic_cast<vpiPortBitInfo *>(handle);
}
#endif

vpiHandle vpiPortBitInfo::vpi_handle(int code)
{
      switch (code) {
          case vpiParent:
            return parent_;
	  case vpiHighConn:
	  case vpiLowConn: {
	    auto*signal = dynamic_cast<__vpiSignal*>(parent_->vpi_handle(code));
	    if (!signal || signal->is_netarray || signal->packed_parent ||
	        bit_ >= signal->width() ||
	        (signal->width() == 1 && signal->declared_packed_ranges.empty()))
		  return 0;
	    int type = signal->get_type_code();
	    if (type != vpiNet && type != vpiReg && type != vpiBitVar)
		  return 0;

	    // Port bits are numbered from the least significant end.
	    unsigned offset = bit_;
	    const size_t dimensions = signal->packed_ranges.size();
	    for (size_t dim = 0; dim <= dimensions; ++dim) {
		  int64_t left = signal->msb.get_value();
		  int64_t right = signal->lsb.get_value();
		  int64_t count = (left >= right ? left - right : right - left) + 1;
		  unsigned stride = signal->width() / count;
		  if (!stride) return 0;
		  int64_t index = offset / stride;
		  vpiHandle conn = signal->get_index(left >= right
		                                     ? right + index : right - index);
		  if (!conn || conn->get_type_code() == vpiNetBit ||
		      conn->get_type_code() == vpiRegBit)
			return conn;
		  signal = dynamic_cast<__vpiSignal*>(conn);
		  if (!signal) return 0;
		  offset %= stride;
	    }
	    return 0;
	  }
          default :
            break;
      }

      return 0;
}

int vpiPortBitInfo::vpi_get(int code)
{
      switch( code ) {
        case vpiBit :
          return bit_;
        default :
          break;
      }

      return 0;
}

/* Port info is meta-data to allow vpi queries of the port signature of modules for
 * code-generators etc.  There are no actual nets corresponding to instances of module ports
 * as elaboration directly connects nets connected through module ports.
 */
void compile_vpi_port_conn(long index, long flags, unsigned argc,
			   vpiHandle*argv)
{
      __vpiScope*scope = vpip_peek_current_scope();
      for (vpiHandle item : scope->intern) {
	    vpiPortInfo*port = dynamic_cast<vpiPortInfo*>(item);
	    if (!port || port->get_index() != (unsigned)index) continue;
	    if (flags & 1) {
		  port->high_argc_ = argc;
		  port->high_argv_ = argv;
		  return;
	    }
	    if ((flags & 2) && argc >= 1) {
		  port->iface_argc_ = argc;
		  port->iface_argv_ = argv;
		  return;
	    }
	    if ((flags & 4) && argc >= 1) {
		  port->low_argc_ = argc;
		  port->low_argv_ = argv;
		  return;
	    }
	    break;
      }
      free(argv);
}

void compile_port_info( unsigned index, int vpi_direction, int vpi_port_type, unsigned width, const char *name, char* buffer )
{
      vpiPortInfo* obj = new vpiPortInfo( vpip_peek_current_scope(),
                                          index, vpi_direction, vpi_port_type,
                                          width, name, buffer );
      vpip_attach_to_current_scope(obj);

	// Create vpiPortBit objects
      for (unsigned i=0; i<width; i++) {
	    vpiPortBitInfo* obj_bit = new vpiPortBitInfo(obj, i);
	    obj->add_port_bit(obj_bit);
	    vpip_attach_to_current_scope(obj_bit);
      }
}

static bool parse_evcd_range(const char *text, int&value)
{
      char *end = 0;
      long parsed;

      if (!text || !*text) return false;
      errno = 0;
      parsed = strtol(text, &end, 10);
      if (errno == ERANGE || end == text || *end ||
          parsed < INT_MIN || parsed > INT_MAX)
            return false;
      value = (int)parsed;
      return true;
}

#define EVCD_METADATA_MAX_RECORDS 4096U
#define EVCD_METADATA_MAX_BITS (4ULL * 1024ULL * 1024ULL)
static unsigned evcd_metadata_records;
static unsigned long long evcd_metadata_bits;

vpiPortInfo* vpip_find_scope_port(__vpiScope*scope, uint64_t index)
{
      if (!scope) return nullptr;
      for (auto*obj : scope->intern) {
	    auto*port = dynamic_cast<vpiPortInfo*>(obj);
	    if (port && port->get_index() == index)
		  return port;
      }
      return nullptr;
}

void vpip_reset_port_info_evcd_budget(void)
{
      evcd_metadata_records = 0;
      evcd_metadata_bits = 0;
}

void compile_port_info_evcd(unsigned port_index,
                            unsigned component_index,
                            unsigned width, char *name,
                            char *left_text, char *right_text,
                            unsigned fixture_width,
                            unsigned fixture_base,
                            unsigned fixture_connected,
                            char *fixture,
                            unsigned dut_width,
                            unsigned dut_connected,
                            char *dut)
{
      __vpiScope *scope = vpip_peek_current_scope();
      vpiPortInfo *port = vpip_find_scope_port(scope, port_index);
      vpiPortComponentInfo *component = 0;
      int left = 0, right = 0;
      bool ranges_valid = parse_evcd_range(left_text, left) &&
                          parse_evcd_range(right_text, right);
      unsigned long long range_width = ranges_valid
            ? (unsigned long long)(left >= right
                  ? (long long)left-right : (long long)right-left) + 1
            : 0;

      if (!port || !width || width > 1024U*1024U ||
          fixture_width > 1024U*1024U || dut_width > 1024U*1024U ||
          fixture_connected > 1024U*1024U ||
          dut_connected > 1024U*1024U ||
          !name || !*name || !ranges_valid || range_width != width ||
          component_index != port->evcd_components_.size() ||
          component_index >= (unsigned)port->get_width() ||
          (!fixture_width &&
           (fixture_base || fixture_connected || fixture || dut_width ||
            dut_connected || dut)) ||
          (fixture_width &&
           (!fixture || !dut || !dut_width || dut_width != width ||
            fixture_base > fixture_width ||
            width > fixture_width-fixture_base))) {
            yyerror("invalid .port_info/evcd component metadata");
            compile_errors += 1;
            delete[] name;
            delete[] left_text;
            delete[] right_text;
            delete[] fixture;
            delete[] dut;
            return;
      }

      if (evcd_metadata_records >= EVCD_METADATA_MAX_RECORDS ||
          width > EVCD_METADATA_MAX_BITS-evcd_metadata_bits) {
            yyerror(".port_info/evcd metadata exceeds the safe aggregate record/width budget");
            compile_errors += 1;
            delete[] name;
            delete[] left_text;
            delete[] right_text;
            delete[] fixture;
            delete[] dut;
            return;
      }

      component = new vpiPortComponentInfo;
      component->index = component_index;
      component->width = width;
      component->name = name;
      component->left = left;
      component->right = right;
      component->fixture_width = fixture_width;
      component->fixture_base = fixture_base;
      component->fixture_drivers = fixture_connected;
      component->dut_width = dut_width;
      component->dut_drivers = dut_connected;
      if (fixture_width) {
            functor_ref_lookup(&component->fixture_ref, fixture);
            functor_ref_lookup(&component->dut_ref, dut);
      }
      port->add_evcd_component(component);
      evcd_metadata_records += 1;
      evcd_metadata_bits += width;
      delete[] left_text;
      delete[] right_text;
}

struct evcd_component_record {
      vpiPortInfo*port;
      vpiPortComponentInfo*component;
      std::string signal;
};
static std::vector<evcd_component_record> evcd_component_links;

void compile_evcd_component(uint64_t index, uint64_t component, char*signal)
{
      auto*port = vpip_find_scope_port(vpip_peek_current_scope(), index);
      if (!port || port->get_direction() != vpiInout ||
	  component >= port->evcd_components_.size() ||
	  evcd_component_links.size() >= EVCD_METADATA_MAX_RECORDS) {
	    yyerror("invalid .evcd/port component or aggregate link budget");
	    compile_errors += 1;
      } else {
	    evcd_component_links.push_back({port, port->evcd_components_[component],
					    signal});
      }
      free(signal);
}

void link_evcd_components()
{
      for (const auto&rec : evcd_component_links) {
	    auto&comp = *rec.component;
	    auto*signal = dynamic_cast<__vpiSignal*>(vvp_lookup_handle(rec.signal.c_str()));
	    auto*endpoint = signal && signal->node
		  ? dynamic_cast<vvp_island_port*>(signal->node->fun) : nullptr;
	    if (endpoint && endpoint->evcd && signal->get_type_code() == vpiNet &&
		!signal->is_netarray && signal->within.scope == rec.port->parent_scope() &&
		strcmp(signal->id.name, comp.name) == 0 &&
		!comp.evcd_endpoint && !comp.fixture_width) {
		  int left = signal->vpi_get(vpiLeftRange);
		  int right = signal->vpi_get(vpiRightRange);
		  int64_t base = left >= right
			? (int64_t)comp.right - right : (int64_t)right - comp.right;
		  bool order = comp.width == 1 || (left >= right) == (comp.left >= comp.right);
		  if (order && base >= 0 && (uint64_t)base < endpoint->evcd->width &&
		      comp.width <= endpoint->evcd->width - base) {
			comp.evcd_endpoint = endpoint;
			comp.evcd_base = base;
			continue;
		  }
	    }
	    fprintf(stderr, "vvp: invalid .evcd/port endpoint or component range\n");
	    compile_errors += 1;
      }
      evcd_component_links.clear();
}

extern "C" int vpip_sample_evcd_inout(vpiHandle ref, unsigned idx, unsigned bit,
				     s_vpi_strengthval strengths[2],
				     unsigned active[2], unsigned present[2])
{
      auto*port = dynamic_cast<vpiPortInfo*>(ref);
      if (!port || idx >= port->evcd_components_.size()) return 0;
      const auto&comp = *port->evcd_components_[idx];
      if (!comp.evcd_endpoint || bit >= comp.width) return 0;
      evcd_island_side sides[2];
      comp.evcd_endpoint->island()->evcd_drivers(*comp.evcd_endpoint->evcd,
						port->parent_scope(),
						comp.evcd_base + bit, sides);
      const int logic[] = {vpi0, vpi1, vpiZ, vpiX};
      for (unsigned side = 0; side < 2; side += 1) {
	    const auto&value = sides[side].value;
	    strengths[side].logic = logic[value.value()];
	    strengths[side].s0 = 1 << value.strength0();
	    strengths[side].s1 = 1 << value.strength1();
	    if (value.value() == BIT4_0)
		  strengths[side].s0 |= strengths[side].s1;
	    if (value.value() == BIT4_1)
		  strengths[side].s1 |= strengths[side].s0;
	    active[side] = sides[side].active;
	    present[side] = sides[side].present;
      }
      return 1;
}

extern "C" int vpip_get_port_component(vpiHandle ref, unsigned idx,
                                        const char **name, unsigned *width,
                                        int *left, int *right,
                                        vpiHandle *fixture,
                                        unsigned *fixture_base,
                                        int *fixture_connected,
                                        vpiHandle *dut,
                                        int *dut_connected)
{
      vpiPortInfo *port = dynamic_cast<vpiPortInfo*>(ref);
      vpiPortComponentInfo *component;
      __vpiScope *scope;

      if (!port || idx >= port->evcd_components_.size()) return 0;
      component = port->evcd_components_[idx];
      scope = dynamic_cast<__vpiScope*>(port->vpi_handle(vpiScope));
      assert(scope);

      if (component->fixture_ref && !component->fixture_handle) {
            vvp_signal_value *value = vvp_fil_signal_value(component->fixture_ref->fil);
            if (value && value->value_size())
                  component->fixture_handle = vpip_make_net4(
                        scope, "$ivl_evcd_fixture",
                        (int)value->value_size()-1, 0, false,
                        component->fixture_ref);
      }
      if (component->dut_ref && !component->dut_handle) {
            vvp_signal_value *value = vvp_fil_signal_value(component->dut_ref->fil);
            if (value && value->value_size())
                  component->dut_handle = vpip_make_net4(
                        scope, "$ivl_evcd_dut",
                        (int)value->value_size()-1, 0, false,
                        component->dut_ref);
      }

      if (name) *name = component->name;
      if (width) *width = component->width;
      if (left) *left = component->left;
      if (right) *right = component->right;
      if (fixture) *fixture = component->fixture_handle;
      if (fixture_base) *fixture_base = component->fixture_base;
      if (fixture_connected)
            *fixture_connected = component->fixture_ref &&
                                 !component->fixture_handle ? -1 :
                                 (int)component->fixture_drivers;
      if (dut) *dut = component->dut_handle;
      if (dut_connected)
            *dut_connected = component->dut_ref && !component->dut_handle
                           ? -1 : (int)component->dut_drivers;
      return 1;
}
