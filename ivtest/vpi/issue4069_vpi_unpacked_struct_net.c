/*
 * IEEE 1800-2017 37.16 details 21/27-30, IEEE 1800-2023 37.16 details
 * 24/30-34 and 37.26: built-in unpacked struct wire VPI aggregate views.
 */
#include <stdio.h>
#include <string.h>
#include <sv_vpi_user.h>

static int failures;
static int call_no;
static const char *module_name = "top";
static const char *field_names[] = {"a", "b", "z", "p", "arr", "inner"};

static void fail(const char *msg, const char *name)
{
      vpi_printf("FAIL phase %d %s: %s\n", call_no, name, msg);
      failures += 1;
}

static void check_name(vpiHandle h, const char *want, const char *ctx)
{
      char *got = vpi_get_str(vpiFullName, h);
      if (!got || strcmp(got, want) != 0) {
            vpi_printf("FAIL phase %d %s fullname got=%s want=%s\n",
                       call_no, ctx, got ? got : "<null>", want);
            failures += 1;
      }
}

static void check_value(vpiHandle h, const char *want, const char *ctx)
{
      s_vpi_value v;
      v.format = vpiHexStrVal;
      vpi_get_value(h, &v);
      if (!v.value.str || strcmp(v.value.str, want) != 0) {
            vpi_printf("FAIL phase %d %s value got=%s want=%s\n",
                       call_no, ctx, v.value.str ? v.value.str : "<null>", want);
            failures += 1;
      }
}

static int error_mentions(const char *text)
{
      s_vpi_error_info info;
      memset(&info, 0, sizeof info);
      if (vpi_chk_error(&info) != vpiError) return 0;
      return info.message && strstr(info.message, text) != 0;
}

static void check_aggregate(vpiHandle h, const char *full,
                            int expect_member_flag, int member_count)
{
      const char **expected_names = expect_member_flag
            ? (const char *[]){"x", "y"} : field_names;
      check_name(h, full, "aggregate");
      if (vpi_get(vpiType, h) != vpiStructNet)
            fail("not vpiStructNet", full);
      if (vpi_get(vpiPacked, h) != 0)
            fail("packed not zero", full);
      if (vpi_get(vpiStructUnionMember, h) != expect_member_flag)
            fail("wrong vpiStructUnionMember", full);
      if (vpi_get(vpiNetType, h) != vpiWire)
            fail("wrong vpiNetType", full);

      vpiHandle it = vpi_iterate(vpiMember, h);
      int idx = 0;
      vpiHandle child;
      while (it && (child = vpi_scan(it))) {
            if (idx >= member_count) {
                  fail("too many members", full);
                  break;
            }
            char *name = vpi_get_str(vpiName, child);
            if (!name || strcmp(name, expected_names[idx]) != 0)
                  fail("wrong member order/name", full);
            if (vpi_handle(vpiParent, child) != h)
                  fail("wrong child parent", full);
            if (vpi_get(vpiStructUnionMember, child) != 1)
                  fail("child not vpiStructUnionMember", full);
            if (!expect_member_flag && idx == 4
                && vpi_get(vpiType, child) != vpiNetArray)
                  fail("arr not vpiNetArray", full);
            if (!expect_member_flag && idx == 5
                && vpi_get(vpiType, child) != vpiStructNet)
                  fail("inner not vpiStructNet", full);
            char want[128];
            snprintf(want, sizeof want, "%s.%s", full, expected_names[idx]);
            check_name(child, want, "member");
            if (vpi_handle_by_name((PLI_BYTE8 *)want, 0) != child)
                  fail("dotted lookup differs from member handle", want);
            idx += 1;
      }
      if (idx != member_count) fail("wrong member count", full);
}

static void check_scope(void)
{
      vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)module_name, 0);
      if (!scope) {
            fail("no module scope", module_name);
            return;
      }
      vpiHandle it = vpi_iterate(vpiNet, scope);
      vpiHandle net;
      int count = 0;
      int saw_driven = 0;
      int saw_unused = 0;
      while (it && (net = vpi_scan(it))) {
            count += 1;
            char *name = vpi_get_str(vpiName, net);
            if (name && strcmp(name, "driven") == 0)
                  saw_driven = 1;
            else if (name && strcmp(name, "unused") == 0)
                  saw_unused = 1;
            else
                  fail("unexpected hidden scope net", name ? name : "<null>");
      }
      if (count != 2 || !saw_driven || !saw_unused)
            fail("scope net enumeration mismatch", module_name);
}

static PLI_INT32 probe(PLI_BYTE8 *ud)
{
      (void)ud;
      call_no += 1;
      check_scope();
      vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)module_name, 0);
      vpiHandle root = vpi_handle_by_name((PLI_BYTE8 *)"top.driven", 0);
      vpiHandle root2 = vpi_handle_by_name((PLI_BYTE8 *)"top.driven", 0);
      if (!root) {
            fail("missing root handle", "driven");
            return 0;
      }
      if (root != root2) fail("root handle not stable", "driven");
      if (vpi_handle_by_name((PLI_BYTE8 *)"driven", scope) != root)
            fail("scope-relative root lookup mismatch", "driven");
      vpiHandle unused = vpi_handle_by_name((PLI_BYTE8 *)"top.unused", 0);
      if (!unused) {
            fail("missing unused root handle", "unused");
            return 0;
      }
      check_aggregate(root, "top.driven", 0, 6);
      check_aggregate(unused, "top.unused", 0, 6);
      vpiHandle unused_a = vpi_handle_by_name(
            (PLI_BYTE8 *)"top.unused.a", 0);
      if (!unused_a) {
            fail("missing unused member handle", "unused.a");
      } else {
            check_value(unused_a, "z", "unused.a");
            if (vpi_handle(vpiParent, unused_a) != unused)
                  fail("wrong unused member parent", "unused.a");
      }

      vpiHandle a = vpi_handle_by_name((PLI_BYTE8 *)"top.driven.a", 0);
      vpiHandle b = vpi_handle_by_name((PLI_BYTE8 *)"top.driven.b", 0);
      vpiHandle z = vpi_handle_by_name((PLI_BYTE8 *)"top.driven.z", 0);
      vpiHandle p = vpi_handle_by_name((PLI_BYTE8 *)"top.driven.p", 0);
      vpiHandle arr = vpi_handle_by_name((PLI_BYTE8 *)"top.driven.arr", 0);
      vpiHandle arr1 = vpi_handle_by_name(
            (PLI_BYTE8 *)"top.driven.arr[1]", 0);
      vpiHandle inner = vpi_handle_by_name(
            (PLI_BYTE8 *)"top.driven.inner", 0);
      vpiHandle x = vpi_handle_by_name(
            (PLI_BYTE8 *)"top.driven.inner.x", 0);
      vpiHandle y = vpi_handle_by_name(
            (PLI_BYTE8 *)"top.driven.inner.y", 0);
      if (!a || !b || !z || !p || !arr || !arr1 || !inner || !x || !y) {
            fail("missing named member handle", "driven");
            return 0;
      }
      if (vpi_handle_by_name((PLI_BYTE8 *)"driven.a", scope) != a)
            fail("scope-relative member lookup mismatch", "driven.a");
      if (vpi_handle_by_name((PLI_BYTE8 *)"driven.arr[1]", scope) != arr1)
            fail("scope-relative array lookup mismatch", "driven.arr[1]");
      if (vpi_handle_by_name((PLI_BYTE8 *)"driven.inner.y", scope) != y)
            fail("scope-relative nested lookup mismatch", "driven.inner.y");
      check_aggregate(inner, "top.driven.inner", 1, 2);
      if (vpi_handle_by_index(arr, 1) != arr1)
            fail("dotted array word differs from indexed word", "arr[1]");
      if (strcmp(vpi_get_str(vpiName, arr1), "arr[1]") != 0)
            fail("wrong array word name", "arr[1]");
      check_name(arr1, "top.driven.arr[1]", "arr[1]");
      if (vpi_handle(vpiParent, arr) != root)
            fail("wrong array parent", "arr");
      if (vpi_handle(vpiParent, inner) != root)
            fail("wrong nested parent", "inner");
      if (vpi_handle(vpiParent, x) != inner)
            fail("wrong nested leaf parent", "inner.x");

      if (call_no == 1) {
            check_value(a, "1", "a");
            check_value(b, "2", "b");
            check_value(z, "z", "z");
            check_value(p, "b", "p");
            check_value(arr1, "1", "arr[1]");
            check_value(x, "3", "inner.x");
            check_value(y, "4", "inner.y");
      } else {
            check_value(a, "a", "a");
            check_value(b, "5", "b");
            check_value(z, "z", "z");
            check_value(p, "6", "p");
            check_value(arr1, "3", "arr[1]");
            check_value(x, "3", "inner.x");
            check_value(y, "9", "inner.y");
      }

      s_vpi_value val;
      val.format = vpiIntVal;
      val.value.integer = 0;
      vpi_get_value(root, &val);
      if (!error_mentions("unpacked aggregate net has no value"))
            fail("whole-struct get not rejected", "driven");
      vpi_put_value(root, &val, 0, vpiNoDelay);
      if (!error_mentions("unpacked aggregate net has no value"))
            fail("whole-struct put not rejected", "driven");
      s_vpi_time delay;
      delay.type = vpiSimTime;
      delay.high = 1; delay.low = 0;
      vpi_put_value(root, &val, &delay, vpiInertialDelay);
      if (!error_mentions("unpacked aggregate net has no value"))
            fail("whole-struct delayed put not rejected", "driven");
      vpi_put_value(inner, &val, &delay, vpiInertialDelay | vpiReturnEvent);
      if (!error_mentions("unpacked aggregate net has no value"))
            fail("nested aggregate delayed put not rejected", "inner");

      if (call_no == 2 && !failures)
            vpi_printf("PASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8 *)"$probe_issue4069";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = {reg, 0};
