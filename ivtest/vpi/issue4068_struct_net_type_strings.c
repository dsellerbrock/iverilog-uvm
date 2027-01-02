#include <string.h>
#include "sv_vpi_user.h"

static int fails = 0;

static void check_type(const char*path, int expected, const char*expected_name)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      int type = h ? vpi_get(vpiType, h) : -1;
      const char *name = h ? vpi_get_str(vpiType, h) : 0;
      if (type != expected || !name || strcmp(name, expected_name) != 0) {
	    vpi_printf("FAIL %s: type=%d name=%s, expected %d %s\n",
		       path, type, name ? name : "<null>",
		       expected, expected_name);
	    fails += 1;
      }
}

static PLI_INT32 probe(PLI_BYTE8*ud)
{
      (void)ud;
      check_type("top.p", vpiStructVar, "vpiStructVar");
      check_type("top.u", vpiUnionVar, "vpiUnionVar");
      check_type("top.pn", vpiStructNet, "vpiStructNet");
      check_type("top.pn2", vpiStructNet, "vpiStructNet");
      check_type("top.pun", vpiUnionNet, "vpiUnionNet");
      if (fails == 0)
	    vpi_printf("VPI STRUCT UNION TYPE STRINGS PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe4068";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
