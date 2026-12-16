/*
 * Issue #3885 (IEEE 1800-2017 37.66, 1800-2023 37.68): a standalone delay
 * control has a one-to-one vpiStmt body relationship.  An intra-assignment
 * delay has a generated executable child but a null body relationship.
 */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;

static void fail(const char *message)
{
      vpi_printf("FAIL issue3885 %s\n", message);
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

static void find_delays(vpiHandle parent, vpiHandle *delays, unsigned max,
                        unsigned *count)
{
      vpiHandle kids[64];
      unsigned n, idx;
      n = collect_children(parent, kids, sizeof kids / sizeof kids[0]);
      for (idx = 0; idx < n; idx += 1) {
            if (vpi_get(vpiType, kids[idx]) == vpiDelayControl) {
                  if (*count < max) delays[(*count)++] = kids[idx];
            }
            find_delays(kids[idx], delays, max, count);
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
      vpiHandle delays[16], kids[16], body;
      unsigned ndelay = 0, nchild;

      if (!root) {
            fail("no work task statement tree");
            return;
      }
      find_delays(root, delays, sizeof delays / sizeof delays[0], &ndelay);
      if (ndelay != 3) {
            fail("work does not have three source delay controls");
            return;
      }

      /* #1 a = 1; */
      body = vpi_handle(vpiStmt, delays[0]);
      nchild = collect_children(delays[0], kids, sizeof kids / sizeof kids[0]);
      if (!body || !same_handle(body, kids[0] && nchild == 1 ? kids[0] : 0))
            fail("#1 assignment body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiAssignment)
            fail("#1 assignment body has the wrong type");

      /* #(delay_var) begin ... end */
      body = vpi_handle(vpiStmt, delays[1]);
      nchild = collect_children(delays[1], kids, sizeof kids / sizeof kids[0]);
      if (!body || !same_handle(body, nchild == 1 ? kids[0] : 0))
            fail("runtime delay body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiBegin)
            fail("runtime delay body has the wrong type");
      else {
            vpiHandle block_kids[16];
            unsigned nb = collect_children(body, block_kids,
                                           sizeof block_kids / sizeof block_kids[0]);
            if (nb != 3)
                  fail("runtime delay block body does not have three statements");
      }

      /* #4; has no source body. */
      body = vpi_handle(vpiStmt, delays[2]);
      nchild = collect_children(delays[2], kids, sizeof kids / sizeof kids[0]);
      if (body)
            fail("empty delay control reported a body");
      if (nchild != 0)
            fail("empty delay control reported a visible child");
}

static void check_intra(void)
{
      vpiHandle task = vpi_handle_by_name("top.work_intra", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle delays[16], kids[16], body;
      unsigned ndelay = 0, nchild;

      if (!root) {
            fail("no work_intra task statement tree");
            return;
      }
      find_delays(root, delays, sizeof delays / sizeof delays[0], &ndelay);
      if (ndelay != 1) {
            fail("work_intra does not have one generated delay control");
            return;
      }
      body = vpi_handle(vpiStmt, delays[0]);
      nchild = collect_children(delays[0], kids, sizeof kids / sizeof kids[0]);
      if (body)
            fail("intra-assignment delay reported a source body");
      if (nchild != 1
          || vpi_get(vpiType, kids[0]) != vpiAssignment)
            fail("intra-assignment delay does not retain its generated child");
}

static PLI_INT32 check_all(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
      (void)user;
      check_work();
      check_intra();
      vpi_printf(failures ? "FAIL issue3885 total=%d\n" : "PASSED\n", failures);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_issue3885";
      tf.calltf = check_all;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      register_probe,
      0
};
