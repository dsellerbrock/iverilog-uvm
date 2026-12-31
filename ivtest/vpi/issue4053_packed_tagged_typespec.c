/* Probe the declared typespecs of packed tagged-union variables. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiVoidTypespec
#define vpiVoidTypespec 643
#endif

static unsigned failures;
static unsigned checks;
static vpiHandle saved_p_ts;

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
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      expect(h != 0, name);
      return h;
}

static unsigned member_count(vpiHandle h)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, h);
      vpiHandle m;
      unsigned count = 0;
      while (it && (m = vpi_scan(it))) count += 1;
      return count;
}

static vpiHandle member_named(vpiHandle h, const char *name)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, h);
      vpiHandle m;
      while (it && (m = vpi_scan(it))) {
            const char *n = vpi_get_str(vpiName, m);
            if (n && strcmp(n, name) == 0) return m;
      }
      return 0;
}

static vpiHandle tspec_of(vpiHandle h)
{
      return h ? vpi_handle(vpiTypespec, h) : 0;
}

static void check_payload(vpiHandle owner, const char *name, int code,
                          int size, int left, int right)
{
      char label[128];
      vpiHandle m = member_named(owner, name);
      vpiHandle mt = tspec_of(m);
      snprintf(label, sizeof label, "%s member present", name);
      expect(m != 0, label);
      snprintf(label, sizeof label, "%s member type", name);
      expect(mt && vpi_get(vpiType, mt) == code, label);
      snprintf(label, sizeof label, "%s member size", name);
      expect(m && vpi_get(vpiSize, m) == size, label);
      snprintf(label, sizeof label, "%s member left range", name);
      expect(mt && vpi_get(vpiLeftRange, mt) == left, label);
      snprintf(label, sizeof label, "%s member right range", name);
      expect(mt && vpi_get(vpiRightRange, mt) == right, label);
}

static void check_tagged_union(vpiHandle ts, const char *label,
                                int size, unsigned members)
{
      char text[128];
      snprintf(text, sizeof text, "%s is union typespec", label);
      expect(ts && vpi_get(vpiType, ts) == vpiUnionTypespec, text);
      snprintf(text, sizeof text, "%s is packed", label);
      expect(ts && vpi_get(vpiPacked, ts) == 1, text);
      snprintf(text, sizeof text, "%s is tagged", label);
      expect(ts && vpi_get(vpiTagged, ts) == 1, text);
      snprintf(text, sizeof text, "%s storage width", label);
      expect(ts && vpi_get(vpiSize, ts) == size, text);
      snprintf(text, sizeof text, "%s member count", label);
      expect(ts && member_count(ts) == members, text);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;
      vpiHandle p = lookup("issue4053_packed_tagged_typespec.p");
      vpiHandle outer = lookup("issue4053_packed_tagged_typespec.outer");
      vpiHandle u = lookup("issue4053_packed_tagged_typespec.u");
      vpiHandle pts = tspec_of(p);
      vpiHandle ots = tspec_of(outer);
      vpiHandle uts = tspec_of(u);

      expect(p && vpi_get(vpiType, p) == vpiUnionVar,
             "tagged packed union variable type");
      expect(p && vpi_get(vpiTagged, p) == 1,
             "tagged packed union variable vpiTagged");
      check_tagged_union(pts, "p_t", 10, 3);
      expect(pts && vpi_get_str(vpiName, pts) &&
             strcmp(vpi_get_str(vpiName, pts), "p_t") == 0,
             "p_t typedef name");

      vpiHandle none = member_named(pts, "none");
      vpiHandle nonts = tspec_of(none);
      expect(none != 0, "void alternative member present");
      expect(none && vpi_get(vpiSize, none) == 0,
             "void alternative payload size");
      expect(nonts && vpi_get(vpiType, nonts) == vpiVoidTypespec,
             "void alternative typespec");
      check_payload(pts, "nibble", vpiBitTypespec, 4, 3, 0);
      check_payload(pts, "value", vpiLogicTypespec, 8, 7, 0);

      expect(outer && vpi_get(vpiType, outer) == vpiUnionVar &&
             vpi_get(vpiTagged, outer) == 1,
             "nested tagged packed union variable");
      check_tagged_union(ots, "outer_t", 13, 2);
      check_payload(ots, "wide", vpiBitTypespec, 12, 11, 0);
      vpiHandle nested = member_named(ots, "nested");
      vpiHandle nts = tspec_of(nested);
      check_tagged_union(nts, "nested p_t", 10, 3);
      expect(nested && vpi_get(vpiSize, nested) == 10,
             "nested member payload size");

      expect(u && vpi_get(vpiType, u) == vpiUnionVar &&
             vpi_get(vpiTagged, u) == 0,
             "untagged packed union variable");
      expect(uts && vpi_get(vpiType, uts) == vpiUnionTypespec &&
             vpi_get(vpiPacked, uts) == 1 &&
             vpi_get(vpiTagged, uts) == 0 &&
             vpi_get(vpiSize, uts) == 8,
             "untagged packed union typespec");
      vpiHandle uit = vpi_iterate(vpiMember, u);
      unsigned ucount = 0;
      while (uit && vpi_scan(uit)) ucount += 1;
      expect(ucount == 2, "untagged packed union member bit views");
      vpiHandle pit = vpi_iterate(vpiMember, p);
      unsigned pcount = 0;
      while (pit && vpi_scan(pit)) pcount += 1;
      expect(pcount == 2,
             "tagged packed union exposes payload member views");

      int first_call = (saved_p_ts == 0);
      if (first_call) saved_p_ts = pts;
      expect(pts == saved_p_ts,
             "typespec stable across active tag changes");

      if (!failures && first_call)
            vpi_printf("PASSED (%u checks)\nPASSED\n", checks);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4053";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
