#include <stdio.h>
#include <string.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int failures;

static void check_int(const char*what, int got, int want)
{
      if (got != want) {
            vpi_printf("FAILED: %s got %d want %d\n", what, got, want);
            failures += 1;
      }
}

static void check_str(const char*what, const char*got, const char*want)
{
      if ((!got && want) || (got && !want) || (got && strcmp(got, want) != 0)) {
            vpi_printf("FAILED: %s got %s want %s\n", what,
                       got ? got : "NULL", want ? want : "NULL");
            failures += 1;
      }
}

static vpiHandle param(const char*name)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)name, 0);
      if (!h || vpi_get(vpiType, h) != vpiParameter) {
            vpi_printf("FAILED: %s parameter handle\n", name);
            failures += 1;
            return 0;
      }
      return h;
}

static void check_bin(const char*what, vpiHandle p, const char*want)
{
      s_vpi_value v;
      if (!p) return;
      v.format = vpiBinStrVal;
      vpi_get_value(p, &v);
      check_str(what, v.value.str, want);
}

static int range_value(vpiHandle range, int code)
{
      s_vpi_value v;
      v.format = vpiIntVal;
      vpi_get_value(vpi_handle(code, range), &v);
      return v.value.integer;
}

static void check_range(const char*what, vpiHandle spec, int left, int right)
{
      vpiHandle range;
      if (!spec) return;
      check_int(what, vpi_get(vpiLeftRange, spec), left);
      check_int(what, vpi_get(vpiRightRange, spec), right);
      range = vpi_handle(vpiLeftRange, spec);
      if (range) {
            s_vpi_value v;
            v.format = vpiIntVal;
            vpi_get_value(range, &v);
            check_int(what, v.value.integer, left);
      } else {
            check_int(what, 0, left);
      }
      range = vpi_handle(vpiRightRange, spec);
      if (range) {
            s_vpi_value v;
            v.format = vpiIntVal;
            vpi_get_value(range, &v);
            check_int(what, v.value.integer, right);
      } else {
            check_int(what, 0, right);
      }
}

static void check_ranges(const char*what, vpiHandle spec,
                         const int*left, const int*right, int count)
{
      vpiHandle it, range;
      int idx = 0;
      if (!spec) return;
      it = vpi_iterate(vpiRange, spec);
      while (it && (range = vpi_scan(it))) {
            if (idx < count) {
                  check_int(what, range_value(range, vpiLeftRange), left[idx]);
                  check_int(what, range_value(range, vpiRightRange), right[idx]);
            }
            idx += 1;
      }
      check_int(what, idx, count);
}

static void check_members(vpiHandle spec)
{
      vpiHandle it = vpi_iterate(vpiTypespecMember, spec), member, mt;
      int n = 0;
      while (it && (member = vpi_scan(it))) {
            mt = vpi_handle(vpiTypespec, member);
            if (n == 0) {
                  check_str("leaf_t member 0", vpi_get_str(vpiName, member), "v");
                  check_int("leaf_t member 0 kind", vpi_get(vpiType, mt),
                            vpiLogicTypespec);
                  check_int("leaf_t member 0 size", vpi_get(vpiSize, mt), 2);
                  check_int("leaf_t member 0 left", vpi_get(vpiLeftRange, mt), 1);
                  check_int("leaf_t member 0 right", vpi_get(vpiRightRange, mt), 0);
            } else if (n == 1) {
                  check_str("leaf_t member 1", vpi_get_str(vpiName, member), "b");
                  check_int("leaf_t member 1 kind", vpi_get(vpiType, mt),
                            vpiBitTypespec);
                  check_int("leaf_t member 1 size", vpi_get(vpiSize, mt), 1);
            }
            n += 1;
      }
      check_int("leaf_t member count", n, 2);
}

static PLI_INT32 probe(p_cb_data cb)
{
      static const int d_l[] = { 2, 1 }, d_r[] = { 3, -1 };
      static const int p_l[] = { 1, 2 }, p_r[] = { 4, 0 };
      static const int q_l[] = { 1, 7 }, q_r[] = { 0, 0 };
      static const int inner_l[] = { 2 }, inner_r[] = { 0 };
      static const int octet_l[] = { 7 }, octet_r[] = { 0 };
      vpiHandle p, spec, elem, leaf, alias;
      (void)cb;

      /* Plain multidimensional packed vector parameter. */
      p = param("issue4038_param_packed_typespec.D");
      spec = p ? vpi_handle(vpiTypespec, p) : 0;
      if (spec) {
            check_int("D root kind", vpi_get(vpiType, spec),
                      vpiPackedArrayTypespec);
            check_str("D root name", vpi_get_str(vpiName, spec), 0);
            check_range("D root range", spec, 2, 3);
            check_int("D root size", vpi_get(vpiSize, spec), 6);
            check_ranges("D root ranges", spec, d_l, d_r, 2);
            elem = vpi_handle(vpiElemTypespec, spec);
            if (!elem) {
                  vpi_printf("FAILED: D element typespec is null\n");
                  failures += 1;
            } else {
                  check_int("D elem kind", vpi_get(vpiType, elem),
                            vpiLogicTypespec);
                  check_str("D elem name", vpi_get_str(vpiName, elem), 0);
                  check_range("D elem range", elem, 1, -1);
                  check_int("D elem size", vpi_get(vpiSize, elem), 3);
                  check_ranges("D elem ranges", elem, d_l + 1, d_r + 1, 1);
                  check_int("D elem terminal",
                            !!vpi_handle(vpiElemTypespec, elem), 0);
            }
      }
      check_bin("D value", p, "010101");

      /* Two typedef-packed layers over a named packed struct. */
      p = param("issue4038_param_packed_typespec.P");
      spec = p ? vpi_handle(vpiTypespec, p) : 0;
      if (spec) {
            check_int("P root kind", vpi_get(vpiType, spec),
                      vpiPackedArrayTypespec);
            check_str("P root name", vpi_get_str(vpiName, spec), "outer_t");
            check_range("P root range", spec, 1, 4);
            check_int("P root size", vpi_get(vpiSize, spec), 36);
            check_ranges("P root ranges", spec, p_l, p_r, 2);
            check_int("P root alias", !!vpi_handle(vpiTypedefAlias, spec), 0);
            elem = vpi_handle(vpiElemTypespec, spec);
            if (!elem) {
                  vpi_printf("FAILED: P inner typespec is null\n");
                  failures += 1;
            } else {
                  check_int("P inner kind", vpi_get(vpiType, elem),
                            vpiPackedArrayTypespec);
                  check_str("P inner name", vpi_get_str(vpiName, elem),
                            "inner_t");
                  check_range("P inner range", elem, 2, 0);
                  check_int("P inner size", vpi_get(vpiSize, elem), 9);
                  check_ranges("P inner ranges", elem, inner_l, inner_r, 1);
                  check_int("P inner alias",
                            !!vpi_handle(vpiTypedefAlias, elem), 0);
                  leaf = vpi_handle(vpiElemTypespec, elem);
                  if (!leaf) {
                        vpi_printf("FAILED: P leaf typespec is null\n");
                        failures += 1;
                  } else {
                        check_int("P leaf kind", vpi_get(vpiType, leaf),
                                  vpiStructTypespec);
                        check_str("P leaf name", vpi_get_str(vpiName, leaf),
                                  "leaf_t");
                        check_int("P leaf size", vpi_get(vpiSize, leaf), 3);
                        check_int("P leaf packed", vpi_get(vpiPacked, leaf), 1);
                        check_members(leaf);
                        check_int("P leaf terminal",
                                  !!vpi_handle(vpiElemTypespec, leaf), 0);
                  }
            }
      }
      check_bin("P value", p, "000100100011010001010110011110001001");

      /* Pure alias delegates range and element queries to its target. */
      p = param("issue4038_param_packed_typespec.A");
      spec = p ? vpi_handle(vpiTypespec, p) : 0;
      if (spec) {
            check_int("A root kind", vpi_get(vpiType, spec),
                      vpiPackedArrayTypespec);
            check_str("A root name", vpi_get_str(vpiName, spec),
                      "outer_alias_t");
            check_range("A root range", spec, 1, 4);
            check_int("A root size", vpi_get(vpiSize, spec), 36);
            check_ranges("A root ranges", spec, p_l, p_r, 2);
            alias = vpi_handle(vpiTypedefAlias, spec);
            if (!alias) {
                  vpi_printf("FAILED: A alias target is null\n");
                  failures += 1;
            } else {
                  check_int("A target kind", vpi_get(vpiType, alias),
                            vpiPackedArrayTypespec);
                  check_str("A target name", vpi_get_str(vpiName, alias),
                            "outer_t");
                  check_range("A target range", alias, 1, 4);
                  check_int("A target size", vpi_get(vpiSize, alias), 36);
                  check_int("A target alias",
                            !!vpi_handle(vpiTypedefAlias, alias), 0);
                  check_str("A target elem", vpi_get_str(vpiName,
                            vpi_handle(vpiElemTypespec, alias)), "inner_t");
            }
            elem = vpi_handle(vpiElemTypespec, spec);
            check_str("A elem name", vpi_get_str(vpiName, elem), "inner_t");
            check_range("A elem range", elem, 2, 0);
      }
      check_bin("A value", p, "101010111100110111101111000000010010");

      /* Packed array over a named packed vector typedef. */
      p = param("issue4038_param_packed_typespec.Q");
      spec = p ? vpi_handle(vpiTypespec, p) : 0;
      if (spec) {
            check_int("Q root kind", vpi_get(vpiType, spec),
                      vpiPackedArrayTypespec);
            check_str("Q root name", vpi_get_str(vpiName, spec), "pair_t");
            check_range("Q root range", spec, 1, 0);
            check_int("Q root size", vpi_get(vpiSize, spec), 16);
            check_ranges("Q root ranges", spec, q_l, q_r, 2);
            elem = vpi_handle(vpiElemTypespec, spec);
            if (!elem) {
                  vpi_printf("FAILED: Q element typespec is null\n");
                  failures += 1;
            } else {
                  check_int("Q elem kind", vpi_get(vpiType, elem),
                            vpiLogicTypespec);
                  check_str("Q elem name", vpi_get_str(vpiName, elem),
                            "octet_t");
                  check_range("Q elem range", elem, 7, 0);
                  check_int("Q elem size", vpi_get(vpiSize, elem), 8);
                  check_ranges("Q elem ranges", elem, octet_l, octet_r, 1);
                  check_int("Q elem terminal",
                            !!vpi_handle(vpiElemTypespec, elem), 0);
            }
      }
      check_bin("Q value", p, "1010010111000011");

      if (!failures)
            vpi_printf("PASSED\n");
      return 0;
}

static void startup(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = probe;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { startup, 0 };
