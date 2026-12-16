/*
 * Issue #3887 (IEEE 1800-2017 37.63, 1800-2023 37.65): compound source event
 * controls expose vpiEventControl with their original body, while compound
 * intra-assignment lowering keeps a null body relation.
 */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;

static void fail(const char *message)
{
      vpi_printf("FAIL issue3887 %s\n", message);
      failures = 1;
}

static unsigned collect_children(vpiHandle parent, vpiHandle *kids,
                                 unsigned max)
{
      vpiHandle iter = vpi_iterate(vpiStmt, parent);
      vpiHandle stmt;
      unsigned n = 0;
      while (iter && n < max && (stmt = vpi_scan(iter)))
            kids[n++] = stmt;
      return n;
}

static void find_events(vpiHandle parent, vpiHandle *events, unsigned max,
                        unsigned *count, int source_only)
{
      vpiHandle kids[64];
      unsigned n, idx;
      if (parent && vpi_get(vpiType, parent) == vpiEventControl
          && (!source_only || vpi_handle(vpiStmt, parent))) {
            if (*count < max) events[(*count)++] = parent;
      }
      n = collect_children(parent, kids, sizeof kids / sizeof kids[0]);
      for (idx = 0; idx < n; idx += 1)
            find_events(kids[idx], events, max, count, source_only);
}

static int same_handle(vpiHandle a, vpiHandle b)
{
      return a && b && vpi_compare_objects(a, b);
}

static int child_is_body(vpiHandle parent, vpiHandle body)
{
      vpiHandle kids[64];
      unsigned n = collect_children(parent, kids, sizeof kids / sizeof kids[0]);
      unsigned idx;
      for (idx = 0; idx < n; idx += 1)
            if (same_handle(kids[idx], body))
                  return 1;
      return 0;
}

static vpiHandle check_source_wrapper(const char *task_name,
                                      const char *label,
                                      unsigned expected_children)
{
      char name[256];
      vpiHandle task, root, events[16], body, body_kids[8];
      unsigned nevent = 0, nbody;
      snprintf(name, sizeof name, "top.%s", task_name);
      task = vpi_handle_by_name(name, 0);
      root = task ? vpi_handle(vpiStmt, task) : 0;
      if (!root) {
            fail(label);
            return 0;
      }
      find_events(root, events, sizeof events / sizeof events[0],
                  &nevent, 1);
      if (nevent != 1) {
            fail(label);
            return 0;
      }
      body = vpi_handle(vpiStmt, events[0]);
      if (!body) {
            fail("source wrapper has no body");
            return 0;
      }
      if (!child_is_body(events[0], body))
            fail("source wrapper body is not its existing child");
      if (vpi_get(vpiType, body) != vpiBegin) {
            fail("source wrapper body is not a begin block");
            return events[0];
      }
      nbody = collect_children(body, body_kids,
                               sizeof body_kids / sizeof body_kids[0]);
      if (nbody != expected_children)
            fail("source wrapper body has the wrong child count");
      return events[0];
}

static void check_iff(void)
{
      vpiHandle event = check_source_wrapper("work_iff",
                                             "iff wrapper is not one source event",
                                             2);
      vpiHandle body, kids[8];
      unsigned n;
      if (!event)
            return;
      body = vpi_handle(vpiStmt, event);
      n = collect_children(body, kids, sizeof kids / sizeof kids[0]);
      if (n == 2 && (vpi_get(vpiType, kids[0]) != vpiAssignment
                     || vpi_get(vpiType, kids[1]) != vpiAssignment))
            fail("iff body children are not two assignments");
}

static void check_seq(void)
{
      vpiHandle event = check_source_wrapper("work_seq",
                                             "sequence wrapper is not one source event",
                                             2);
      vpiHandle body, kids[8];
      unsigned n;
      if (!event)
            return;
      body = vpi_handle(vpiStmt, event);
      n = collect_children(body, kids, sizeof kids / sizeof kids[0]);
      if (n == 2 && (vpi_get(vpiType, kids[0]) != vpiAssignment
                     || vpi_get(vpiType, kids[1]) != vpiAssignment))
            fail("sequence body children are not two assignments");
}

static void check_star(void)
{
      vpiHandle event = check_source_wrapper("work_star",
                                             "star wrapper is not one source event",
                                             2);
      vpiHandle body, kids[8];
      unsigned n;
      if (!event)
            return;
      body = vpi_handle(vpiStmt, event);
      n = collect_children(body, kids, sizeof kids / sizeof kids[0]);
      if (n == 2 && (vpi_get(vpiType, kids[0]) != vpiSysTaskCall
                     || vpi_get(vpiType, kids[1]) != vpiSysTaskCall))
            fail("star body children are not the source system tasks");
}

static void check_intra(void)
{
      vpiHandle task = vpi_handle_by_name("top.work_intra", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle events[16];
      unsigned nevent = 0, idx;
      if (!root) {
            fail("no intra-assignment task statement tree");
            return;
      }
      find_events(root, events, sizeof events / sizeof events[0],
                  &nevent, 0);
      if (nevent == 0) {
            fail("intra-assignment has no generated event control");
            return;
      }
      for (idx = 0; idx < nevent; idx += 1)
            if (vpi_handle(vpiStmt, events[idx]))
                  fail("compound intra-assignment exposed a body relation");
}

static PLI_INT32 check_all(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
      (void)user;
      check_iff();
      check_seq();
      check_star();
      check_intra();
      vpi_printf(failures ? "FAIL issue3887 total=%d\n" : "PASSED\n", failures);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_issue3887";
      tf.calltf = check_all;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      register_probe,
      0
};
