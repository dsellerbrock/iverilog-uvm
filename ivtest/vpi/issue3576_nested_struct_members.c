/* Issue #3576: members of nested/anonymous unpacked structs must not be
   flattened to scalar variables without members (IEEE 1800-2023 37.26). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static unsigned failures;
static unsigned checks;

static void expect(int condition, const char *what)
{
      checks += 1;
      if (!condition) {
            vpi_printf("FAIL: %s\n", what);
            failures += 1;
      }
}

static vpiHandle lookup(const char *name)
{
      char label[128];
      snprintf(label, sizeof label, "lookup %s", name);
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      expect(h != 0, label);
      return h;
}

static int get_int(vpiHandle h)
{
      s_vpi_value v;
      if (!h) return -9999;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static unsigned member_count(vpiHandle h)
{
      vpiHandle it = vpi_iterate(vpiMember, h);
      vpiHandle m;
      unsigned count = 0;
      while (it && (m = vpi_scan(it))) count += 1;
      return count;
}

static vpiHandle member_named(vpiHandle h, const char *name)
{
      vpiHandle it = vpi_iterate(vpiMember, h);
      vpiHandle m;
      while (it && (m = vpi_scan(it))) {
            const char *n = vpi_get_str(vpiName, m);
            if (n && strcmp(n, name) == 0) return m;
      }
      return 0;
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;
      vpiHandle un = lookup("issue3576_nested_struct_members.un");
      vpiHandle in = lookup("issue3576_nested_struct_members.un.in");
      vpiHandle c = lookup("issue3576_nested_struct_members.un.c");
      vpiHandle an = lookup("issue3576_nested_struct_members.an");
      vpiHandle inner =
            lookup("issue3576_nested_struct_members.an.inner");
      vpiHandle z = lookup("issue3576_nested_struct_members.an.z");
      vpiHandle x = lookup("issue3576_nested_struct_members.an.inner.x");
      vpiHandle y = lookup("issue3576_nested_struct_members.an.inner.y");
      vpiHandle a = lookup("issue3576_nested_struct_members.un.in.a");
      vpiHandle b = lookup("issue3576_nested_struct_members.un.in.b");

      expect(vpi_get(vpiType, un) == vpiStructVar, "un is vpiStructVar");
      expect(vpi_get(vpiType, in) == vpiStructVar, "un.in is vpiStructVar");
      expect(vpi_get(vpiPacked, in) == 1, "un.in is packed");
      expect(vpi_get(vpiSize, in) == 3, "un.in has width 3");
      expect(member_count(in) == 2, "un.in has two members");
      expect(c != 0 && vpi_get(vpiType, c) == vpiLogicVar,
             "un.c is vpiLogicVar");
      expect(member_named(in, "a") != 0, "un.in.a is a member");
      expect(member_named(in, "b") != 0, "un.in.b is a member");
      expect(a && vpi_get(vpiType, a) == vpiLogicVar,
             "un.in.a is vpiLogicVar");
      expect(a && vpi_get(vpiSize, a) == 2, "un.in.a has width 2");
      expect(b && vpi_get(vpiType, b) == vpiBitVar,
             "un.in.b is vpiBitVar");
      expect(b && vpi_get(vpiSize, b) == 1, "un.in.b has width 1");
      expect(member_count(a) == 0 && member_count(b) == 0,
             "un.in.a/b have no members");
      expect(get_int(a) == 2, "un.in.a reads 2");
      expect(get_int(b) == 1, "un.in.b reads 1");

      expect(vpi_get(vpiType, an) == vpiStructVar, "an is vpiStructVar");
      expect(vpi_get(vpiType, inner) == vpiStructVar,
             "an.inner is vpiStructVar");
      expect(vpi_get(vpiPacked, inner) == 0, "an.inner is unpacked");
      expect(member_count(inner) == 2, "an.inner has two members");
      expect(member_named(inner, "x") != 0, "an.inner.x is a member");
      expect(member_named(inner, "y") != 0, "an.inner.y is a member");
      expect(x && vpi_get(vpiType, x) == vpiIntVar,
             "an.inner.x is vpiIntVar");
      expect(y && vpi_get(vpiType, y) == vpiIntVar,
             "an.inner.y is vpiIntVar");
      expect(z && vpi_get(vpiType, z) == vpiIntVar, "an.z is vpiIntVar");
      expect(get_int(x) == 7, "an.inner.x reads 7");
      expect(get_int(y) == -3, "an.inner.y reads -3");
      expect(get_int(z) == 4, "an.z reads 4");

      if (!failures) {
            vpi_printf("PASSED (%u checks)\n", checks);
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe3576";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
