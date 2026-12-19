#include <string.h>
#include "sv_vpi_user.h"

static int fails = 0;

static void check(int ok, const char*what)
{
      if (!ok) {
	    fails += 1;
	    vpi_printf("FAIL: %s\n", what);
      }
}

static int member_count(const char*path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      vpiHandle it, m;
      int count = 0;
      if (!h) return -1;
      it = vpi_iterate(vpiMember, h);
      while (it && (m = vpi_scan(it))) {
	    check(vpi_get(vpiStructUnionMember, m) == 1,
		  "vpiStructUnionMember on struct/union net member");
	    check(vpi_handle(vpiParent, m) == h, "member parent");
	    count += 1;
      }
      return count;
}

static PLI_INT32 probe(PLI_BYTE8*ud)
{
      vpiHandle p = vpi_handle_by_name((PLI_BYTE8*)"top.p", 0);
      vpiHandle pn = vpi_handle_by_name((PLI_BYTE8*)"top.pn", 0);
      vpiHandle pn2 = vpi_handle_by_name((PLI_BYTE8*)"top.pn2", 0);
      vpiHandle pun = vpi_handle_by_name((PLI_BYTE8*)"top.pun", 0);
      vpiHandle m;
      (void)ud;

      check(p && vpi_get(vpiType, p) == vpiStructVar, "variable remains vpiStructVar");
      check(pn && vpi_get(vpiType, pn) == vpiStructNet, "typedef struct wire is vpiStructNet");
      check(pn2 && vpi_get(vpiType, pn2) == vpiStructNet,
	    "anonymous struct wire is vpiStructNet");
      check(pun && vpi_get(vpiType, pun) == vpiUnionNet, "union wire is vpiUnionNet");

      check(vpi_get(vpiTagged, p) == 0, "struct variable is not tagged");
      check(vpi_get(vpiTagged, pn) == 0, "struct net is not tagged");
      check(vpi_get(vpiTagged, pun) == 0, "union net is not tagged");

      check(member_count("top.p") == 2, "struct variable has two members");
      check(member_count("top.pn") == 2, "typedef struct net has two members");
      check(member_count("top.pn2") == 2, "anonymous struct net has two members");
      check(member_count("top.pun") == 2, "union net has two members");

      m = vpi_handle_by_name((PLI_BYTE8*)"top.pn.a", 0);
      check(m && vpi_get(vpiSize, m) == 2, "struct net member a size");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.pn.b", 0);
      check(m && vpi_get(vpiSize, m) == 1, "struct net member b size");

      if (fails == 0) vpi_printf("VPI STRUCT NET PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe3578";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
