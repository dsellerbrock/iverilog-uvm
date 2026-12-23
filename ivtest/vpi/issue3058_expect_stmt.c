#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

/* Issue #3058: the VPI statement tree must expose a procedural `expect'
   as vpiExpectStmt with only its source action children and no lowered
   implementation children, while sibling and plain nested blocks keep
   their normal types. */
static PLI_INT32 probe_calltf(PLI_BYTE8 *user_data)
{
      vpiHandle task, root, iter, expect, after, plain, inner;
      int ok = 1;
      int expect_type = 0;
      int hidden = 0;
      int after_type = 0;
      int plain_type = 0;
      int action_children = 0;
      (void)user_data;

      task = vpi_handle_by_name("top.inspect_me", NULL);
      root = task ? vpi_handle(vpiStmt, task) : NULL;
      if (!root || vpi_get(vpiType, root) != vpiBegin) ok = 0;

      iter = root ? vpi_iterate(vpiStmt, root) : NULL;
      expect = iter ? vpi_scan(iter) : NULL;
      if (!expect) {
            ok = 0;
      } else {
            expect_type = vpi_get(vpiType, expect);
            if (expect_type != vpiExpectStmt) ok = 0;
            inner = vpi_iterate(vpiStmt, expect);
            while (inner && (after = vpi_scan(inner))) {
                  action_children += 1;
                  if (vpi_get(vpiType, after) != vpiSysTaskCall
                      || !vpi_get_str(vpiName, after)
                      || strcmp(vpi_get_str(vpiName, after), "$display") != 0)
                        ok = 0;
            }
            hidden = action_children != 2;
            if (hidden) ok = 0;
            after = NULL;
      }

      after = iter ? vpi_scan(iter) : NULL;
      if (!after
          || vpi_get(vpiType, after) != vpiSysTaskCall
          || !vpi_get_str(vpiName, after)
          || strcmp(vpi_get_str(vpiName, after), "$display") != 0)
            ok = 0;
      else
            after_type = vpi_get(vpiType, after);

      plain = iter ? vpi_scan(iter) : NULL;
      if (!plain || vpi_get(vpiType, plain) != vpiBegin) {
            ok = 0;
      } else {
            plain_type = vpi_get(vpiType, plain);
            /* A plain begin block keeps its children visible. */
            inner = vpi_iterate(vpiStmt, plain);
            if (!inner) ok = 0;
            else vpi_free_object(inner);
      }
      /* A fourth statement would mean the lowered expect body leaked. */
      if (iter && vpi_scan(iter)) ok = 0;

      vpi_printf("ISSUE3058 expect=%d hidden=%d after=%d plain=%d %s\n",
                 expect_type, hidden, after_type, plain_type,
                 ok ? "PASSED" : "FAILED");
      if (ok) vpi_printf("PASSED\n");
      if (task) vpi_free_object(task);
      if (root) vpi_free_object(root);
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data data = { vpiSysTask, 0, "$probe", probe_calltf,
                                0, 0, 0 };
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
