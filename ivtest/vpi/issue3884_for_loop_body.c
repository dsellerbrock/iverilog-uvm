/*
 * Issue #3884 (IEEE 1800-2017 37.72, 1800-2023 37.74): a source for loop has
 * a one-to-one vpiStmt body relationship.  A declaring for scope exposes its
 * local variable and returns the same body object.  Generated foreach and
 * array-copy loops report no source body.
 */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;

static void fail(const char *message)
{
      vpi_printf("FAIL issue3884 %s\n", message);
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

static void find_loop_statements(vpiHandle parent, int type,
                                 vpiHandle *found, unsigned max,
                                 unsigned *count)
{
      vpiHandle kids[64];
      unsigned n, idx;
      if (vpi_get(vpiType, parent) == type && *count < max)
            found[(*count)++] = parent;
      n = collect_children(parent, kids, sizeof kids / sizeof kids[0]);
      for (idx = 0; idx < n; idx += 1)
            find_loop_statements(kids[idx], type, found, max, count);
}

static int same_handle(vpiHandle a, vpiHandle b)
{
      return a && b && vpi_compare_objects(a, b);
}

static void check_omitted(void)
{
      vpiHandle task = vpi_handle_by_name("top.omitted", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle loops[8], kids[8], body, body_kids[8];
      unsigned nloop = 0, nchild, nbody;

      if (!root) {
            fail("no omitted task statement tree");
            return;
      }
      find_loop_statements(root, vpiFor, loops,
                           sizeof loops / sizeof loops[0], &nloop);
      if (nloop != 1) {
            vpi_printf("FAIL issue3884 omitted for count=%u\n", nloop);
            failures = 1;
            return;
      }
      body = vpi_handle(vpiStmt, loops[0]);
      nchild = collect_children(loops[0], kids,
                                sizeof kids / sizeof kids[0]);
      if (!body)
            fail("omitted for body is null");
      else if (!same_handle(body, nchild == 1 ? kids[0] : 0))
            fail("omitted for body is not its existing child");
      else if (vpi_get(vpiType, body) != vpiBegin)
            fail("omitted for body has the wrong type");
      else {
            nbody = collect_children(body, body_kids,
                                     sizeof body_kids / sizeof body_kids[0]);
            if (nbody != 3)
                  fail("omitted for body does not have three statements");
            else if (vpi_get(vpiType, body_kids[0]) != vpiAssignment
                     || vpi_get(vpiType, body_kids[1]) != vpiAssignment
                     || vpi_get(vpiType, body_kids[2]) != vpiIf)
                  fail("omitted for body statements are out of order");
      }
}

static void check_declaring(void)
{
      vpiHandle task = vpi_handle_by_name("top.declaring", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle loops[8], kids[8], body, body_kids[8];
      vpiHandle scopes, scope, target_scope = 0, vars, var;
      unsigned nloop = 0, nchild, nbody;

      if (!root) {
            fail("no declaring task statement tree");
            return;
      }
      find_loop_statements(root, vpiFor, loops,
                           sizeof loops / sizeof loops[0], &nloop);
      if (nloop != 1) {
            vpi_printf("FAIL issue3884 declaring for count=%u\n", nloop);
            failures = 1;
            return;
      }
      body = vpi_handle(vpiStmt, loops[0]);
      nchild = collect_children(loops[0], kids,
                                sizeof kids / sizeof kids[0]);
      if (nchild != 3)
            fail("declaring for does not have init/body/increment children");
      else if (!body || !same_handle(body, kids[1]))
            fail("declaring for body is not its existing middle child");
      else if (vpi_handle(vpiStmt, kids[0])
               || vpi_handle(vpiStmt, kids[2]))
            fail("declaring for header statement reported a source body");
      else if (vpi_get(vpiType, body) != vpiBegin)
            fail("declaring for body has the wrong type");
      else {
            nbody = collect_children(body, body_kids,
                                     sizeof body_kids / sizeof body_kids[0]);
            if (nbody != 2
                || vpi_get(vpiType, body_kids[0]) != vpiAssignment
                || vpi_get(vpiType, body_kids[1]) != vpiAssignment)
                  fail("declaring for body does not have two ordered statements");
      }

      scopes = vpi_iterate(vpiInternalScope, task);
      while (scopes && (scope = vpi_scan(scopes))) {
            if (vpi_get(vpiType, scope) != vpiFor)
                  continue;
            vars = vpi_iterate(vpiVariables, scope);
            while (vars && (var = vpi_scan(vars))) {
                  const char *name = vpi_get_str(vpiName, var);
                  if (name && strcmp(name, "i") == 0
                      && vpi_handle(vpiScope, var) == scope) {
                        target_scope = scope;
                        break;
                  }
            }
      }
      if (!target_scope)
            fail("declaring for scope with local variable i not found");
      else if (vpi_get(vpiLocalVarDecls, target_scope) != 1)
            fail("declaring for scope does not report local declarations");
      else if (!body || !same_handle(vpi_handle(vpiStmt, target_scope), body))
            fail("declaring for scope does not return the for body");
}

static void check_generated(void)
{
      vpiHandle task = vpi_handle_by_name("top.generated", 0);
      vpiHandle root = task ? vpi_handle(vpiStmt, task) : 0;
      vpiHandle loops[16];
      unsigned nloop = 0, idx;

      if (!root) {
            fail("no generated task statement tree");
            return;
      }
      find_loop_statements(root, vpiFor, loops,
                           sizeof loops / sizeof loops[0], &nloop);
      for (idx = 0; idx < nloop; idx += 1)
            if (vpi_handle(vpiStmt, loops[idx]))
                  fail("generated loop reported a source body");
}

static PLI_INT32 check_all(ICARUS_VPI_CONST PLI_BYTE8 *user)
{
      (void)user;
      check_omitted();
      check_declaring();
      check_generated();
      vpi_printf(failures ? "FAIL issue3884 total=%d\n" : "PASSED\n", failures);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_issue3884";
      tf.calltf = check_all;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      register_probe,
      0
};
