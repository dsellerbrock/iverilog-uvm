/* Probe declared array types on object-backed aggregate members. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiPackedArrayTypespec
#define vpiPackedArrayTypespec 692
#endif
#ifndef vpiIndexTypespec
#define vpiIndexTypespec 702
#endif

static unsigned failures;
static unsigned checks;
static vpiHandle saved_ts;
static vpiHandle saved_fm;
static vpiHandle saved_pm;
static vpiHandle saved_da;
static vpiHandle saved_q;
static vpiHandle saved_aw;
static vpiHandle saved_sk;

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

static int int_value(vpiHandle h)
{
      s_vpi_value value;
      value.format = vpiIntVal;
      if (!h) return -1;
      vpi_get_value(h, &value);
      return value.value.integer;
}

static unsigned member_count(vpiHandle h)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, h);
      vpiHandle m;
      unsigned count = 0;
      while (it && (m = vpi_scan(it))) count += 1;
      return count;
}

static vpiHandle member_named(vpiHandle h, const char *name)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, h);
      vpiHandle m;
      while (it && (m = vpi_scan(it))) {
            const char *n = vpi_get_str(vpiName, m);
            if (n && strcmp(n, name) == 0) return m;
      }
      return 0;
}

static vpiHandle tspec_of(vpiHandle h)
{
      return h ? vpi_handle(vpiTypespec, h) : 0;
}

static unsigned range_count(vpiHandle spec)
{
      vpiHandle it = vpi_iterate(vpiRange, spec);
      vpiHandle r;
      unsigned count = 0;
      while (it && (r = vpi_scan(it))) count += 1;
      return count;
}

static void check_packed_struct(vpiHandle ts, const char *label)
{
      char text[160];
      snprintf(text, sizeof text, "%s is packed struct", label);
      expect(ts && vpi_get(vpiType, ts) == vpiStructTypespec, text);
      snprintf(text, sizeof text, "%s is packed", label);
      expect(ts && vpi_get(vpiPacked, ts) == 1, text);
      snprintf(text, sizeof text, "%s is not tagged", label);
      expect(ts && vpi_get(vpiTagged, ts) == 0, text);
      snprintf(text, sizeof text, "%s name", label);
      expect(ts && vpi_get_str(vpiName, ts) &&
             strcmp(vpi_get_str(vpiName, ts), "leaf_t") == 0, text);
      snprintf(text, sizeof text, "%s width", label);
      expect(ts && vpi_get(vpiSize, ts) == 3, text);
      snprintf(text, sizeof text, "%s terminates element walk", label);
      expect(ts && vpi_handle(vpiElemTypespec, ts) == 0, text);
      snprintf(text, sizeof text, "%s has two members", label);
      expect(ts && member_count(ts) == 2, text);

      vpiHandle m = member_named(ts, "a");
      vpiHandle mt = tspec_of(m);
      snprintf(text, sizeof text, "%s a type", label);
      expect(mt && vpi_get(vpiType, mt) == vpiLogicTypespec, text);
      snprintf(text, sizeof text, "%s a width", label);
      expect(mt && vpi_get(vpiSize, mt) == 2 &&
             vpi_get(vpiLeftRange, mt) == 1 &&
             vpi_get(vpiRightRange, mt) == 0, text);

      m = member_named(ts, "b");
      mt = tspec_of(m);
      snprintf(text, sizeof text, "%s b type", label);
      expect(mt && vpi_get(vpiType, mt) == vpiBitTypespec, text);
      snprintf(text, sizeof text, "%s b scalar", label);
      expect(mt && vpi_get(vpiSize, mt) == 1 &&
             vpi_get(vpiScalar, mt) == 1, text);
}

static void check_static_array(vpiHandle ts)
{
      expect(ts && vpi_get(vpiType, ts) == vpiArrayTypespec,
             "fm static array typespec");
      expect(ts && vpi_get(vpiArrayType, ts) == vpiStaticArray,
             "fm array kind");
      expect(ts && vpi_get_str(vpiName, ts) &&
             strcmp(vpi_get_str(vpiName, ts), "leaf_arr_alias_t") == 0,
             "fm alias name");
      vpiHandle under = ts ? vpi_handle(vpiTypedefAlias, ts) : 0;
      expect(under && vpi_get_str(vpiName, under) &&
             strcmp(vpi_get_str(vpiName, under), "leaf_arr_t") == 0,
             "fm alias target name");
      expect(under && vpi_get(vpiLeftRange, under) == 1 &&
             vpi_get(vpiRightRange, under) == 0 &&
             vpi_get(vpiSize, under) == 2,
             "fm outer declared bounds");

      vpiHandle it = under ? vpi_iterate(vpiRange, under) : 0;
      vpiHandle r0 = it ? vpi_scan(it) : 0;
      vpiHandle r1 = it ? vpi_scan(it) : 0;
      expect(r0 && r1 && vpi_scan(it) == 0 &&
             int_value(vpi_handle(vpiLeftRange, r0)) == 1 &&
             int_value(vpi_handle(vpiRightRange, r0)) == 0 &&
             int_value(vpi_handle(vpiLeftRange, r1)) == 3 &&
             int_value(vpi_handle(vpiRightRange, r1)) == 2,
             "fm ordered ranges");
      expect(r0 && r1 && vpi_get(vpiIndexTypespec, ts) == 0,
             "fm has no index typespec");

      vpiHandle d1 = under ? vpi_handle(vpiElemTypespec, under) : 0;
      expect(d1 && vpi_get(vpiType, d1) == vpiArrayTypespec &&
             vpi_get(vpiArrayType, d1) == vpiStaticArray &&
             vpi_get(vpiLeftRange, d1) == 3 &&
             vpi_get(vpiRightRange, d1) == 2 &&
             vpi_get(vpiSize, d1) == 2,
             "fm inner declared bounds");
      expect(d1 && vpi_get_str(vpiName, d1) == 0 &&
             vpi_handle(vpiTypedefAlias, d1) == 0,
             "fm inner dimension unnamed");

      vpiHandle leaf = d1 ? vpi_handle(vpiElemTypespec, d1) : 0;
      check_packed_struct(leaf, "fm leaf");
}

static void check_packed_array(vpiHandle ts)
{
      expect(ts && vpi_get(vpiType, ts) == vpiPackedArrayTypespec,
             "pm packed array typespec");
      expect(ts && vpi_get_str(vpiName, ts) &&
             strcmp(vpi_get_str(vpiName, ts), "leaf_parr_alias_t") == 0,
             "pm alias name");
      vpiHandle under = ts ? vpi_handle(vpiTypedefAlias, ts) : 0;
      expect(under && vpi_get_str(vpiName, under) &&
             strcmp(vpi_get_str(vpiName, under), "leaf_parr_t") == 0,
             "pm alias target name");
      expect(under && vpi_get(vpiLeftRange, under) == 1 &&
             vpi_get(vpiRightRange, under) == 0 &&
             vpi_get(vpiSize, under) == 6,
             "pm declared bounds and width");
      expect(under && range_count(under) == 1 &&
             vpi_get(vpiIndexTypespec, under) == 0,
             "pm range and index");

      vpiHandle leaf = under ? vpi_handle(vpiElemTypespec, under) : 0;
      check_packed_struct(leaf, "pm leaf");
}

static void check_dynamic(vpiHandle ts)
{
      expect(ts && vpi_get(vpiType, ts) == vpiArrayTypespec,
             "da dynamic array typespec");
      expect(ts && vpi_get(vpiArrayType, ts) == vpiDynamicArray,
             "da array kind");
      expect(ts && vpi_get(vpiSize, ts) == 0 && range_count(ts) == 0,
             "da has no declared bounds");
      expect(ts && vpi_handle(vpiLeftRange, ts) == 0 &&
             vpi_handle(vpiRightRange, ts) == 0 &&
             vpi_get(vpiIndexTypespec, ts) == 0,
             "da no range or index typespec");
      vpiHandle elem = ts ? vpi_handle(vpiElemTypespec, ts) : 0;
      expect(elem && vpi_get(vpiType, elem) == vpiIntTypespec &&
             vpi_get(vpiSize, elem) == 32,
             "da element int typespec");
}

static void check_queue(vpiHandle ts)
{
      expect(ts && vpi_get(vpiType, ts) == vpiArrayTypespec,
             "q queue typespec");
      expect(ts && vpi_get(vpiArrayType, ts) == vpiQueueArray,
             "q array kind");
      expect(ts && vpi_get(vpiSize, ts) == 0 && range_count(ts) == 0,
             "q has no declared bounds");
      expect(ts && vpi_handle(vpiLeftRange, ts) == 0 &&
             vpi_handle(vpiRightRange, ts) == 0 &&
             vpi_get(vpiIndexTypespec, ts) == 0,
             "q no range or index typespec");
      vpiHandle elem = ts ? vpi_handle(vpiElemTypespec, ts) : 0;
      expect(elem && vpi_get(vpiType, elem) == vpiBitTypespec &&
             vpi_get(vpiSize, elem) == 4 &&
             vpi_get(vpiLeftRange, elem) == 3 &&
             vpi_get(vpiRightRange, elem) == 0,
             "q element bit typespec");
}

static void check_assoc_wildcard(vpiHandle ts)
{
      expect(ts && vpi_get(vpiType, ts) == vpiArrayTypespec,
             "aw assoc array typespec");
      expect(ts && vpi_get(vpiArrayType, ts) == vpiAssocArray,
             "aw array kind");
      expect(ts && vpi_get(vpiSize, ts) == 0 && range_count(ts) == 0,
             "aw has no declared bounds");
      expect(ts && vpi_handle(vpiLeftRange, ts) == 0 &&
             vpi_handle(vpiRightRange, ts) == 0 &&
             vpi_get(vpiIndexTypespec, ts) == 0,
             "aw wildcard has no index typespec");
      vpiHandle elem = ts ? vpi_handle(vpiElemTypespec, ts) : 0;
      expect(elem && vpi_get(vpiType, elem) == vpiIntTypespec &&
             vpi_get(vpiSize, elem) == 32,
             "aw element int typespec");
}

static void check_assoc_typed(vpiHandle ts)
{
      expect(ts && vpi_get(vpiType, ts) == vpiArrayTypespec,
             "sk assoc array typespec");
      expect(ts && vpi_get(vpiArrayType, ts) == vpiAssocArray,
             "sk array kind");
      expect(ts && vpi_get(vpiSize, ts) == 0 && range_count(ts) == 0,
             "sk has no declared bounds");
      expect(ts && vpi_handle(vpiLeftRange, ts) == 0 &&
             vpi_handle(vpiRightRange, ts) == 0,
             "sk no declared range");
      vpiHandle index = ts ? vpi_handle(vpiIndexTypespec, ts) : 0;
      expect(index && vpi_get(vpiType, index) == vpiIntTypespec &&
             vpi_get(vpiSize, index) == 32,
             "sk typed int index typespec");
      vpiHandle elem = ts ? vpi_handle(vpiElemTypespec, ts) : 0;
      expect(elem && vpi_get(vpiType, elem) == vpiStringTypespec,
             "sk element string typespec");
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;
      vpiHandle s = lookup("issue4051_array_member_typespec.s");
      vpiHandle ts = tspec_of(s);

      expect(ts && vpi_get(vpiType, ts) == vpiStructTypespec,
             "aggregate struct typespec");
      expect(ts && vpi_get(vpiPacked, ts) == 0 &&
             vpi_get(vpiTagged, ts) == 0,
             "aggregate unpacked flags");
      expect(ts && vpi_get_str(vpiName, ts) &&
             strcmp(vpi_get_str(vpiName, ts), "agg_t") == 0,
             "aggregate typedef name");
      expect(ts && member_count(ts) == 6,
             "aggregate member count");

      vpiHandle fm_m = member_named(ts, "fm");
      vpiHandle pm_m = member_named(ts, "pm");
      vpiHandle da_m = member_named(ts, "da");
      vpiHandle q_m = member_named(ts, "q");
      vpiHandle aw_m = member_named(ts, "aw");
      vpiHandle sk_m = member_named(ts, "sk");
      vpiHandle fm_ts = tspec_of(fm_m);
      vpiHandle pm_ts = tspec_of(pm_m);
      vpiHandle da_ts = tspec_of(da_m);
      vpiHandle q_ts = tspec_of(q_m);
      vpiHandle aw_ts = tspec_of(aw_m);
      vpiHandle sk_ts = tspec_of(sk_m);

      check_static_array(fm_ts);
      check_packed_array(pm_ts);
      check_dynamic(da_ts);
      check_queue(q_ts);
      check_assoc_wildcard(aw_ts);
      check_assoc_typed(sk_ts);

      int first_call = (saved_ts == 0);
      if (first_call) {
            saved_ts = ts;
            saved_fm = fm_ts;
            saved_pm = pm_ts;
            saved_da = da_ts;
            saved_q = q_ts;
            saved_aw = aw_ts;
            saved_sk = sk_ts;
      }
      expect(ts == saved_ts, "aggregate typespec stable after resize");
      expect(fm_ts == saved_fm, "fm typespec stable after resize");
      expect(pm_ts == saved_pm, "pm typespec stable after resize");
      expect(da_ts == saved_da, "da typespec stable after resize");
      expect(q_ts == saved_q, "q typespec stable after resize");
      expect(aw_ts == saved_aw, "aw typespec stable after resize");
      expect(sk_ts == saved_sk, "sk typespec stable after resize");

      if (!failures && first_call)
            vpi_printf("PASSED (%u checks)\nPASSED\n", checks);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4051";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
