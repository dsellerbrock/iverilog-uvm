#define COPYRIGHT \
  "Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)"
/*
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

# include  "version_base.h"
# include  "version_tag.h"
# include  "vvp_priv.h"
# include  <string.h>
# include  <assert.h>
# include  <stdlib.h>
# include  <sys/types.h>
# include  <sys/stat.h>
# include  <signal.h>
# include  <stdint.h>

static const char*version_string =
"Icarus Verilog VVP Code Generator " VERSION " (" VERSION_TAG ")\n\n"
COPYRIGHT "\n\n"
"  This program is free software; you can redistribute it and/or modify\n"
"  it under the terms of the GNU General Public License as published by\n"
"  the Free Software Foundation; either version 2 of the License, or\n"
"  (at your option) any later version.\n"
"\n"
"  This program is distributed in the hope that it will be useful,\n"
"  but WITHOUT ANY WARRANTY; without even the implied warranty of\n"
"  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the\n"
"  GNU General Public License for more details.\n"
"\n"
"  You should have received a copy of the GNU General Public License along\n"
"  with this program; if not, write to the Free Software Foundation, Inc.,\n"
"  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.\n"
;

FILE*vvp_out = 0;
int vvp_errors = 0;
unsigned show_file_line = 0;

int debug_draw = 0;

static ivl_design_t saved_design = NULL;
static int incremental_design_active = 0;

DLLEXPORT int target_design_begin(ivl_design_t des);
DLLEXPORT int target_process(ivl_process_t net);
DLLEXPORT int target_design_end(ivl_design_t des);
DLLEXPORT int target_process_order(ivl_process_order_s*processes,
                                   size_t count);

/* Normal INITIAL processes all enter the Active region at time zero. The
 * standard deliberately leaves their relative execution order unspecified,
 * but a deterministic lexical order is both legal and important for source
 * compatibility. In particular, OpenTitan initializes a simulation-only
 * value in a module-level INITIAL and checks it from a later generate scope.
 *
 * The core/dll handoff reverses the process list, which used to put generate
 * INITIAL processes ahead of earlier module-level INITIAL processes. Collect
 * the target processes and restore source-line order for normal INITIALs from
 * the same source file and containing module instance. Pre-simulation static
 * initializers keep their existing, separately constrained order.
 */
struct process_list_s {
      ivl_process_t*items;
      size_t count;
      size_t capacity;
};

static int collect_process(ivl_process_t net, void*data)
{
      struct process_list_s*list = (struct process_list_s*)data;
      if (list->count == list->capacity) {
            size_t new_capacity = list->capacity ? 2 * list->capacity : 256;
            ivl_process_t*new_items = (ivl_process_t*)realloc(
                  list->items, new_capacity * sizeof(ivl_process_t));
            assert(new_items);
            list->items = new_items;
            list->capacity = new_capacity;
      }
      list->items[list->count++] = net;
      return 0;
}

static int process_is_normal_initial(ivl_process_t net)
{
      unsigned idx;
      if (ivl_process_type(net) != IVL_PR_INITIAL)
            return 0;

      for (idx = 0; idx < ivl_process_attr_cnt(net); idx += 1) {
            ivl_attribute_t attr = ivl_process_attr_val(net, idx);
            if (strcmp(attr->key, "_ivl_schedule_init") == 0)
                  return 0;
      }
      return 1;
}

static ivl_scope_t process_containing_module(ivl_process_t net)
{
      ivl_scope_t scope = ivl_process_scope(net);
      while (scope && ivl_scope_type(scope) != IVL_SCT_MODULE)
            scope = ivl_scope_parent(scope);
      return scope;
}

struct lexical_process_s {
      ivl_process_t process;
      ivl_scope_t module;
      const char*file;
      unsigned line;
      size_t position;
};

static int compare_lexical_group(const struct lexical_process_s*left,
                                 const struct lexical_process_s*right)
{
      /* uintptr_t gives qsort a total order without relational comparison
       * between unrelated opaque scope pointers. */
      uintptr_t left_module = (uintptr_t)left->module;
      uintptr_t right_module = (uintptr_t)right->module;
      if (left_module < right_module) return -1;
      if (left_module > right_module) return 1;
      return strcmp(left->file, right->file);
}

static int compare_lexical_line(const void*left_arg, const void*right_arg)
{
      const struct lexical_process_s*left =
            (const struct lexical_process_s*)left_arg;
      const struct lexical_process_s*right =
            (const struct lexical_process_s*)right_arg;
      int group_cmp = compare_lexical_group(left, right);
      if (group_cmp) return group_cmp;
      if (left->line < right->line) return -1;
      if (left->line > right->line) return 1;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static int compare_lexical_position(const void*left_arg, const void*right_arg)
{
      const struct lexical_process_s*left =
            (const struct lexical_process_s*)left_arg;
      const struct lexical_process_s*right =
            (const struct lexical_process_s*)right_arg;
      int group_cmp = compare_lexical_group(left, right);
      if (group_cmp) return group_cmp;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static void order_normal_initials_lexically(struct process_list_s*list)
{
      struct lexical_process_s*by_line;
      struct lexical_process_s*by_position;
      size_t eligible_count = 0;
      size_t idx;

      if (list->count < 2)
            return;

      by_line = (struct lexical_process_s*)malloc(
            list->count * sizeof(struct lexical_process_s));
      assert(by_line);

      for (idx = 0; idx < list->count; idx += 1) {
            ivl_process_t process = list->items[idx];
            ivl_scope_t module;
            const char*file;
            unsigned line;
            if (!process_is_normal_initial(process))
                  continue;
            module = process_containing_module(process);
            file = ivl_process_file(process);
            line = ivl_process_lineno(process);
            if (!module || ivl_scope_program(module) || !file || line == 0)
                  continue;
            by_line[eligible_count].process = process;
            by_line[eligible_count].module = module;
            by_line[eligible_count].file = file;
            by_line[eligible_count].line = line;
            by_line[eligible_count].position = idx;
            eligible_count += 1;
      }

      if (eligible_count < 2) {
            free(by_line);
            return;
      }

      by_position = (struct lexical_process_s*)malloc(
            eligible_count * sizeof(struct lexical_process_s));
      assert(by_position);
      memcpy(by_position, by_line,
             eligible_count * sizeof(struct lexical_process_s));

      qsort(by_line, eligible_count, sizeof(struct lexical_process_s),
            compare_lexical_line);
      qsort(by_position, eligible_count, sizeof(struct lexical_process_s),
            compare_lexical_position);

      for (idx = 0; idx < eligible_count; idx += 1) {
            assert(compare_lexical_group(&by_line[idx], &by_position[idx]) == 0);
            list->items[by_position[idx].position] = by_line[idx].process;
      }

      free(by_position);
      free(by_line);
}

/* IEEE 1800 deliberately leaves the order of evaluation events within the
 * Active region unspecified. Choose a deterministic hierarchy-ready order
 * for ordinary time-zero processes: an instantiated interface gets a chance
 * to arm event controls before the containing module can call its startup
 * methods. This is a compatibility policy, not an additional event region or
 * an IEEE-mandated precedence rule.
 *
 * Keep pre-simulation static initializers out of this ordering, just as the
 * lexical pass above does. Within each category retain the process order
 * already established by elaboration and the lexical pass.
 */
struct hierarchy_process_s {
      ivl_process_t process;
      ivl_scope_t module;
      size_t position;
      int in_interface;
};

static int process_is_in_interface(ivl_process_t net)
{
      ivl_scope_t scope = ivl_process_scope(net);
      while (scope) {
            if (ivl_scope_type(scope) == IVL_SCT_MODULE)
                  return ivl_scope_is_interface(scope) ? 1 : 0;
            scope = ivl_scope_parent(scope);
      }
      return 0;
}

static ivl_scope_t process_containing_design_module(ivl_process_t net)
{
      ivl_scope_t scope = ivl_process_scope(net);
      while (scope) {
            if (ivl_scope_type(scope) == IVL_SCT_MODULE
                && !ivl_scope_is_interface(scope))
                  return scope;
            scope = ivl_scope_parent(scope);
      }
      return NULL;
}

static int compare_hierarchy_position(const void*left_arg,
                                      const void*right_arg)
{
      const struct hierarchy_process_s*left =
            (const struct hierarchy_process_s*)left_arg;
      const struct hierarchy_process_s*right =
            (const struct hierarchy_process_s*)right_arg;
      uintptr_t left_module = (uintptr_t)left->module;
      uintptr_t right_module = (uintptr_t)right->module;
      if (left_module < right_module) return -1;
      if (left_module > right_module) return 1;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static void order_interface_initials_before_parent(struct process_list_s*list)
{
      struct hierarchy_process_s*by_position;
      struct hierarchy_process_s*partitioned;
      size_t eligible_count = 0;
      size_t idx;

      if (list->count < 2)
            return;

      by_position = (struct hierarchy_process_s*)malloc(
            list->count * sizeof(struct hierarchy_process_s));
      assert(by_position);

      for (idx = 0; idx < list->count; idx += 1) {
            ivl_process_t process = list->items[idx];
            ivl_scope_t module;
            if (!process_is_normal_initial(process))
                  continue;
            module = process_containing_design_module(process);
            if (!module || ivl_scope_program(module))
                  continue;
            by_position[eligible_count].process = process;
            by_position[eligible_count].module = module;
            by_position[eligible_count].position = idx;
            by_position[eligible_count].in_interface =
                  process_is_in_interface(process);
            eligible_count += 1;
      }

      if (eligible_count < 2) {
            free(by_position);
            return;
      }

      qsort(by_position, eligible_count, sizeof(struct hierarchy_process_s),
            compare_hierarchy_position);
      partitioned = (struct hierarchy_process_s*)malloc(
            eligible_count * sizeof(struct hierarchy_process_s));
      assert(partitioned);

      for (idx = 0; idx < eligible_count; ) {
            size_t end = idx + 1;
            size_t out = idx;
            size_t cur;
            while (end < eligible_count
                   && by_position[end].module == by_position[idx].module)
                  end += 1;

            for (cur = idx; cur < end; cur += 1)
                  if (by_position[cur].in_interface)
                        partitioned[out++] = by_position[cur];
            for (cur = idx; cur < end; cur += 1)
                  if (!by_position[cur].in_interface)
                        partitioned[out++] = by_position[cur];
            assert(out == end);

            for (cur = idx; cur < end; cur += 1)
                  list->items[by_position[cur].position] =
                        partitioned[cur].process;
            idx = end;
      }

      free(partitioned);
      free(by_position);
}

/* A forwarded interface port reads its parent's handle in a pre-simulation
 * initializer. Order only compiler-generated port binders from parent scope
 * to child scope, regardless of forwarding depth; leave user initializers
 * and every non-binding initializer in their original slots. */
struct interface_binding_process_s {
      ivl_process_t process;
      size_t position;
      unsigned depth;
};

static unsigned scope_depth_(ivl_scope_t scope)
{
      unsigned depth = 0;
      for (; scope; scope = ivl_scope_parent(scope)) depth += 1;
      return depth;
}

static int process_is_interface_binding_(ivl_process_t process)
{
      int init = 0, transient = 0;
      unsigned idx;
      if (ivl_process_type(process) != IVL_PR_INITIAL)
            return 0;
      for (idx = 0; idx < ivl_process_attr_cnt(process); idx += 1) {
            ivl_attribute_t attr = ivl_process_attr_val(process, idx);
            if (strcmp(attr->key, "_ivl_schedule_init") == 0) init = 1;
            if (strcmp(attr->key, "_ivl_synthesis_transient") == 0)
                  transient = 1;
      }
      return init && transient;
}

static int compare_interface_binding_depth_(const void*left_arg,
                                            const void*right_arg)
{
      const struct interface_binding_process_s*left =
            (const struct interface_binding_process_s*)left_arg;
      const struct interface_binding_process_s*right =
            (const struct interface_binding_process_s*)right_arg;
      if (left->depth < right->depth) return -1;
      if (left->depth > right->depth) return 1;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static void order_interface_port_bindings(struct process_list_s*list)
{
      struct interface_binding_process_s*bindings;
      size_t*positions;
      size_t count = 0, idx;
      if (list->count < 2) return;
      bindings = (struct interface_binding_process_s*)malloc(
            list->count * sizeof(*bindings));
      positions = (size_t*)malloc(list->count * sizeof(*positions));
      assert(bindings && positions);
      for (idx = 0; idx < list->count; idx += 1) {
            ivl_process_t process = list->items[idx];
            if (!process_is_interface_binding_(process)) continue;
            bindings[count].process = process;
            bindings[count].position = idx;
            bindings[count].depth = scope_depth_(ivl_process_scope(process));
            positions[count++] = idx;
      }
      qsort(bindings, count, sizeof(*bindings),
            compare_interface_binding_depth_);
      for (idx = 0; idx < count; idx += 1)
            list->items[positions[idx]] = bindings[idx].process;
      free(positions);
      free(bindings);
}

static int draw_processes(ivl_design_t des)
{
      struct process_list_s list = { 0, 0, 0 };
      size_t idx;
      int rc;

      rc = ivl_design_process(des, collect_process, &list);
      if (rc != 0) {
            free(list.items);
            return rc;
      }

      order_normal_initials_lexically(&list);
      order_interface_initials_before_parent(&list);
      order_interface_port_bindings(&list);
      for (idx = 0; idx < list.count; idx += 1) {
            rc = draw_process(list.items[idx], 0);
            if (rc != 0)
                  break;
      }
      free(list.items);
      return rc;
}

/* Incremental callbacks must be rendered in the same order as the legacy
 * complete target graph. Ordering lightweight source descriptors before
 * lowering preserves first-use side effects (notably lazy class definitions)
 * without retaining or spooling any procedure graph or generated text. */
struct ordered_lexical_process_s {
      ivl_process_order_s*process;
      ivl_scope_t module;
      const char*file;
      unsigned line;
      size_t position;
};

static int ordered_process_is_normal_initial(
      const ivl_process_order_s*process)
{
      return process->type == IVL_PR_INITIAL
          && !(process->flags & IVL_PROCESS_ORDER_SCHEDULE_INIT);
}

static ivl_scope_t ordered_process_containing_module(
      const ivl_process_order_s*process)
{
      ivl_scope_t scope = process->scope;
      while (scope && ivl_scope_type(scope) != IVL_SCT_MODULE)
            scope = ivl_scope_parent(scope);
      return scope;
}

static int compare_ordered_lexical_group(
      const struct ordered_lexical_process_s*left,
      const struct ordered_lexical_process_s*right)
{
      uintptr_t left_module = (uintptr_t)left->module;
      uintptr_t right_module = (uintptr_t)right->module;
      if (left_module < right_module) return -1;
      if (left_module > right_module) return 1;
      return strcmp(left->file, right->file);
}

static int compare_ordered_lexical_line(const void*left_arg,
                                        const void*right_arg)
{
      const struct ordered_lexical_process_s*left =
            (const struct ordered_lexical_process_s*)left_arg;
      const struct ordered_lexical_process_s*right =
            (const struct ordered_lexical_process_s*)right_arg;
      int group_cmp = compare_ordered_lexical_group(left, right);
      if (group_cmp) return group_cmp;
      if (left->line < right->line) return -1;
      if (left->line > right->line) return 1;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static int compare_ordered_lexical_position(const void*left_arg,
                                            const void*right_arg)
{
      const struct ordered_lexical_process_s*left =
            (const struct ordered_lexical_process_s*)left_arg;
      const struct ordered_lexical_process_s*right =
            (const struct ordered_lexical_process_s*)right_arg;
      int group_cmp = compare_ordered_lexical_group(left, right);
      if (group_cmp) return group_cmp;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static void order_descriptors_normal_initials_lexically(
      ivl_process_order_s**items, size_t count)
{
      struct ordered_lexical_process_s*by_line;
      struct ordered_lexical_process_s*by_position;
      size_t eligible_count = 0;
      size_t idx;

      if (count < 2)
            return;

      by_line = (struct ordered_lexical_process_s*)malloc(
            count * sizeof(struct ordered_lexical_process_s));
      assert(by_line);

      for (idx = 0; idx < count; idx += 1) {
            ivl_process_order_s*process = items[idx];
            ivl_scope_t module;
            if (!ordered_process_is_normal_initial(process))
                  continue;
            module = ordered_process_containing_module(process);
            if (!module || ivl_scope_program(module) || !process->file
                || process->lineno == 0)
                  continue;
            by_line[eligible_count].process = process;
            by_line[eligible_count].module = module;
            by_line[eligible_count].file = process->file;
            by_line[eligible_count].line = process->lineno;
            by_line[eligible_count].position = idx;
            eligible_count += 1;
      }

      if (eligible_count < 2) {
            free(by_line);
            return;
      }

      by_position = (struct ordered_lexical_process_s*)malloc(
            eligible_count * sizeof(struct ordered_lexical_process_s));
      assert(by_position);
      memcpy(by_position, by_line,
             eligible_count * sizeof(struct ordered_lexical_process_s));

      qsort(by_line, eligible_count,
            sizeof(struct ordered_lexical_process_s),
            compare_ordered_lexical_line);
      qsort(by_position, eligible_count,
            sizeof(struct ordered_lexical_process_s),
            compare_ordered_lexical_position);

      for (idx = 0; idx < eligible_count; idx += 1) {
            assert(compare_ordered_lexical_group(&by_line[idx],
                                                 &by_position[idx]) == 0);
            items[by_position[idx].position] = by_line[idx].process;
      }

      free(by_position);
      free(by_line);
}

struct ordered_hierarchy_process_s {
      ivl_process_order_s*process;
      ivl_scope_t module;
      size_t position;
      int in_interface;
};

static int ordered_process_is_in_interface(
      const ivl_process_order_s*process)
{
      ivl_scope_t scope = process->scope;
      while (scope) {
            if (ivl_scope_type(scope) == IVL_SCT_MODULE)
                  return ivl_scope_is_interface(scope) ? 1 : 0;
            scope = ivl_scope_parent(scope);
      }
      return 0;
}

static ivl_scope_t ordered_process_containing_design_module(
      const ivl_process_order_s*process)
{
      ivl_scope_t scope = process->scope;
      while (scope) {
            if (ivl_scope_type(scope) == IVL_SCT_MODULE
                && !ivl_scope_is_interface(scope))
                  return scope;
            scope = ivl_scope_parent(scope);
      }
      return NULL;
}

static int compare_ordered_hierarchy_position(const void*left_arg,
                                              const void*right_arg)
{
      const struct ordered_hierarchy_process_s*left =
            (const struct ordered_hierarchy_process_s*)left_arg;
      const struct ordered_hierarchy_process_s*right =
            (const struct ordered_hierarchy_process_s*)right_arg;
      uintptr_t left_module = (uintptr_t)left->module;
      uintptr_t right_module = (uintptr_t)right->module;
      if (left_module < right_module) return -1;
      if (left_module > right_module) return 1;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static void order_descriptors_interface_initials_before_parent(
      ivl_process_order_s**items, size_t count)
{
      struct ordered_hierarchy_process_s*by_position;
      struct ordered_hierarchy_process_s*partitioned;
      size_t eligible_count = 0;
      size_t idx;

      if (count < 2)
            return;

      by_position = (struct ordered_hierarchy_process_s*)malloc(
            count * sizeof(struct ordered_hierarchy_process_s));
      assert(by_position);

      for (idx = 0; idx < count; idx += 1) {
            ivl_process_order_s*process = items[idx];
            ivl_scope_t module;
            if (!ordered_process_is_normal_initial(process))
                  continue;
            module = ordered_process_containing_design_module(process);
            if (!module || ivl_scope_program(module))
                  continue;
            by_position[eligible_count].process = process;
            by_position[eligible_count].module = module;
            by_position[eligible_count].position = idx;
            by_position[eligible_count].in_interface =
                  ordered_process_is_in_interface(process);
            eligible_count += 1;
      }

      if (eligible_count < 2) {
            free(by_position);
            return;
      }

      qsort(by_position, eligible_count,
            sizeof(struct ordered_hierarchy_process_s),
            compare_ordered_hierarchy_position);
      partitioned = (struct ordered_hierarchy_process_s*)malloc(
            eligible_count * sizeof(struct ordered_hierarchy_process_s));
      assert(partitioned);

      for (idx = 0; idx < eligible_count; ) {
            size_t end = idx + 1;
            size_t out = idx;
            size_t cur;
            while (end < eligible_count
                   && by_position[end].module == by_position[idx].module)
                  end += 1;

            for (cur = idx; cur < end; cur += 1)
                  if (by_position[cur].in_interface)
                        partitioned[out++] = by_position[cur];
            for (cur = idx; cur < end; cur += 1)
                  if (!by_position[cur].in_interface)
                        partitioned[out++] = by_position[cur];
            assert(out == end);

            for (cur = idx; cur < end; cur += 1)
                  items[by_position[cur].position] =
                        partitioned[cur].process;
            idx = end;
      }

      free(partitioned);
      free(by_position);
}

struct ordered_binding_process_s {
      ivl_process_order_s*process;
      size_t position;
      unsigned depth;
};

static int compare_ordered_binding_depth_(const void*left_arg,
                                          const void*right_arg)
{
      const struct ordered_binding_process_s*left =
            (const struct ordered_binding_process_s*)left_arg;
      const struct ordered_binding_process_s*right =
            (const struct ordered_binding_process_s*)right_arg;
      if (left->depth < right->depth) return -1;
      if (left->depth > right->depth) return 1;
      if (left->position < right->position) return -1;
      if (left->position > right->position) return 1;
      return 0;
}

static void order_descriptors_interface_port_bindings(
      ivl_process_order_s**items, size_t count)
{
      struct ordered_binding_process_s*bindings;
      size_t*positions;
      size_t used = 0, idx;
      if (count < 2) return;
      bindings = (struct ordered_binding_process_s*)malloc(
            count * sizeof(*bindings));
      positions = (size_t*)malloc(count * sizeof(*positions));
      assert(bindings && positions);
      for (idx = 0; idx < count; idx += 1) {
            ivl_process_order_s*process = items[idx];
            if (process->type != IVL_PR_INITIAL
                || !(process->flags & IVL_PROCESS_ORDER_INTERFACE_PORT_BINDING))
                  continue;
            bindings[used].process = process;
            bindings[used].position = idx;
            bindings[used].depth = scope_depth_(process->scope);
            positions[used++] = idx;
      }
      qsort(bindings, used, sizeof(*bindings),
            compare_ordered_binding_depth_);
      for (idx = 0; idx < used; idx += 1)
            items[positions[idx]] = bindings[idx].process;
      free(positions);
      free(bindings);
}

DLLEXPORT int target_process_order(ivl_process_order_s*processes,
                                   size_t count)
{
      ivl_process_order_s**ordered;
      ivl_process_order_s*copy;
      size_t idx;

      if (count < 2)
            return 0;
      if (!processes)
            return -1;

      ordered = (ivl_process_order_s**)malloc(
            count * sizeof(ivl_process_order_s*));
      copy = (ivl_process_order_s*)malloc(
            count * sizeof(ivl_process_order_s));
      if (!ordered || !copy) {
            free(copy);
            free(ordered);
            fprintf(stderr,
                    "vvp.tgt error: unable to allocate process order index.\n");
            return -1;
      }

      for (idx = 0; idx < count; idx += 1)
            ordered[idx] = &processes[idx];

      order_descriptors_normal_initials_lexically(ordered, count);
      order_descriptors_interface_initials_before_parent(ordered, count);
      order_descriptors_interface_port_bindings(ordered, count);

      for (idx = 0; idx < count; idx += 1)
            copy[idx] = *ordered[idx];
      memcpy(processes, copy, count * sizeof(ivl_process_order_s));

      free(copy);
      free(ordered);
      return 0;
}

/* Accessor for tgt-vvp helpers that need design-wide scope navigation
 * (e.g. randomize() pre/post-hook lookup in eval_vec4.c). */
ivl_design_t vvp_get_saved_design(void) { return saved_design; }

/* This needs to match the actual flag count in the VVP thread. */
# define FLAGS_COUNT 512

static uint32_t allocate_flag_mask[FLAGS_COUNT / 32] = { 0x000000ff, 0 };


__inline__ static void draw_execute_header(ivl_design_t des)
{
      const char*cp = ivl_design_flag(des, "VVP_EXECUTABLE");
      if (cp) {
	    const char *extra_args = ivl_design_flag(des, "VVP_EXTRA_ARGS");
	    if (!extra_args)
		  extra_args = "";
	    fprintf(vvp_out, "#! %s%s\n", cp, extra_args);
#if !defined(__MINGW32__)
	    fchmod(fileno(vvp_out), 0755);
#endif
      }
      fprintf(vvp_out, ":ivl_version \"" VERSION "\"");
	/* I am assuming that a base release will have a blank tag. */
      if (*VERSION_TAG != 0) {
	    fprintf(vvp_out, " \"(" VERSION_TAG ")\"");
      }
      fprintf(vvp_out, ";\n");
      if (strcmp(ivl_design_flag(des, "ivl-systemverilog"), "1") == 0)
            fprintf(vvp_out, ":ivl_systemverilog;\n");
      cp = ivl_design_flag(des, "ivl-coverage-design");
      if (*cp)
	    fprintf(vvp_out, ":ivl_coverage_design \"%s\";\n", cp);
}

int vpi_stmt_conditions_flag;

__inline__ static void draw_module_declarations(ivl_design_t des)
{
      const char*cp = ivl_design_flag(des, "VPI_MODULE_LIST");
      vpi_stmt_conditions_flag = strcmp(ivl_design_flag(des, "ivl-user-vpi"), "1") == 0;

      while (*cp) {
	    const char*comma = strchr(cp, ',');

	    if (comma == 0)
		  comma = cp + strlen(cp);

	    char*buffer = malloc(comma - cp + 1);
	    strncpy(buffer, cp, comma-cp);
	    buffer[comma-cp] = 0;
	    fprintf(vvp_out, ":vpi_module \"%s\";\n", buffer);
	    free(buffer);

	    cp = comma;
	    if (*cp) cp += 1;
      }
}

int allocate_flag(void)
{
      int idx;
      for (idx = 0 ; idx < FLAGS_COUNT ; idx += 1) {
	    int word = idx / 32;
	    uint32_t mask = 1U << (idx%32);
	    if (allocate_flag_mask[word] & mask)
		  continue;

	    allocate_flag_mask[word] |= mask;
	    return idx;
      }

      fprintf(stderr, "vvp.tgt error: Exceeded the maximum flag count of "
                      "%d during VVP code generation.\n", FLAGS_COUNT);
      exit(1);
}

void clr_flag(int idx)
{
      if (idx < 8) return;
      assert(idx < FLAGS_COUNT);
      int word = idx / 32;
      uint32_t mask = 1 << (idx%32);

      assert(allocate_flag_mask[word] & mask);

      allocate_flag_mask[word] &= ~mask;
}

static void process_debug_string(const char*debug_string)
{
      const char*cp = debug_string;
      debug_draw = 0;

      while (*cp) {
	    const char*tail = strchr(cp, ',');
	    if (tail == 0)
		  tail = cp + strlen(cp);

	    size_t len = tail - cp;
	    if (len == 4 && strncmp(cp,"draw", 4)==0) {
		  debug_draw = 1;
	    }

	    while (*tail == ',')
		  tail += 1;

	    cp = tail;
      }
}

static int begin_design_output(ivl_design_t des)
{
      ivl_scope_t *roots;
      unsigned nroots, i;
      const char*path = ivl_design_flag(des, "-o");
	/* Use -pfileline to determine if file and line information is
	 * printed for procedural statements. (e.g. -pfileline=1).
	 * The default is no file/line information will be included. */
      const char*fileline = ivl_design_flag(des, "fileline");

      const char*debug_flags = ivl_design_flag(des, "debug_flags");
      process_debug_string(debug_flags);

      assert(path);

        /* Check to see if file/line information should be included. */
      if (strcmp(fileline, "") != 0) {
            char *eptr;
            long fl_value = strtol(fileline, &eptr, 0);
              /* Nothing usable in the file/line string. */
            if (fileline == eptr) {
                  fprintf(stderr, "vvp.tgt error: Unable to extract file/line "
                                  "information from string: %s\n", fileline);
                  return 1;
            }
              /* Extra stuff at the end. */
            if (*eptr != 0) {
                  fprintf(stderr, "vvp.tgt error: Extra characters '%s' "
                                  "included at end of file/line string: %s\n",
                                  eptr, fileline);
                  return 1;
            }
              /* The file/line flag must be positive. */
            if (fl_value < 0) {
                  fprintf(stderr, "vvp.tgt error: File/line flag (%ld) must "
                                  "be positive.\n", fl_value);
                  return 1;
            }
            show_file_line = fl_value > 0;
      }

#ifdef HAVE_FOPEN64
      vvp_out = fopen64(path, "w");
#else
      vvp_out = fopen(path, "w");
#endif
      if (vvp_out == 0) {
	    perror(path);
	    return -1;
      }

      vvp_errors = 0;
      
      // Keep default SIGSEGV behavior so sanitizer/backtrace tooling can
      // report real code generation crashes.
      saved_design = des;

      draw_execute_header(des);

      fprintf(vvp_out, ":ivl_delay_selection \"%s\";\n",
                       ivl_design_delay_sel(des));

      { int pre = ivl_design_time_precision(des);
	char sign = '+';
	if (pre < 0) {
	      pre = -pre;
	      sign = '-';
	}
	fprintf(vvp_out, ":vpi_time_precision %c %d;\n", sign, pre);
      }

      draw_module_declarations(des);

        /* This causes all structural records to be drawn. */
      reset_evcd_metadata_budget();
      ivl_design_roots(des, &roots, &nroots);
      for (i = 0; i < nroots; i++)
	    draw_scope(roots[i], 0);

	/* Finish up any modpaths that are not yet emitted. */
      cleanup_modpath();

	/* Emit VPI primitive metadata only after all deferred net and modpath
	 * records have been written, so every terminal expression can resolve. */
      for (i = 0; i < nroots; i++)
	    emit_vpi_primitive_metadata_scope(roots[i], 0);

	/* Timing checks name signals from anywhere in their scope, so
	 * they are drawn after every other record. */
      for (i = 0; i < nroots; i++)
	    draw_tchks(roots[i]);

      return 0;
}

static ivl_signal_t*sampled_signals;
static size_t sampled_count, sampled_capacity;

static int compare_sampled_signals(const void*left, const void*right)
{
      uintptr_t a = (uintptr_t)*(const ivl_signal_t*)left;
      uintptr_t b = (uintptr_t)*(const ivl_signal_t*)right;
      return (a > b) - (a < b);
}

void draw_sampled_load(ivl_expr_t operand)
{
      ivl_signal_t sig = ivl_expr_signal(operand);
      int is_real = ivl_expr_value(operand) == IVL_VT_REAL;
      unsigned width = ivl_signal_width(sig);

      if (signal_is_return_value(sig)) {
	    fprintf(stderr, "%s:%u: sorry: $sampled cannot read a function return slot in the Preponed region.\n",
		    ivl_expr_file(operand), ivl_expr_lineno(operand));
	    ++vvp_errors;
	    return;
      }

      if (sampled_count == sampled_capacity) {
	    sampled_capacity = sampled_capacity ? 2 * sampled_capacity : 32;
	    sampled_signals = realloc(sampled_signals,
				      sampled_capacity * sizeof(*sampled_signals));
	    assert(sampled_signals);
      }
      sampled_signals[sampled_count++] = sig;

      if (ivl_expr_oper1(operand)) {
	    int addr = allocate_word();
	    draw_eval_expr_into_integer(ivl_expr_oper1(operand), addr);
	    note_array_signal_use(sig);
	    fprintf(vvp_out, "    %%load/preponed/av v%p, %d;\n", sig, addr);
	    if (ivl_signal_data_type(sig) == IVL_VT_BOOL)
		  fprintf(vvp_out, "    %%cast2;\n");
	    clr_word(addr);
      } else {
	    fprintf(vvp_out, is_real ? "    %%load/preponed/real v%p_0;\n"
				    : "    %%load/preponed v%p_0;\n", sig);
      }

      /* At time zero a net has its type default, even if initialization
	 traffic has already reached the underlying filter. Test unscaled
	 simulation time so a finer nonzero slot cannot look like time zero. */
      if (ivl_signal_type(sig) != IVL_SIT_REG) {
	    unsigned done = local_count++;
	    fprintf(vvp_out, "    %%vpi_func %u %u \"$simtime\" 64 {0 0 0 0};\n",
		    ivl_file_table_index(ivl_expr_file(operand)),
		    ivl_expr_lineno(operand));
	    fprintf(vvp_out, "    %%cmpi/e 0, 0, 64;\n"
			     "    %%jmp/0xz T_%u.%u, 4;\n", thread_count, done);
	    if (is_real) {
		  fprintf(vvp_out, "    %%pop/real 1;\n"
				   "    %%pushi/real 0, 0;\n");
	    } else {
		  fputs("    %pop/vec4 1;\n", vvp_out);
		  if (ivl_signal_data_type(sig) == IVL_VT_BOOL)
			fprintf(vvp_out, "    %%pushi/vec4 0, 0, %u;\n", width);
		  else
			fprintf(vvp_out, "    %%pushi/vec4 1, 1, 1;\n"
					 "    %%pad/s %u;\n", width);
	    }
	    fprintf(vvp_out, "T_%u.%u;\n", thread_count, done);
      }
      if (!is_real && width != ivl_expr_width(operand))
	    fprintf(vvp_out, ivl_expr_signed(operand) ? "    %%pad/s %u;\n"
						     : "    %%pad/u %u;\n",
		    ivl_expr_width(operand));
}

static void emit_sampled_history(ivl_design_t des)
{
      if (!sampled_count)
	    return;

      ivl_scope_t*roots;
      unsigned nroots;
      ivl_design_roots(des, &roots, &nroots);
      assert(nroots);
      fprintf(vvp_out, "    .scope S_%p;\nT_sampled_history;\n", roots[0]);

      qsort(sampled_signals, sampled_count, sizeof(*sampled_signals),
	    compare_sampled_signals);
      for (size_t idx = 0; idx < sampled_count; ++idx) {
	    ivl_signal_t sig = sampled_signals[idx];
	    if (idx && sig == sampled_signals[idx - 1])
		  continue;
	    fprintf(vvp_out, ivl_signal_dimensions(sig) ? "    %%hist/on/av v%p;\n"
							: "    %%hist/on v%p_0;\n",
		    sig);
      }
      fputs("    %end;\n    .thread T_sampled_history, $init;\n", vvp_out);
      free(sampled_signals);
      sampled_signals = NULL;
      sampled_count = sampled_capacity = 0;
}

static int finish_design_output(ivl_design_t des, int rc)
{
      unsigned size;
      unsigned idx;
      const char*path = ivl_design_flag(des, "-o");

      emit_deferred_array_decls();
      emit_vartypes();

        /* Emit no-op TD stubs for referenced labels that were not
           materialized as function/task definitions. */
      emit_td_stub_definitions();

        /* Union resolvers for user-defined nettypes joined by tran
           switches (IEEE 1800 4.9.5); every island and endpoint port
           label is known only after the whole design was drawn. */
      draw_island_union_resolvers();

        /* Run after declaration initializer threads and before user code.
           The first write in slot zero then snapshots the declared default. */
      emit_sampled_history(des);

        /* DPI export (35.5): emit the runtime :export_dpi directives now
           that every TD_ label and port net has been drawn, and write the
           companion C stub file the DPI object links against. */
      emit_dpi_export_directives();
      emit_dpi_export_stub_file(path);

        /* Dump the file name table. */
      size = ivl_file_table_size();
      fprintf(vvp_out, "# The file index is used to find the file name in "
                       "the following table.\n:file_names %u;\n", size);
      for (idx = 0; idx < size; idx++) {
	    fprintf(vvp_out, "    \"%s\";\n", ivl_file_table_item(idx));
      }

      fclose(vvp_out);
      vvp_out = 0;
      EOC_cleanup_drivers();

      return rc + vvp_errors;
}

int target_design(ivl_design_t des)
{
      int rc = begin_design_output(des);
      if (rc != 0)
            return rc;

      rc = draw_processes(des);
      return finish_design_output(des, rc);
}

DLLEXPORT int target_design_begin(ivl_design_t des)
{
      int rc;

      if (incremental_design_active) {
            fprintf(stderr,
                    "vvp.tgt error: streaming process emission is already active.\n");
            return -1;
      }

      rc = begin_design_output(des);
      if (rc != 0)
            return rc;

      incremental_design_active = 1;
      return 0;
}

DLLEXPORT int target_process(ivl_process_t net)
{
      if (!incremental_design_active || !vvp_out || !net) {
            fprintf(stderr,
                    "vvp.tgt error: process callback outside a streaming design.\n");
            return -1;
      }

      return draw_process(net, 0);
}

DLLEXPORT int target_design_end(ivl_design_t des)
{
      if (!incremental_design_active || !vvp_out || des != saved_design) {
            fprintf(stderr,
                    "vvp.tgt error: design-end callback outside a streaming design.\n");
            return -1;
      }

      incremental_design_active = 0;
      return finish_design_output(des, 0);
}


const char* target_query(const char*key)
{
      if (strcmp(key,"version") == 0)
	    return version_string;

      if (strcmp(key,"stream_processes") == 0)
            return "true";

      if (strcmp(key,"order_processes") == 0)
            return "true";

      return 0;
}
