/* IEEE 1800-2017/2023 7.3.2, 37.26: tagged packed-union net metadata and
 * active member payload access through vpiMember. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failures;
static int calls;

static void check(int ok, const char*what)
{
      if (!ok) {
            vpi_printf("FAIL: %s\n", what);
            failures += 1;
      }
}

static const char*strval(vpiHandle h, int fmt)
{
      static char bufs[4][256];
      static int which;
      char*buf = bufs[which++ & 3];
      s_vpi_value v;
      if (!h) return "<null>";
      memset(&v, 0, sizeof v);
      v.format = fmt;
      vpi_get_value(h, &v);
      buf[0] = 0;
      if (fmt == vpiHexStrVal && v.value.str) snprintf(buf, 256, "%s", v.value.str);
      if (fmt == vpiBinStrVal && v.value.str) snprintf(buf, 256, "%s", v.value.str);
      if (fmt == vpiIntVal) snprintf(buf, 256, "%d", (int)v.value.integer);
      return buf;
}

static unsigned member_count(vpiHandle h)
{
      vpiHandle it = vpi_iterate(vpiMember, h), m;
      unsigned n = 0;
      while (it && (m = vpi_scan(it))) {
            check(vpi_get(vpiStructUnionMember, m) == 1, "member relation property");
            check(vpi_handle(vpiParent, m) == h, "member parent");
            n += 1;
      }
      return n;
}

static PLI_INT32 probe(PLI_BYTE8*ud)
{
      (void)ud;
      vpiHandle net = vpi_handle_by_name((PLI_BYTE8*)"issue4071_tagged_union_net.tnet", 0);
      vpiHandle var = vpi_handle_by_name((PLI_BYTE8*)"issue4071_tagged_union_net.tvar", 0);
      vpiHandle ts = net ? vpi_handle(vpiTypespec, net) : 0;
      vpiHandle m;
      vpiHandle it;
      int i = calls++;

      check(net && vpi_get(vpiType, net) == vpiUnionNet, "tnet is vpiUnionNet");
      check(var && vpi_get(vpiType, var) == vpiUnionVar, "tvar is vpiUnionVar");
      check(ts && vpi_get(vpiType, ts) == vpiUnionTypespec, "union typespec");
      check(ts && vpi_get(vpiPacked, ts) == 1, "packed union typespec");
      check(ts && vpi_get(vpiTagged, ts) == 1, "tagged union typespec");
      check(ts && vpi_get(vpiSoft, ts) == 0, "tagged union is not soft");
      check(net && vpi_get(vpiTagged, net) == 1, "tagged net property");
      check(ts && vpi_get(vpiSize, ts) == 10, "tagged storage width");
      check(ts && vpi_get_str(vpiName, ts) &&
            strcmp(vpi_get_str(vpiName, ts), "tt") == 0, "typedef name");

      it = ts ? vpi_iterate(vpiTypespecMember, ts) : 0;
      unsigned tm = 0;
      while (it && (m = vpi_scan(it))) {
            const char*n = vpi_get_str(vpiName, m);
            if (tm == 0) check(n && strcmp(n, "none") == 0 && vpi_get(vpiSize, m) == 0,
                               "void alternative metadata");
            if (tm == 1) check(n && strcmp(n, "nibble") == 0 && vpi_get(vpiSize, m) == 4,
                               "nibble metadata");
            if (tm == 2) check(n && strcmp(n, "value") == 0 && vpi_get(vpiSize, m) == 8,
                               "value metadata");
            tm += 1;
      }
      check(tm == 3, "three declared alternatives");

      check(member_count(net) == 2, "two payload net member views");
      check(member_count(var) == 2, "two payload variable member views");

      vpiHandle nib = vpi_handle_by_name((PLI_BYTE8*)"issue4071_tagged_union_net.tnet.nibble", 0);
      vpiHandle val = vpi_handle_by_name((PLI_BYTE8*)"issue4071_tagged_union_net.tnet.value", 0);
      check(nib && val, "named member handles");
      if (i == 0) {
            check(strval(nib, vpiHexStrVal)[0] == '9' && strval(nib, vpiHexStrVal)[1] == 0,
                  "active nibble payload");
            check(strcmp(strval(val, vpiBinStrVal), "xxxxxxxx") == 0,
                  "inactive value read returns X");
            vpi_printf("NET1 whole=%s nibble=%s\n",
                       strval(net, vpiHexStrVal), strval(nib, vpiHexStrVal));
      } else {
            check(strcmp(strval(val, vpiHexStrVal), "a5") == 0,
                  "active value payload after tag change");
            check(strcmp(strval(net, vpiHexStrVal), "2a5") == 0,
                  "whole net preserves tag and payload");
            vpi_printf("NET2 whole=%s value=%s\n",
                       strval(net, vpiHexStrVal), strval(val, vpiHexStrVal));
      }

      if (i == 0) {
            vpiHandle vn = vpi_handle_by_name((PLI_BYTE8*)"issue4071_tagged_union_net.tvar.nibble", 0);
            vpiHandle vv = vpi_handle_by_name((PLI_BYTE8*)"issue4071_tagged_union_net.tvar.value", 0);
            check(vn && vv, "variable member handles");
            check(strcmp(strval(vv, vpiHexStrVal), "a5") == 0,
                  "active variable value payload");
            s_vpi_value v;
            memset(&v, 0, sizeof v);
            v.format = vpiHexStrVal;
            v.value.str = (PLI_BYTE8*)"3";
            vpi_put_value(vn, &v, 0, vpiNoDelay);
            check(vpi_chk_error(0) != 0,
                  "inactive tagged variable member write rejected");
            check(strcmp(strval(var, vpiHexStrVal), "2a5") == 0,
                  "inactive write preserved whole tagged variable");
            v.format = vpiHexStrVal;
            v.value.str = (PLI_BYTE8*)"5a";
            vpi_put_value(vv, &v, 0, vpiNoDelay);
            check(vpi_chk_error(0) == 0,
                  "active variable member write accepted");
            check(strcmp(strval(var, vpiHexStrVal), "25a") == 0,
                  "active member write preserves tag");
      }

      if (i == 1 && failures == 0)
            vpi_printf("TAGGED UNION NET PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe4071";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
