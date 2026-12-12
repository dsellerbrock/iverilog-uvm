#include <vpi_user.h>
#include <string.h>
static int fails;
static void check(const char *name, int want_tc, int want_kind,
                  const char *what) {
  vpiHandle h = vpi_handle_by_name(name, 0);
  if (!h) { vpi_printf("FAILED: %s missing\n", name); fails++; return; }
  int tc = vpi_get(vpiType, h);
  int kind = vpi_get(vpiNetType, h);
  if (tc != want_tc || kind != want_kind) {
    vpi_printf("FAILED: %s type=%d kind=%d want %d/%d\n",
               what, tc, kind, want_tc, want_kind);
    fails++;
  }
}
static PLI_INT32 probe(PLI_BYTE8 *u) {
  (void)u;
  check("top.u", vpiNet, vpiUwire, "scalar uwire");
  check("top.uv", vpiNet, vpiUwire, "vector uwire");
  check("top.ua", vpiNetArray, vpiUwire, "uwire array root");
  check("top.ua[0]", vpiNet, vpiUwire, "uwire array word");
  check("top.ua[1]", vpiNet, vpiUwire, "uwire array word 1");
  check("top.w", vpiNet, vpiWire, "plain wire");
  check("top.wa", vpiNet, vpiWand, "wand");
  vpi_printf(fails ? "FAILED\n" : "PASSED\n");
  if (fails) vpip_set_return_value(1);
  return 0;
}
static void setup(void) {
  s_vpi_systf_data tf = {0};
  tf.type = vpiSysTask;
  tf.tfname = "$probe4508";
  tf.calltf = probe;
  vpi_register_systf(&tf);
}
void (*vlog_startup_routines[])(void) = {setup, 0};
