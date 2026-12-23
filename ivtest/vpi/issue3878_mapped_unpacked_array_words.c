/* Check vpiHighConn for unpacked array words mapped onto scalar ports of
 * module instance array elements (IEEE 1800-2017/2023 23.3.3.5, 37.14).
 * The high connection must be the canonical array-word object from the
 * parent array: identity, parent, declared vpiIndex, type and live value.
 */

#include <stdio.h>
#include <string.h>

#include "vpi_user.h"

static int failures = 0;

static void check(const char*what, int ok)
{
      if (!ok) {
	    printf("FAILED: %s\n", what);
	    failures += 1;
      }
}

static int get_int(vpiHandle h)
{
      s_vpi_value value;
      value.format = vpiIntVal;
      vpi_get_value(h, &value);
      return (int)value.value.integer;
}

static vpiHandle find_port(const char*inst_name, const char*port_name)
{
      vpiHandle inst = vpi_handle_by_name((PLI_BYTE8*)inst_name, 0);
      vpiHandle it = inst ? vpi_iterate(vpiPort, inst) : 0;
      vpiHandle port;
      if (!it) return 0;
      while ((port = vpi_scan(it)) != 0) {
	    const char*name = vpi_get_str(vpiName, port);
	    if (name && strcmp(name, port_name) == 0)
		  return port;
      }
      return 0;
}

static void check_port(const char*inst_name, const char*port_name,
		       vpiHandle array, const char*array_name, int index,
		       int expected)
{
      vpiHandle port = find_port(inst_name, port_name);
      vpiHandle expected_word = vpi_handle_by_index(array, index);
      vpiHandle high;
      char label[256];

      snprintf(label, sizeof label, "%s port %s exists", inst_name,
	       port_name);
      check(label, port != 0);
      if (!port) return;
      high = vpi_handle(vpiHighConn, port);
      snprintf(label, sizeof label, "%s port %s high is connected",
	       inst_name, port_name);
      check(label, high != 0);
      if (!high) return;
      snprintf(label, sizeof label, "%s port %s high is %s[%d]",
	       inst_name, port_name, array_name, index);
      check(label, expected_word != 0 && high == expected_word);
      if (!expected_word) return;
      snprintf(label, sizeof label, "%s port %s high parent is %s",
	       inst_name, port_name, array_name);
      check(label, vpi_handle(vpiParent, high) == array
	    && vpi_handle(vpiParent, expected_word) == array);
      snprintf(label, sizeof label, "%s port %s high declared index is %d",
	       inst_name, port_name, index);
      check(label, vpi_get(vpiIndex, high) == index
	    && vpi_get(vpiIndex, expected_word) == index);
      snprintf(label, sizeof label, "%s port %s high type matches word",
	       inst_name, port_name);
      check(label, vpi_get(vpiType, high) == vpi_get(vpiType, expected_word));
      snprintf(label, sizeof label, "%s port %s high value is 0x%02x",
	       inst_name, port_name, expected);
      check(label, get_int(high) == expected);
}

static PLI_INT32 probe_calltf(PLI_BYTE8*user_data)
{
      vpiHandle din = vpi_handle_by_name((PLI_BYTE8*)
	    "issue3878_mapped_unpacked_array_words.din", 0);
      vpiHandle dout = vpi_handle_by_name((PLI_BYTE8*)
	    "issue3878_mapped_unpacked_array_words.dout", 0);
      (void)user_data;

      check("input array din exists", din != 0);
      check("output array dout exists", dout != 0);
      if (din && dout) {
	    check_port("issue3878_mapped_unpacked_array_words.inst[2]",
		       "d", din, "din", 5, 0x20);
	    check_port("issue3878_mapped_unpacked_array_words.inst[3]",
		       "d", din, "din", 4, 0x10);
	    check_port("issue3878_mapped_unpacked_array_words.inst[2]",
		       "q", dout, "dout", 6, 0x21);
	    check_port("issue3878_mapped_unpacked_array_words.inst[3]",
		       "q", dout, "dout", 7, 0x11);
      }

      if (failures) {
	    vpi_control(vpiFinish, 1);
	    return 0;
      }
      printf("PASSED\n");
      return 0;
}

static void register_probe(void)
{
      s_vpi_systf_data tf;

      tf.type = vpiSysTask;
      tf.tfname = (PLI_BYTE8*)"$issue3878_probe";
      tf.calltf = probe_calltf;
      tf.compiletf = 0;
      tf.sizetf = 0;
      tf.user_data = 0;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
