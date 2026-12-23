/* Issue #3569: typespecs of unpacked struct and tagged-union variables. */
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

static int member_named(vpiHandle h, const char *name)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, h);
      vpiHandle m;
      while (it && (m = vpi_scan(it))) {
            const char *n = vpi_get_str(vpiName, m);
            if (n && strcmp(n, name) == 0) return 1;
      }
      return 0;
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;
      vpiHandle p = lookup("issue3569_unpacked_struct_typespec.p");
      vpiHandle un = lookup("issue3569_unpacked_struct_typespec.un");
      vpiHandle tu = lookup("issue3569_unpacked_struct_typespec.tu");
      vpiHandle pts = p ? vpi_handle(vpiTypespec, p) : 0;
      vpiHandle unts = un ? vpi_handle(vpiTypespec, un) : 0;
      vpiHandle tuts = tu ? vpi_handle(vpiTypespec, tu) : 0;

      expect(unts != 0, "unpacked struct has a typespec");
      expect(unts && vpi_get(vpiType, unts) == vpiStructTypespec,
             "unpacked struct typespec type");
      expect(unts && vpi_get(vpiPacked, unts) == 0,
             "unpacked struct typespec is unpacked");
      expect(unts && vpi_get(vpiTagged, unts) == 0,
             "unpacked struct typespec is not tagged");
      expect(unts && member_count(unts) == 2,
             "unpacked struct typespec has two members");
      expect(unts && member_named(unts, "in"),
             "unpacked struct typespec member in");
      expect(unts && member_named(unts, "c"),
             "unpacked struct typespec member c");

      expect(tuts != 0, "tagged union has a typespec");
      expect(tuts && vpi_get(vpiType, tuts) == vpiUnionTypespec,
             "tagged union typespec type");
      expect(tuts && vpi_get(vpiPacked, tuts) == 0,
             "tagged union typespec is unpacked");
      expect(tuts && vpi_get(vpiTagged, tuts) == 1,
             "tagged union typespec is tagged");
      expect(tuts && member_count(tuts) == 2,
             "tagged union typespec has two members");
      expect(tuts && member_named(tuts, "i"),
             "tagged union typespec member i");
      expect(tuts && member_named(tuts, "j"),
             "tagged union typespec member j");

      expect(pts && vpi_get(vpiType, pts) == vpiStructTypespec,
             "packed struct typespec type");
      expect(pts && vpi_get(vpiPacked, pts) == 1,
             "packed struct typespec stays packed");
      expect(pts && member_count(pts) == 2,
             "packed struct typespec members preserved");

      if (!failures) vpi_printf("PASSED (%u checks)\nPASSED\n", checks);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe3569";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
