#include <sv_vpi_user.h>
#include <vpi_user.h>
#include <string.h>
static int fails;
static void check_kind(const char *name, int want_tc, int want_kind,
                       const char *what) {
  vpiHandle h = vpi_handle_by_name(name, 0);
  if (!h) { vpi_printf("FAILED: %s missing\n", name); fails++; return; }
  int tc = vpi_get(vpiType, h);
  int kind = vpi_get(vpiNetType, h);
  if (tc != want_tc) { vpi_printf("FAILED: %s type\n", what); fails++; }
  if (kind != want_kind) { vpi_printf("FAILED: %s kind=%d want %d\n", what, kind, want_kind); fails++; }
}
static void check_val(const char *name, const char *want, const char *what) {
  vpiHandle h = vpi_handle_by_name(name, 0);
  if (!h) { vpi_printf("FAILED: %s missing\n", name); fails++; return; }
  s_vpi_value v; v.format = vpiBinStrVal;
  vpi_get_value(h, &v);
  const char *got = v.value.str ? v.value.str : "?";
  if (strcmp(got, want) != 0) {
    vpi_printf("FAILED: %s value %s want %s\n", what, got, want); fails++;
  }
}
static PLI_INT32 probe(PLI_BYTE8 *u) {
  (void)u;
  check_kind("top.words", vpiNetArray, vpiTriAnd, "words root");
  check_kind("top.words[2]", vpiNet, vpiTriAnd, "words[2]");
  check_kind("top.words[3]", vpiNet, vpiTriAnd, "words[3]");
  check_kind("top.words[2][3]", vpiNetBit, vpiTriAnd, "words[2][3]");
  check_kind("top.wires", vpiNetArray, vpiWire, "wires root");
  check_kind("top.wires[2]", vpiNet, vpiWire, "wires[2]");
  check_kind("top.plain", vpiNetArray, vpiWire, "plain root");
  check_kind("top.plain[2]", vpiNet, vpiWire, "plain[2]");
  check_val("top.words[2]", "10", "words[2] value");
  check_val("top.words[3]", "01", "words[3] value");
  check_val("top.wires[2]", "10", "wires[2] value");
  check_val("top.wires[3]", "01", "wires[3] value");
  check_kind("top.m.io", 534, vpiInterconnect, "io root");
  check_kind("top.m.io[2]", 534, vpiInterconnect, "io[2]");
  check_kind("top.m.io[2][3]", 533, vpiInterconnect, "io[2][3]");
  vpi_printf(fails ? "FAILED\n" : "PASSED\n");
  if (fails) vpip_set_return_value(1);
  return 0;
}
static void setup(void) { s_vpi_systf_data tf = {0}; tf.type=vpiSysTask;
  tf.tfname="$probe4393"; tf.calltf=probe; vpi_register_systf(&tf); }
void (*vlog_startup_routines[])(void) = {setup, 0};
