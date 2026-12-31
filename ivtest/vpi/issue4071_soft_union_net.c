/* IEEE 1800-2023 7.3.1, 37.26: soft packed union VPI metadata and layout. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failures;

static void check(int ok, const char*what)
{
      if (!ok) { vpi_printf("FAIL: %s\n", what); failures += 1; }
}

static const char*hexval(vpiHandle h)
{
      static char buf[128];
      s_vpi_value v;
      if (!h) return "<null>";
      memset(&v, 0, sizeof v);
      v.format = vpiHexStrVal;
      vpi_get_value(h, &v);
      snprintf(buf, sizeof buf, "%s", v.value.str ? v.value.str : "");
      return buf;
}

static PLI_INT32 probe(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle s = vpi_handle_by_name((PLI_BYTE8*)"issue4071_soft_union_net.snet", 0);
      vpiHandle hs = vpi_handle_by_name((PLI_BYTE8*)"issue4071_soft_union_net.hnet", 0);
      vpiHandle st = s ? vpi_handle(vpiTypespec, s) : 0;
      vpiHandle ht = hs ? vpi_handle(vpiTypespec, hs) : 0;
      check(s && vpi_get(vpiType, s) == vpiUnionNet, "soft union net type");
      check(hs && vpi_get(vpiType, hs) == vpiUnionNet, "hard union net type");
      check(st && vpi_get(vpiType, st) == vpiUnionTypespec, "soft union typespec");
      check(st && vpi_get(vpiPacked, st) == 1 && vpi_get(vpiTagged, st) == 0,
            "soft union packed untagged");
      check(st && vpi_get(vpiSoft, st) == 1, "soft union vpiSoft");
      check(ht && vpi_get(vpiSoft, ht) == 0, "hard union not soft");
      check(s && vpi_get(vpiSoft, s) == 1, "soft net vpiSoft");
      check(hs && vpi_get(vpiSoft, hs) == 0, "hard net not soft");
      check(st && vpi_get(vpiSize, st) == 8, "soft union max width");
      vpiHandle low = vpi_handle_by_name((PLI_BYTE8*)"issue4071_soft_union_net.snet.low_nibble", 0);
      vpiHandle bytes = vpi_handle_by_name((PLI_BYTE8*)"issue4071_soft_union_net.snet.bytes", 0);
      check(low && vpi_get(vpiSize, low) == 4, "narrow soft member size");
      check(low && strcmp(hexval(low), "5") == 0, "narrow soft member low bits");
      check(bytes && strcmp(hexval(bytes), "a5") == 0, "wide soft member value");
      if (failures == 0)
            vpi_printf("SOFT UNION NET PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe4071_soft";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
