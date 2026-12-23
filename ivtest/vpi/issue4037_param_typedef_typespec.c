#include <stdio.h>
#include <string.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int failures;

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

static void check_int(const char*what, int got, int want)
{
      if (got != want) {
            vpi_printf("FAILED: %s got %d want %d\n", what, got, want);
            failures += 1;
      }
}

static void check_str(const char*what, const char*got, const char*want)
{
      if (!got || strcmp(got, want) != 0) {
            vpi_printf("FAILED: %s got %s want %s\n", what,
                       got ? got : "NULL", want);
            failures += 1;
      }
}

static void chain_of(vpiHandle ts, char*buf, size_t len)
{
      buf[0] = 0;
      while (ts) {
            const char*n = vpi_get_str(vpiName, ts);
            if (*buf) strncat(buf, ">", len - strlen(buf) - 1);
            strncat(buf, n ? n : "NULL", len - strlen(buf) - 1);
            ts = vpi_handle(vpiTypedefAlias, ts);
      }
}

static int param_value(vpiHandle p)
{
      s_vpi_value v;
      v.format = vpiIntVal;
      vpi_get_value(p, &v);
      return v.value.integer;
}

static PLI_INT32 probe(p_cb_data cb)
{
      vpiHandle p, e, s, u, ts, a, it, m, mt;
      char chain[128];
      int n;
      (void)cb;

      /* Typedef alias chain on a value parameter. */
      p = param("issue4037_param_typedef_typespec.P");
      if (p) {
            ts = vpi_handle(vpiTypespec, p);
            if (!ts) {
                  vpi_printf("FAILED: alias parameter typespec is null\n");
                  failures += 1;
            } else {
                  chain_of(ts, chain, sizeof chain);
                  check_str("alias chain", chain, "alias_t>base_t>NULL");
                  check_int("alias final kind", vpi_get(vpiType, ts),
                            vpiByteTypespec);
                  check_int("alias size", vpi_get(vpiSize, ts), 8);
                  check_int("alias signed", vpi_get(vpiSigned, ts), 1);
                  a = vpi_handle(vpiTypedefAlias, ts);
                  check_int("base_t kind", vpi_get(vpiType, a),
                            vpiByteTypespec);
                  check_int("base_t name", strcmp(vpi_get_str(vpiName, a),
                                                  "base_t"), 0);
                  a = vpi_handle(vpiTypedefAlias, a);
                  check_int("builtin alias terminator",
                            !!vpi_handle(vpiTypedefAlias, a), 0);
            }
            check_int("P value", param_value(p), -91);
      }

      /* Typed enum parameter references its enum record. */
      e = param("issue4037_param_typedef_typespec.E");
      if (e) {
            ts = vpi_handle(vpiTypespec, e);
            if (!ts) {
                  vpi_printf("FAILED: enum parameter typespec is null\n");
                  failures += 1;
            } else {
                  check_int("enum kind", vpi_get(vpiType, ts),
                            vpiEnumTypespec);
                  check_str("enum name", vpi_get_str(vpiName, ts), "color_t");
                  check_int("enum base kind", vpi_get(vpiBaseTypespec, ts),
                            vpiLogicTypespec);
                  n = 0;
                  it = vpi_iterate(vpiEnumConst, ts);
                  while (it && (m = vpi_scan(it))) {
                        s_vpi_value v;
                        v.format = vpiIntVal;
                        vpi_get_value(m, &v);
                        if (n == 0) {
                              check_str("enum literal 0",
                                        vpi_get_str(vpiName, m), "RED");
                              check_int("enum value 0", v.value.integer, 2);
                        } else if (n == 1) {
                              check_str("enum literal 1",
                                        vpi_get_str(vpiName, m), "GREEN");
                              check_int("enum value 1", v.value.integer, 9);
                        }
                        n += 1;
                  }
                  check_int("enum constant count", n, 2);
            }
            check_int("E value", param_value(e), 9);
      }

      /* Packed struct members and their own types. */
      s = param("issue4037_param_typedef_typespec.S");
      if (s) {
            ts = vpi_handle(vpiTypespec, s);
            if (!ts) {
                  vpi_printf("FAILED: struct parameter typespec is null\n");
                  failures += 1;
            } else {
                  check_int("struct kind", vpi_get(vpiType, ts),
                            vpiStructTypespec);
                  check_str("struct name", vpi_get_str(vpiName, ts), "ps_t");
                  check_int("struct packed", vpi_get(vpiPacked, ts), 1);
                  check_int("struct size", vpi_get(vpiSize, ts), 3);
                  it = vpi_iterate(vpiTypespecMember, ts);
                  n = 0;
                  while (it && (m = vpi_scan(it))) {
                        mt = vpi_handle(vpiTypespec, m);
                        if (n == 0) {
                              check_str("struct member 0 name",
                                        vpi_get_str(vpiName, m), "hi");
                              check_int("struct member 0 kind",
                                        vpi_get(vpiType, mt),
                                        vpiLogicTypespec);
                              check_int("struct member 0 size",
                                        vpi_get(vpiSize, mt), 2);
                        } else if (n == 1) {
                              check_str("struct member 1 name",
                                        vpi_get_str(vpiName, m), "lo");
                              check_int("struct member 1 kind",
                                        vpi_get(vpiType, mt),
                                        vpiBitTypespec);
                              check_int("struct member 1 size",
                                        vpi_get(vpiSize, mt), 1);
                        }
                        n += 1;
                  }
                  check_int("struct member count", n, 2);
            }
            check_int("S value", param_value(s), 5);
      }

      /* Packed union members and their separate widths. */
      u = param("issue4037_param_typedef_typespec.U");
      if (u) {
            ts = vpi_handle(vpiTypespec, u);
            if (!ts) {
                  vpi_printf("FAILED: union parameter typespec is null\n");
                  failures += 1;
            } else {
                  check_int("union kind", vpi_get(vpiType, ts),
                            vpiUnionTypespec);
                  check_str("union name", vpi_get_str(vpiName, ts), "pu_t");
                  check_int("union packed", vpi_get(vpiPacked, ts), 1);
                  check_int("union size", vpi_get(vpiSize, ts), 4);
                  it = vpi_iterate(vpiTypespecMember, ts);
                  n = 0;
                  while (it && (m = vpi_scan(it))) {
                        mt = vpi_handle(vpiTypespec, m);
                        if (n == 0) {
                              check_str("union member 0 name",
                                        vpi_get_str(vpiName, m), "b");
                              check_int("union member 0 kind",
                                        vpi_get(vpiType, mt),
                                        vpiLogicTypespec);
                              check_int("union member 0 size",
                                        vpi_get(vpiSize, mt), 4);
                        } else if (n == 1) {
                              check_str("union member 1 name",
                                        vpi_get_str(vpiName, m), "n");
                              check_int("union member 1 kind",
                                        vpi_get(vpiType, mt),
                                        vpiBitTypespec);
                              check_int("union member 1 size",
                                        vpi_get(vpiSize, mt), 4);
                        }
                        n += 1;
                  }
                  check_int("union member count", n, 2);
            }
            check_int("U value", param_value(u), 6);
      }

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
