/* Probe declared typespecs on object-backed unpacked aggregates. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static unsigned failures;
static unsigned checks;
static vpiHandle saved_un_ts;
static vpiHandle saved_tu_ts;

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

static void check_member(vpiHandle owner, const char *name, int code,
                         int size, int left, int right, int rand_type)
{
      char label[160];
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
      snprintf(label, sizeof label, "%s member random qualifier", name);
      expect(m && vpi_get(vpiRandType, m) == rand_type, label);
}

static void check_packed_struct(vpiHandle ts, const char *label)
{
      char text[160];
      snprintf(text, sizeof text, "%s is packed struct typespec", label);
      expect(ts && vpi_get(vpiType, ts) == vpiStructTypespec, text);
      snprintf(text, sizeof text, "%s is packed", label);
      expect(ts && vpi_get(vpiPacked, ts) == 1, text);
      snprintf(text, sizeof text, "%s is not tagged", label);
      expect(ts && vpi_get(vpiTagged, ts) == 0, text);
      snprintf(text, sizeof text, "%s member count", label);
      expect(ts && member_count(ts) == 4, text);
      check_member(ts, "l", vpiLogicTypespec, 32, 31, 0, vpiNotRand);
      check_member(ts, "i", vpiIntTypespec, 32, 31, 0, vpiNotRand);
      check_member(ts, "a", vpiLogicTypespec, 2, 1, 0, vpiNotRand);
      check_member(ts, "b", vpiBitTypespec, 1, 0, 0, vpiNotRand);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;
      vpiHandle pk = lookup("issue4035_object_struct_typespec.pk");
      vpiHandle pa = lookup("issue4035_object_struct_typespec.pa");
      vpiHandle un = lookup("issue4035_object_struct_typespec.un");
      vpiHandle tu = lookup("issue4035_object_struct_typespec.tu");
      vpiHandle pts = tspec_of(pk);
      vpiHandle pats = tspec_of(pa);
      vpiHandle unts = tspec_of(un);
      vpiHandle tuts = tspec_of(tu);

      check_packed_struct(pts, "pk");
      expect(pts && vpi_get_str(vpiName, pts) &&
             strcmp(vpi_get_str(vpiName, pts), "ps_t") == 0,
             "pk typedef name");

      expect(pats && vpi_get(vpiType, pats) == vpiStructTypespec,
             "pa alias keeps struct identity");
      expect(pats && vpi_get_str(vpiName, pats) &&
             strcmp(vpi_get_str(vpiName, pats), "ps_alias_t") == 0,
             "pa alias name");
      vpiHandle pats_under = pats ? vpi_handle(vpiTypedefAlias, pats) : 0;
      expect(pats_under &&
             vpi_get_str(vpiName, pats_under) &&
             strcmp(vpi_get_str(vpiName, pats_under), "ps_t") == 0,
             "pa vpiTypedefAlias target name");
      check_packed_struct(pats, "pa");

      expect(unts && vpi_get(vpiType, unts) == vpiStructTypespec,
             "unpacked struct typespec type");
      expect(unts && vpi_get(vpiPacked, unts) == 0,
             "unpacked struct is not packed");
      expect(unts && vpi_get(vpiTagged, unts) == 0,
             "unpacked struct is not tagged");
      expect(unts && vpi_get_str(vpiName, unts) &&
             strcmp(vpi_get_str(vpiName, unts), "un_t") == 0,
             "unpacked struct typedef name");
      expect(unts && member_count(unts) == 5,
             "unpacked struct member count");

      vpiHandle in = member_named(unts, "in");
      vpiHandle ints = tspec_of(in);
      expect(in && vpi_get(vpiSize, in) == 67,
             "nested packed struct member size");
      expect(ints && vpi_get_str(vpiName, ints) &&
             strcmp(vpi_get_str(vpiName, ints), "ps_alias_t") == 0,
             "nested member alias name");
      vpiHandle ints_under = ints ? vpi_handle(vpiTypedefAlias, ints) : 0;
      expect(ints_under &&
             vpi_get_str(vpiName, ints_under) &&
             strcmp(vpi_get_str(vpiName, ints_under), "ps_t") == 0,
             "nested member alias target name");
      check_packed_struct(ints, "un.in");

      check_member(unts, "c", vpiLogicTypespec, 4, 3, 0, vpiNotRand);
      check_member(unts, "plain", vpiLogicTypespec, 32, 31, 0, vpiNotRand);
      check_member(unts, "ri", vpiIntTypespec, 32, 31, 0, vpiRand);
      check_member(unts, "rci", vpiBitTypespec, 4, 3, 0, vpiRandC);

      expect(tuts && vpi_get(vpiType, tuts) == vpiUnionTypespec,
             "unpacked tagged union typespec type");
      expect(tuts && vpi_get(vpiPacked, tuts) == 0,
             "unpacked tagged union is not packed");
      expect(tuts && vpi_get(vpiTagged, tuts) == 1,
             "unpacked tagged union is tagged");
      expect(tuts && vpi_get_str(vpiName, tuts) &&
             strcmp(vpi_get_str(vpiName, tuts), "tu_t") == 0,
             "unpacked tagged union typedef name");
      expect(tuts && member_count(tuts) == 4,
             "tagged union member count");

      vpiHandle none = member_named(tuts, "none");
      vpiHandle nonts = tspec_of(none);
      expect(none && vpi_get(vpiSize, none) == 0,
             "void member size");
      expect(nonts && vpi_get(vpiType, nonts) == vpiVoidTypespec,
             "void member typespec");
      check_member(tuts, "i", vpiIntTypespec, 32, 31, 0, vpiNotRand);
      check_member(tuts, "j", vpiBitTypespec, 4, 3, 0, vpiNotRand);
      check_member(tuts, "l", vpiLogicTypespec, 32, 31, 0, vpiNotRand);

      int first_call = (saved_un_ts == 0 && saved_tu_ts == 0);
      if (first_call) {
            saved_un_ts = unts;
            saved_tu_ts = tuts;
      }
      expect(unts == saved_un_ts,
             "unpacked struct typespec stable across tag changes");
      expect(tuts == saved_tu_ts,
             "tagged union typespec stable across tag changes");
      expect(ints && ints == tspec_of(in),
             "nested member typespec stable across tag changes");

      if (!failures && first_call)
            vpi_printf("PASSED (%u checks)\nPASSED\n", checks);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4035";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
