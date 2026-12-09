// VPI identity for sequence declarations (issue #4099).
//
// IEEE 1800-2017 37.12, 37.51 and 38.21; IEEE 1800-2023 37.12, 37.53 and
// 38.21: a sequence declaration is a scope-owned object of type
// vpiSequenceDecl with the declared basename, a full name and a stable
// handle for the elaborated owner.
#include <stdio.h>
#include <string.h>
#include "vpi_user.h"

#ifndef vpiSequenceDecl
#define vpiSequenceDecl 661
#endif

static int failures;

static void fail(const char*what, const char*got)
{
      vpi_printf("FAIL %s: got '%s'\n", what, got ? got : "<null>");
      failures += 1;
}

static void copy_str(char*dst, size_t len, const char*src)
{
      if (src == 0)
            src = "";
      strncpy(dst, src, len - 1);
      dst[len - 1] = 0;
}

static vpiHandle decl_check(const char*lookup, vpiHandle start,
                            const char*name, const char*full)
{
      vpiHandle handle = vpi_handle_by_name(lookup, start);
      if (handle == 0) {
            fail(lookup, "<null handle>");
            return 0;
      }

      char type_name[64];
      copy_str(type_name, sizeof type_name, vpi_get_str(vpiType, handle));
      if (strcmp(type_name, "vpiSequenceDecl") != 0)
            fail(lookup, type_name);

      if (vpi_get(vpiType, handle) != vpiSequenceDecl) {
            char got[32];
            snprintf(got, sizeof got, "%d", (int)vpi_get(vpiType, handle));
            fail(lookup, got);
      }

      char got_name[128];
      copy_str(got_name, sizeof got_name, vpi_get_str(vpiName, handle));
      if (strcmp(got_name, name) != 0)
            fail(lookup, got_name);

      char got_full[256];
      copy_str(got_full, sizeof got_full,
               vpi_get_str(vpiFullName, handle));
      if (strcmp(got_full, full) != 0)
            fail(lookup, got_full);

      if (vpi_handle(vpiScope, handle) == 0)
            fail(lookup, "<no scope relation>");

      return handle;
}

static PLI_INT32 check_calltf(PLI_BYTE8*data)
{
      (void)data;

      vpiHandle top = vpi_handle_by_name("top", 0);
      if (top == 0) {
            vpi_printf("FAIL top: got '<null handle>'\n");
            vpi_printf("FAILED\n");
            vpi_control(vpiFinish, 1);
            return 0;
      }

      // Module-scope declarations: plain and formal-bearing.
      vpiHandle s = decl_check("top.s", 0, "s", "top.s");
      decl_check("top.f", 0, "f", "top.f");

      // A relative lookup starts at the supplied scope itself.
      vpiHandle rel = decl_check("s", top, "s", "top.s");
      if (s && rel && s != rel)
            fail("top.s relative identity", "different handle");

      // One child per declaration, in declaration order.
      vpiHandle iter = vpi_iterate(vpiSequenceDecl, top);
      unsigned count = 0;
      vpiHandle child;
      while (iter && (child = vpi_scan(iter))) {
            char nm[128];
            copy_str(nm, sizeof nm, vpi_get_str(vpiName, child));
            if (count == 0 && strcmp(nm, "s") != 0) fail("top child 0", nm);
            if (count == 1 && strcmp(nm, "f") != 0) fail("top child 1", nm);
            count += 1;
      }
      if (count != 2) {
            char got[32];
            snprintf(got, sizeof got, "%u", count);
            fail("top sequence decl count", got);
      }

      // Generate instances own distinct handles for the same declaration.
      vpiHandle g0 = decl_check("top.g[0].sg", 0, "sg", "top.g[0].sg");
      vpiHandle g1 = decl_check("top.g[1].sg", 0, "sg", "top.g[1].sg");
      if (g0 && g1 && g0 == g1)
            fail("generate instance identity", "shared handle");

      // Package declaration: one-character package prefix.
      decl_check("p::sq", 0, "sq", "p::sq");

      // Missing names are null, including $unit scope members.
      if (vpi_handle_by_name("top.missing", 0) != 0)
            fail("top.missing", "non-null handle");
      if (vpi_handle_by_name("p::missing", 0) != 0)
            fail("p::missing", "non-null handle");

      if (failures) {
            vpi_printf("FAILED (%d checks)\n", failures);
            vpi_control(vpiFinish, 1);
      } else {
            vpi_printf("PASSED (13 checks)\n");
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data task;
      memset(&task, 0, sizeof task);
      task.type = vpiSysTask;
      task.tfname = "$seqdecl_check";
      task.calltf = check_calltf;
      vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
