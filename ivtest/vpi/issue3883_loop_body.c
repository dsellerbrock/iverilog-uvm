/*
 * Issue #3883 (IEEE 1800-2017 37.64/37.68/37.73, 1800-2023 37.66/37.70/37.75):
 * a repeat, forever, while or do-while statement has a one-to-one vpiStmt
 * relationship to its source body, and a statement without a source body
 * reports none.
 */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;
static int seen_repeat, seen_while, seen_do_while, seen_forever;

static void fail(const char *message)
{
      vpi_printf("FAIL issue3883 %s\n", message);
      failures = 1;
}

static int expected_body_type(int type)
{
      switch (type) {
	  case vpiRepeat:
	  case vpiForever:
	    return vpiAssignment;
	  case vpiWhile:
	  case vpiDoWhile:
	    return vpiBegin;
	  default:
	    return -1;
      }
}

/* One pass over the statement tree: iterating the same node again after a
   scan has exhausted its iterator is not safe in this runtime. */
static void walk(vpiHandle parent)
{
      vpiHandle kids[64];
      vpiHandle iter, stmt, body;
      unsigned n = 0, idx;
      int type, want;

      iter = vpi_iterate(vpiStmt, parent);
      while (iter && n < sizeof kids / sizeof kids[0]
	     && (stmt = vpi_scan(iter)))
	    kids[n++] = stmt;

      for (idx = 0; idx < n; idx += 1) {
	    type = vpi_get(vpiType, kids[idx]);
	    want = expected_body_type(type);
	    if (want < 0) {
		  if (type == vpiAssignment && vpi_handle(vpiStmt, kids[idx]))
			fail("assignment reported a source body");
		  walk(kids[idx]);
		  continue;
	    }
	    body = vpi_handle(vpiStmt, kids[idx]);
	    if (!body)
		  fail("loop body is null");
	    else if (vpi_get(vpiType, body) != want)
		  fail("loop body has the wrong statement type");
	    else if (type == vpiRepeat)
		  ++seen_repeat;
	    else if (type == vpiWhile)
		  ++seen_while;
	    else if (type == vpiDoWhile)
		  ++seen_do_while;
	    else
		  ++seen_forever;
	    walk(kids[idx]);
      }
}

static PLI_INT32 check_all(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
      vpiHandle task = vpi_handle_by_name("top.work", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      (void)user;

      if (!root) {
	    fail("no task statement tree");
	    return 0;
      }
      walk(root);

      if (seen_repeat != 1 || seen_while != 1 || seen_do_while != 1
	  || seen_forever != 1)
	    fail("not every loop kind reported its body");

      vpi_printf(failures ? "FAIL issue3883 total=%d\n" : "PASS\n", failures);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_issue3883";
      tf.calltf = check_all;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      register_probe,
      0
};
