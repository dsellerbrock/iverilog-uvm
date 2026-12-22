/* Issue #4018: dimensionless interconnect declarations expose the connected
   typespec, including the concrete declaration's typedef metadata
   (IEEE 1800-2023 37.24 detail 1, 23.3.3.7.1). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static unsigned failures;
static unsigned checks;

static void fail(const char *what, const char *detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
      failures += 1;
}

static void expect(int condition, const char *what)
{
      checks += 1;
      if (!condition)
            fail(what, "check failed");
}

static int int_value(vpiHandle h)
{
      s_vpi_value value;
      value.format = vpiIntVal;
      if (!h) return -1;
      vpi_get_value(h, &value);
      return value.value.integer;
}

static vpiHandle net_of(const char *path)
{
      vpiHandle net = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      checks += 1;
      if (!net) fail(path, "net not found");
      return net;
}

static vpiHandle typespec_of(const char *path)
{
      vpiHandle net = net_of(path);
      vpiHandle spec = net ? vpi_handle(vpiTypespec, net) : 0;
      checks += 1;
      if (!spec) fail(path, "typespec is null");
      return spec;
}

static int same_name(const char *left, const char *right)
{
      if (left == right) return 1;
      if (!left || !right) return 0;
      return strcmp(left, right) == 0;
}

static void check_spec(const char *path, int kind, const char *kind_name,
                       const char *name, int signed_flag, int left, int right,
                       int size)
{
      char label[128];
      vpiHandle spec = typespec_of(path);
      snprintf(label, sizeof label, "%s typespec", path);
      if (!spec) return;
      const char *got_kind_name = vpi_get_str(vpiType, spec);
      const char *got_name = vpi_get_str(vpiName, spec);
      if (vpi_get(vpiType, spec) != kind ||
          (kind_name && !same_name(got_kind_name, kind_name)) ||
          !same_name(got_name, name) ||
          vpi_get(vpiSigned, spec) != signed_flag ||
          vpi_get(vpiLeftRange, spec) != left ||
          vpi_get(vpiRightRange, spec) != right ||
          vpi_get(vpiSize, spec) != size) {
            vpi_printf("%s: type=%d (%s) name=%s signed=%d left=%d right=%d size=%d\n",
                       path, vpi_get(vpiType, spec),
                       got_kind_name ? got_kind_name : "(null)",
                       got_name ? got_name : "(null)",
                       vpi_get(vpiSigned, spec), vpi_get(vpiLeftRange, spec),
                       vpi_get(vpiRightRange, spec), vpi_get(vpiSize, spec));
            fail(label, "metadata mismatch");
      }
      if (kind != vpiRealTypespec) {
            expect(int_value(vpi_handle(vpiLeftRange, spec)) == left, label);
            expect(int_value(vpi_handle(vpiRightRange, spec)) == right, label);
      }
}

static void check_interconnect_kind(const char *path)
{
      vpiHandle net = net_of(path);
      char label[128];
      snprintf(label, sizeof label, "%s interconnect kind", path);
      if (!net) return;
      expect(vpi_get(vpiType, net) == vpiInterconnectNet, label);
      expect(vpi_get(vpiNetType, net) == vpiInterconnect, label);
}

static void compare_specs(const char *path_a, const char *path_b)
{
      vpiHandle a = typespec_of(path_a);
      vpiHandle b = typespec_of(path_b);
      char label[160];
      snprintf(label, sizeof label, "%s matches %s", path_a, path_b);
      if (!a || !b) return;
      expect(vpi_get(vpiType, a) == vpi_get(vpiType, b), label);
      expect(same_name(vpi_get_str(vpiType, a), vpi_get_str(vpiType, b)),
             label);
      expect(same_name(vpi_get_str(vpiName, a), vpi_get_str(vpiName, b)),
             label);
      expect(vpi_get(vpiSigned, a) == vpi_get(vpiSigned, b), label);
      expect(vpi_get(vpiLeftRange, a) == vpi_get(vpiLeftRange, b), label);
      expect(vpi_get(vpiRightRange, a) == vpi_get(vpiRightRange, b), label);
      expect(vpi_get(vpiSize, a) == vpi_get(vpiSize, b), label);
}

static void check_value(const char *path, int format, int int_want,
                        const char *hex_want, double real_want)
{
      vpiHandle net = net_of(path);
      s_vpi_value value;
      char label[128];
      value.format = format;
      snprintf(label, sizeof label, "%s value", path);
      if (!net) return;
      vpi_get_value(net, &value);
      if (format == vpiIntVal)
            expect(value.value.integer == int_want, label);
      else if (format == vpiRealVal)
            expect(value.value.real == real_want, label);
      else
            expect(value.value.str && strcmp(value.value.str, hex_want) == 0,
                   label);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;

      check_interconnect_kind("top.scalar_ic");
      check_interconnect_kind("top.vec_ic");
      check_interconnect_kind("top.real_ic");
      check_interconnect_kind("top.gs.p");
      check_interconnect_kind("top.gv.p");
      check_interconnect_kind("top.gr.p");

      check_spec("top.scalar_ic", vpiLogicTypespec, "vpiLogicTypespec",
                 0, 0, 0, 0, 1);
      check_spec("top.gs.p", vpiLogicTypespec, "vpiLogicTypespec",
                 0, 0, 0, 0, 1);
      check_spec("top.src.scalar_out", vpiLogicTypespec,
                 "vpiLogicTypespec", 0, 0, 0, 0, 1);

      check_spec("top.vec_ic", vpiLogicTypespec, "vpiLogicTypespec",
                 "signed_asc_t", 1, 6, 3, 4);
      check_spec("top.gv.p", vpiLogicTypespec, "vpiLogicTypespec",
                 "signed_asc_t", 1, 6, 3, 4);
      check_spec("top.src.signed_asc", vpiLogicTypespec,
                 "vpiLogicTypespec", "signed_asc_t", 1, 6, 3, 4);

      check_spec("top.real_ic", vpiRealTypespec, 0,
                 0, 0, 0, 0, 1);
      check_spec("top.gr.p", vpiRealTypespec, 0,
                 0, 0, 0, 0, 1);
      check_spec("top.src.real_out", vpiRealTypespec, 0,
                 0, 0, 0, 0, 1);

      compare_specs("top.scalar_ic", "top.src.scalar_out");
      compare_specs("top.gs.p", "top.src.scalar_out");
      compare_specs("top.vec_ic", "top.src.signed_asc");
      compare_specs("top.gv.p", "top.src.signed_asc");
      compare_specs("top.real_ic", "top.src.real_out");
      compare_specs("top.gr.p", "top.src.real_out");

      check_value("top.scalar_ic", vpiIntVal, 1, 0, 0.0);
      check_value("top.gs.p", vpiIntVal, 1, 0, 0.0);
      check_value("top.vec_ic", vpiHexStrVal, 0, "a", 0.0);
      check_value("top.gv.p", vpiHexStrVal, 0, "a", 0.0);
      check_value("top.real_ic", vpiRealVal, 0, 0, 1.25);
      check_value("top.gr.p", vpiRealVal, 0, 0, 1.25);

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
      tf.tfname = "$probe4018";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
