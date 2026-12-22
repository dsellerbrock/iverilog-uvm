#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiPackedArrayTypespec
#define vpiPackedArrayTypespec 692
#endif
#ifndef vpiElemTypespec
#define vpiElemTypespec 704
#endif

static int failures;
static int checks;

static void check(const char *what, int ok)
{
      checks += 1;
      if (!ok) {
            vpi_printf("FAILED: %s\n", what);
            failures += 1;
      }
}

static void check_int(const char *what, int got, int want)
{
      checks += 1;
      if (got != want) {
            vpi_printf("FAILED: %s got %d want %d\n", what, got, want);
            failures += 1;
      }
}

static void check_str(const char *what, const char *got, const char *want)
{
      checks += 1;
      if ((!got && want) || (got && !want) || (got && strcmp(got, want) != 0)) {
            vpi_printf("FAILED: %s got %s want %s\n", what,
                       got ? got : "NULL", want ? want : "NULL");
            failures += 1;
      }
}

static void check_range(const char *what, vpiHandle spec, int left, int right)
{
      check_int(what, spec ? vpi_get(vpiLeftRange, spec) : -9999, left);
      check_int(what, spec ? vpi_get(vpiRightRange, spec) : -9999, right);
}

static void check_ranges(const char *what, vpiHandle spec,
                         const int *left, const int *right, int count)
{
      vpiHandle it = vpi_iterate(vpiRange, spec), range;
      int n = 0;
      while (it && (range = vpi_scan(it))) {
            if (n < count) {
                  s_vpi_value lv, rv;
                  lv.format = vpiIntVal;
                  rv.format = vpiIntVal;
                  vpi_get_value(vpi_handle(vpiLeftRange, range), &lv);
                  vpi_get_value(vpi_handle(vpiRightRange, range), &rv);
                  if (lv.value.integer != left[n]) {
                        vpi_printf("FAILED: %s range %d left got %d want %d\n",
                                   what, n, lv.value.integer, left[n]);
                        failures += 1;
                  }
                  if (rv.value.integer != right[n]) {
                        vpi_printf("FAILED: %s range %d right got %d want %d\n",
                                   what, n, rv.value.integer, right[n]);
                        failures += 1;
                  }
            }
            n += 1;
      }
      check_int(what, n, count);
}

static PLI_INT32 probe(p_cb_data cb)
{
      static const int pair_l[] = { 1, 7 }, pair_r[] = { 0, 0 };
      static const int outer_l[] = { 3, 1 }, outer_r[] = { 0, 0 };
      vpiHandle p, q, qa, spec, elem, inner, leaf, alias, member, mt;
      (void)cb;

      p = vpi_handle_by_name((PLI_BYTE8*)"issue4055_packed_variable_typespec.p", 0);
      q = vpi_handle_by_name((PLI_BYTE8*)"issue4055_packed_variable_typespec.q", 0);
      qa = vpi_handle_by_name((PLI_BYTE8*)"issue4055_packed_variable_typespec.qa", 0);
      check("p handle", p != 0);
      check("q handle", q != 0);
      check("qa handle", qa != 0);

      /* pair_alias aliases pair, whose element is the named octet vector. */
      spec = p ? vpi_handle(vpiTypespec, p) : 0;
      check("p typespec", spec != 0);
      check_int("p kind", spec ? vpi_get(vpiType, spec) : -1,
                vpiPackedArrayTypespec);
      check_str("p name", spec ? vpi_get_str(vpiName, spec) : 0, "pair_alias");
      check_int("p size", spec ? vpi_get(vpiSize, spec) : -1, 16);
      check_range("p range", spec, 1, 0);
      check_ranges("p ranges", spec, pair_l, pair_r, 2);

      alias = spec ? vpi_handle(vpiTypedefAlias, spec) : 0;
      check("p alias target", alias != 0);
      check_int("pair kind", alias ? vpi_get(vpiType, alias) : -1,
                vpiPackedArrayTypespec);
      check_str("pair name", alias ? vpi_get_str(vpiName, alias) : 0, "pair");
      check_int("pair size", alias ? vpi_get(vpiSize, alias) : -1, 16);
      check_range("pair range", alias, 1, 0);
      check("pair terminal alias",
            !(alias && vpi_handle(vpiTypedefAlias, alias)));

      elem = alias ? vpi_handle(vpiElemTypespec, alias) : 0;
      check("pair element", elem != 0);
      check_int("octet kind", elem ? vpi_get(vpiType, elem) : -1,
                vpiLogicTypespec);
      check_str("octet name", elem ? vpi_get_str(vpiName, elem) : 0, "octet");
      check_int("octet size", elem ? vpi_get(vpiSize, elem) : -1, 8);
      check_range("octet range", elem, 7, 0);
      check("octet terminal", !(elem && vpi_handle(vpiElemTypespec, elem)));
      check("p alias element", elem && vpi_handle(vpiElemTypespec, spec) == elem);

      /* Two named dimension layers over a packed struct leaf. */
      spec = q ? vpi_handle(vpiTypespec, q) : 0;
      check("q typespec", spec != 0);
      check_int("q kind", spec ? vpi_get(vpiType, spec) : -1,
                vpiPackedArrayTypespec);
      check_str("q name", spec ? vpi_get_str(vpiName, spec) : 0, "outer_t");
      check_int("q size", spec ? vpi_get(vpiSize, spec) : -1, 264);
      check_range("q range", spec, 3, 0);
      check_ranges("q ranges", spec, outer_l, outer_r, 2);
      check("q terminal alias", !(spec && vpi_handle(vpiTypedefAlias, spec)));

      inner = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check("q element", inner != 0);
      check_int("inner kind", inner ? vpi_get(vpiType, inner) : -1,
                vpiPackedArrayTypespec);
      check_str("inner name", inner ? vpi_get_str(vpiName, inner) : 0,
                "inner_t");
      check_int("inner size", inner ? vpi_get(vpiSize, inner) : -1, 66);
      check_range("inner range", inner, 1, 0);
      check("inner terminal alias",
            !(inner && vpi_handle(vpiTypedefAlias, inner)));

      leaf = inner ? vpi_handle(vpiElemTypespec, inner) : 0;
      check("leaf typespec", leaf != 0);
      check_int("leaf kind", leaf ? vpi_get(vpiType, leaf) : -1,
                vpiStructTypespec);
      check_str("leaf name", leaf ? vpi_get_str(vpiName, leaf) : 0, "leaf_t");
      check_int("leaf size", leaf ? vpi_get(vpiSize, leaf) : -1, 33);
      check_int("leaf packed", leaf ? vpi_get(vpiPacked, leaf) : -1, 1);
      check("leaf terminal",
            !(leaf && vpi_handle(vpiElemTypespec, leaf)));

      member = leaf ? vpi_iterate(vpiTypespecMember, leaf) : 0;
      member = member ? vpi_scan(member) : 0;
      mt = member ? vpi_handle(vpiTypespec, member) : 0;
      check_str("member 0 name", member ? vpi_get_str(vpiName, member) : 0,
                "i");
      check_int("member 0 kind", mt ? vpi_get(vpiType, mt) : -1,
                vpiBitTypespec);
      check_int("member 0 size", mt ? vpi_get(vpiSize, mt) : -1, 32);
      check_int("member 0 signed", mt ? vpi_get(vpiSigned, mt) : -1, 1);
      check_range("member 0 range", mt, 31, 0);
      member = leaf ? vpi_iterate(vpiTypespecMember, leaf) : 0;
      if (member) (void)vpi_scan(member);
      member = member ? vpi_scan(member) : 0;
      mt = member ? vpi_handle(vpiTypespec, member) : 0;
      check_str("member 1 name", member ? vpi_get_str(vpiName, member) : 0,
                "b");
      check_int("member 1 kind", mt ? vpi_get(vpiType, mt) : -1,
                vpiBitTypespec);
      check_int("member 1 size", mt ? vpi_get(vpiSize, mt) : -1, 1);

      /* Pure alias of the outer named layer delegates to outer_t. */
      spec = qa ? vpi_handle(vpiTypespec, qa) : 0;
      check("qa typespec", spec != 0);
      check_int("qa kind", spec ? vpi_get(vpiType, spec) : -1,
                vpiPackedArrayTypespec);
      check_str("qa name", spec ? vpi_get_str(vpiName, spec) : 0,
                "outer_alias");
      check_int("qa size", spec ? vpi_get(vpiSize, spec) : -1, 264);
      check_range("qa range", spec, 3, 0);
      alias = spec ? vpi_handle(vpiTypedefAlias, spec) : 0;
      check("qa alias target", alias != 0);
      check_str("qa target name", alias ? vpi_get_str(vpiName, alias) : 0,
                "outer_t");
      check_int("qa target kind", alias ? vpi_get(vpiType, alias) : -1,
                vpiPackedArrayTypespec);
      check("qa target terminal alias",
            !(alias && vpi_handle(vpiTypedefAlias, alias)));
      inner = alias ? vpi_handle(vpiElemTypespec, alias) : 0;
      check("qa target element", inner != 0);
      check_str("qa target element name",
                inner ? vpi_get_str(vpiName, inner) : 0, "inner_t");

      if (!failures)
            vpi_printf("PASSED (%d checks)\nPASSED\n", checks);
      return 0;
}

static PLI_INT32 check_value(p_cb_data cb)
{
      vpiHandle p = vpi_handle_by_name(
            (PLI_BYTE8*)"issue4055_packed_variable_typespec.p", 0);
      s_vpi_value value;
      (void)cb;
      value.format = vpiBinStrVal;
      if (p) vpi_get_value(p, &value);
      check_str("p value", p ? value.value.str : 0, "0011110011110001");
      return 0;
}

static void register_probe(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = probe;
      vpi_register_cb(&cb);
      cb.reason = cbEndOfSimulation;
      cb.cb_rtn = check_value;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
