/*
 * Issue #3886 (IEEE 1800-2017 37.63, 1800-2023 37.65): a standalone event
 * control has a one-to-one vpiStmt body relationship.  An intra-assignment
 * event control has a generated executable child but a null body relation.
 */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;

static void fail(const char *message)
{
      vpi_printf("FAIL issue3886 %s\n", message);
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
                        unsigned *count)
{
      vpiHandle kids[64];
      unsigned n, idx;
      n = collect_children(parent, kids, sizeof kids / sizeof kids[0]);
      for (idx = 0; idx < n; idx += 1) {
            if (vpi_get(vpiType, kids[idx]) == vpiEventControl) {
                  if (*count < max) events[(*count)++] = kids[idx];
            }
            find_events(kids[idx], events, max, count);
      }
}

static int same_handle(vpiHandle a, vpiHandle b)
{
      return a && b && vpi_compare_objects(a, b);
}

static void check_work(void)
{
      vpiHandle task = vpi_handle_by_name("top.work", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle events[16], kids[16], body;
      unsigned nevent = 0, nchild;

      if (!root) {
            fail("no work task statement tree");
            return;
      }
      find_events(root, events, sizeof events / sizeof events[0], &nevent);
      if (nevent != 4) {
            fail("work does not have four source event controls");
            return;
      }

      /* @(posedge clk) a = 1; */
      body = vpi_handle(vpiStmt, events[0]);
      nchild = collect_children(events[0], kids, sizeof kids / sizeof kids[0]);
      if (!body || !same_handle(body, nchild == 1 ? kids[0] : 0))
            fail("posedge event body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiAssignment)
            fail("posedge event body has the wrong type");

      /* @(ev) begin ... end */
      body = vpi_handle(vpiStmt, events[1]);
      nchild = collect_children(events[1], kids, sizeof kids / sizeof kids[0]);
      if (!body || !same_handle(body, nchild == 1 ? kids[0] : 0))
            fail("named-event body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiBegin)
            fail("named-event body has the wrong type");
      else {
            vpiHandle block_kids[16];
            unsigned nb = collect_children(body, block_kids,
                                           sizeof block_kids / sizeof block_kids[0]);
            if (nb != 3)
                  fail("named-event block body does not have three statements");
      }

      /* @(posedge clk); explicit null statement. */
      body = vpi_handle(vpiStmt, events[2]);
      nchild = collect_children(events[2], kids, sizeof kids / sizeof kids[0]);
      if (!body)
            fail("null event body is null");
      else if (!same_handle(body, nchild == 1 ? kids[0] : 0))
            fail("null event body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiNullStmt)
            fail("null event body has the wrong type");

      /* @(ev_arr[idx]) d = 3; */
      body = vpi_handle(vpiStmt, events[3]);
      nchild = collect_children(events[3], kids, sizeof kids / sizeof kids[0]);
      if (!body || !same_handle(body, nchild == 1 ? kids[0] : 0))
            fail("event-array body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiAssignment)
            fail("event-array body has the wrong type");
}

static void check_intra(void)
{
      vpiHandle task = vpi_handle_by_name("top.work_intra", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle events[16], kids[16], body;
      unsigned nevent = 0, nchild;

      if (!root) {
            fail("no work_intra task statement tree");
            return;
      }
      find_events(root, events, sizeof events / sizeof events[0], &nevent);
      if (nevent != 1) {
            fail("work_intra does not have one generated event control");
            return;
      }
      body = vpi_handle(vpiStmt, events[0]);
      nchild = collect_children(events[0], kids, sizeof kids / sizeof kids[0]);
      if (body)
            fail("intra-assignment event control reported a source body");
      if (nchild != 1
          || vpi_get(vpiType, kids[0]) != vpiAssignment)
            fail("intra-assignment event control does not retain its generated child");
}

static PLI_INT32 check_all(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
      (void)user;
      check_work();
      check_intra();
      vpi_printf(failures ? "FAIL issue3886 total=%d\n" : "PASSED\n", failures);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_issue3886";
      tf.calltf = check_all;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      register_probe,
      0
};
