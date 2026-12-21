// VPI identity for sequence declarations inside named clocking blocks
// (issue #4100). IEEE 1800-2017 14.3, 37.46, 37.51, 38.21 and
// 1800-2023 37.48, 37.53, 38.21.
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

#ifndef vpiClockingBlock
#define vpiClockingBlock 650
#endif
#ifndef vpiSequenceDecl
#define vpiSequenceDecl 661
#endif

static int failures;

static void fail(const char*what, const char*detail)
{
      vpi_printf("FAIL %s: got '%s'\n", what, detail ? detail : "<null>");
      failures += 1;
}

static void copy_str(char*dst, size_t len, const char*src)
{
      if (src == 0) src = "";
      strncpy(dst, src, len - 1);
      dst[len - 1] = 0;
}

static vpiHandle lookup(const char*name, vpiHandle start)
{
      return vpi_handle_by_name((PLI_BYTE8*)name, start);
}

static vpiHandle decl_check(const char*path, vpiHandle start,
                            const char*basename, const char*full)
{
      vpiHandle handle = lookup(path, start);
      if (handle == 0) {
            fail(path, "<null handle>");
            return 0;
      }
      char type_name[64];
      copy_str(type_name, sizeof type_name, vpi_get_str(vpiType, handle));
      if (strcmp(type_name, "vpiSequenceDecl") != 0)
            fail(path, type_name);
      if (vpi_get(vpiType, handle) != vpiSequenceDecl) {
            char got[32];
            snprintf(got, sizeof got, "%d", (int)vpi_get(vpiType, handle));
            fail(path, got);
      }
      char got_name[128];
      copy_str(got_name, sizeof got_name, vpi_get_str(vpiName, handle));
      if (strcmp(got_name, basename) != 0)
            fail(path, got_name);
      char got_full[256];
      copy_str(got_full, sizeof got_full, vpi_get_str(vpiFullName, handle));
      if (strcmp(got_full, full) != 0)
            fail(path, got_full);
      if (vpi_handle(vpiParent, handle) == 0)
            fail(path, "<no parent relation>");
      if (vpi_handle(vpiScope, handle) == 0)
            fail(path, "<no scope relation>");
      return handle;
}

static vpiHandle find_block(vpiHandle scope, const char*name)
{
      vpiHandle iter = vpi_iterate(vpiClockingBlock, scope);
      vpiHandle item;
      while (iter && (item = vpi_scan(iter))) {
            const char*nm = vpi_get_str(vpiName, item);
            if (strcmp(nm ? nm : "", name) == 0) {
                  vpi_free_object(iter);
                  return item;
            }
      }
      return 0;
}

static PLI_INT32 check_all(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle i1 = lookup("issue4100_clocking_sequences.i1", 0);
      vpiHandle i1_cb = lookup("issue4100_clocking_sequences.i1.cb", 0);
      vpiHandle i2_cb = lookup("issue4100_clocking_sequences.i2.cb", 0);
      vpiHandle g_cb = lookup("issue4100_clocking_sequences.g.gcb", 0);
      if (!i1) fail("i1", "<null>");
      if (!i1_cb) fail("i1.cb", "<null>");
      if (!i2_cb) fail("i2.cb", "<null>");
      if (!g_cb) fail("g.gcb", "<null>");

      vpiHandle s1 = decl_check("issue4100_clocking_sequences.i1.cb.member",
                                0, "member",
                                "issue4100_clocking_sequences.i1.cb.member");
      vpiHandle s2 = decl_check("issue4100_clocking_sequences.i2.cb.member",
                                0, "member",
                                "issue4100_clocking_sequences.i2.cb.member");
      if (s1 && s2 && vpi_compare_objects(s1, s2))
            fail("distinct interface instances", "shared handle");
      if (s1 && i1_cb) {
            vpiHandle parent = vpi_handle(vpiParent, s1);
            if (!parent || !vpi_compare_objects(parent, i1_cb))
                  fail("i1.cb.member parent", "not the clocking block");
      }

      vpiHandle rel = decl_check("member", i1_cb, "member",
                                 "issue4100_clocking_sequences.i1.cb.member");
      if (s1 && rel && !vpi_compare_objects(s1, rel))
            fail("relative identity", "different handle");

      if (i1_cb) {
            vpiHandle iter = vpi_iterate(vpiSequenceDecl, i1_cb);
            vpiHandle item;
            unsigned count = 0;
            while (iter && (item = vpi_scan(iter))) {
                  count += 1;
                  if (count == 1 && s1
                      && !vpi_compare_objects(item, s1))
                        fail("cb iteration identity", "different handle");
                  const char*nm = vpi_get_str(vpiName, item);
                  if (!nm || strcmp(nm, "member") != 0)
                        fail("cb iteration name", nm ? nm : "<null>");
            }
            if (count != 1) {
                  char got[32];
                  snprintf(got, sizeof got, "%u", count);
                  fail("cb sequence count", got);
            }
      }

      vpiHandle outer = decl_check("issue4100_clocking_sequences.i1.member",
                                   0, "member",
                                   "issue4100_clocking_sequences.i1.member");
      if (s1 && outer && vpi_compare_objects(s1, outer))
            fail("enclosing namespace", "shared handle");
      if (i1) {
            vpiHandle iter = vpi_iterate(vpiSequenceDecl, i1);
            vpiHandle item;
            unsigned count = 0;
            while (iter && (item = vpi_scan(iter))) {
                  count += 1;
                  if (outer && !vpi_compare_objects(item, outer))
                        fail("scope iteration identity", "different handle");
            }
            if (count != 1) {
                  char got[32];
                  snprintf(got, sizeof got, "%u", count);
                  fail("scope sequence count", got);
            }
      }

      vpiHandle gseq = decl_check(
            "issue4100_clocking_sequences.g.gcb.gseq", 0, "gseq",
            "issue4100_clocking_sequences.g.gcb.gseq");
      if (gseq && g_cb) {
            vpiHandle parent = vpi_handle(vpiParent, gseq);
            if (!parent || !vpi_compare_objects(parent, g_cb))
                  fail("g.gcb.gseq parent", "not the clocking block");
      }
      if (lookup("issue4100_clocking_sequences.g.gseq", 0))
            fail("generated scope leak", "clocking sequence visible");
      if (lookup("issue4100_clocking_sequences.dead.dcb.dseq", 0))
            fail("inactive generate arm", "unexpected sequence");

      if (i1) {
            vpiHandle anon = find_block(i1, "");
            if (!anon)
                  fail("anonymous block", "missing");
            else {
                  vpiHandle iter = vpi_iterate(vpiSequenceDecl, anon);
                  vpiHandle item = iter ? vpi_scan(iter) : 0;
                  if (!item)
                        fail("anonymous sequence child", "missing");
                  else {
                        const char*nm = vpi_get_str(vpiName, item);
                        if (!nm || strcmp(nm, "hidden") != 0)
                              fail("anonymous sequence child", "wrong name");
                  }
                  if (iter && vpi_scan(iter))
                        fail("anonymous sequence children", "extra child");
                  if (lookup("hidden", anon))
                        fail("anonymous relative lookup", "exposed hidden");
            }
      }

      if (lookup("issue4100_clocking_sequences.i1.hidden", 0))
            fail("enclosing scope leak", "hidden sequence exposed");
      if (lookup("issue4100_clocking_sequences.i1.$default_clocking", 0))
            fail("internal clocking key", "internal block exposed");
      if (lookup("issue4100_clocking_sequences.i1.$default_clocking.hidden", 0))
            fail("internal key sequence", "hidden sequence exposed");
      if (lookup("issue4100_clocking_sequences.i1.cb.hidden", 0))
            fail("wrong clocking member", "hidden sequence exposed");
      if (lookup("issue4100_clocking_sequences.i1.missing", 0))
            fail("missing member", "unexpected handle");
      if (lookup("issue4100_clocking_sequences.i1.cb.missing", 0))
            fail("missing clocking member", "unexpected handle");

      if (failures) {
            vpi_printf("FAILED (%d checks)\n", failures);
            vpi_control(vpiFinish, 1);
      } else {
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void register_tasks(void)
{
      s_vpi_systf_data task;
      memset(&task, 0, sizeof task);
      task.type = vpiSysTask;
      task.tfname = "$seqclk_check";
      task.calltf = check_all;
      vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = { register_tasks, 0 };
