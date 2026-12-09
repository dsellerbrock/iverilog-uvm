/* Check vpiHighConn on the ports of one-dimensional module instance array
 * elements (IEEE 1800-2023 37.14 detail 3, issue #3875).
 *
 * A whole actual is broadcast to every element, so each element's port
 * reports that complete actual: same object identity as top.a, the parent
 * object, and the live value. A genuinely open port stays NULL.
 */

#include <stdio.h>
#include <string.h>

#include "vpi_user.h"

static int failures = 0;

static int get_int(vpiHandle h)
{
      s_vpi_value value;
      value.format = vpiIntVal;
      vpi_get_value(h, &value);
      return (int)value.value.integer;
}

static void check(const char*what, int ok)
{
      if (!ok) {
	    printf("FAILED: %s\n", what);
	    failures += 1;
      }
}

static void probe_inst(const char*inst_name, vpiHandle actual, int expected)
{
      vpiHandle inst = vpi_handle_by_name((PLI_BYTE8*)inst_name, 0);
      vpiHandle it = inst ? vpi_iterate(vpiPort, inst) : 0;
      vpiHandle port;
      char label[256];

      snprintf(label, sizeof label, "%s is an instance", inst_name);
      check(label, inst != 0);
      snprintf(label, sizeof label, "%s has a port", inst_name);
      check(label, it != 0);
      if (!it) return;

      while ((port = vpi_scan(it)) != 0) {
	    vpiHandle high = vpi_handle(vpiHighConn, port);
	    snprintf(label, sizeof label, "%s port %s high is %s", inst_name,
		     vpi_get_str(vpiName, port),
		     actual ? "connected" : "open");
	    check(label, (high != 0) == (actual != 0));
	    if (!high || !actual) continue;
	    snprintf(label, sizeof label, "%s high equals the actual object",
		     inst_name);
	    check(label, high == actual);
	    snprintf(label, sizeof label, "%s high parent is the actual's parent",
		     inst_name);
	    check(label, vpi_handle(vpiParent, high)
		  == vpi_handle(vpiParent, actual));
	    snprintf(label, sizeof label, "%s high name is %s", inst_name,
		     vpi_get_str(vpiFullName, actual));
	    check(label, strcmp(vpi_get_str(vpiFullName, high),
				vpi_get_str(vpiFullName, actual)) == 0);
	    snprintf(label, sizeof label, "%s high value is %d", inst_name,
		     expected);
	    check(label, get_int(high) == expected);
      }
}

static PLI_INT32 probe_calltf(PLI_BYTE8*user_data)
{
      vpiHandle a = vpi_handle_by_name((PLI_BYTE8*)"issue3875_inst_array_port_highconn.a", 0);
      vpiHandle b = vpi_handle_by_name((PLI_BYTE8*)"issue3875_inst_array_port_highconn.b", 0);
      (void)user_data;

      check("top-level actual issue3875_inst_array_port_highconn.a exists", a != 0);
      check("top-level actual issue3875_inst_array_port_highconn.b exists", b != 0);

      probe_inst("issue3875_inst_array_port_highconn.ar[0]", a, 1);
      probe_inst("issue3875_inst_array_port_highconn.ar[1]", a, 1);
      probe_inst("issue3875_inst_array_port_highconn.br[0]", b, 0);
      probe_inst("issue3875_inst_array_port_highconn.br[1]", b, 0);
      probe_inst("issue3875_inst_array_port_highconn.cr[0]", 0, 0);
      probe_inst("issue3875_inst_array_port_highconn.cr[1]", 0, 0);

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
      tf.tfname = (PLI_BYTE8*)"$issue3875_probe";
      tf.calltf = probe_calltf;
      tf.compiletf = 0;
      tf.sizetf = 0;
      tf.user_data = 0;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
