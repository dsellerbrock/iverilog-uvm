#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

/* The probe reports the SAME checks before and after the fix so the red
   run is readable; only the name assertions change state. */
static unsigned failures;
static unsigned checks_;

static void check(int condition, const char *message)
{
      checks_ += 1;
      if (!condition) {
            vpi_printf("FAIL: %s\n", message);
            ++failures;
      }
}

static vpiHandle spec_of(const char *path)
{
      vpiHandle var = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      if (!var) return 0;
      return vpi_handle(vpiTypespec, var);
}

static int name_is(vpiHandle spec, const char *want)
{
      const char *name = spec ? vpi_get_str(vpiName, spec) : 0;
      if (!want)
            return name == 0;
      return name && strcmp(name, want) == 0;
}

static void check_named(const char *path, const char *name,
                        PLI_INT32 type, int width)
{
      vpiHandle spec = spec_of(path);
      check(spec != 0, path);
      check(name_is(spec, name), name);
      check(spec && vpi_get(vpiType, spec) == type, name);
      check(spec && vpi_get(vpiSize, spec) == width, name);
}

static PLI_INT32 check_at_start(p_cb_data data)
{
      vpiHandle a = spec_of("top.a");
      vpiHandle b = spec_of("top.b");
      vpiHandle bt = spec_of("top.bt");
      vpiHandle nd = spec_of("top.nd");
      vpiHandle multi = spec_of("top.multi");

      (void)data;

      /* A typedef of a built-in atom names the atom but is a rename, so
         the aliased typespec is the anonymous int (37.25 detail 1). */
      check_named("top.a", "myint", vpiIntTypespec, 32);
      check(a && vpi_handle(vpiTypedefAlias, a) != 0, "myint alias");
      check(a && name_is(vpi_handle(vpiTypedefAlias, a), 0),
            "myint alias is anonymous int");

      /* A chain of renames reaches the first definition's name. */
      check_named("top.b", "myint2", vpiIntTypespec, 32);
      check(b && name_is(vpi_handle(vpiTypedefAlias, b), "myint"),
            "myint2 alias is myint");
      check(b && name_is(vpi_handle(vpiTypedefAlias,
                                    vpi_handle(vpiTypedefAlias, b)), 0),
            "myint chain ends at the anonymous int");

      /* Single-range vector definitions keep their declared bounds. */
      check_named("top.bt", "byte_t", vpiLogicTypespec, 8);
      check(bt && vpi_get(vpiLeftRange, bt) == 7, "byte_t left");
      check(bt && vpi_get(vpiRightRange, bt) == 0, "byte_t right");

      /* [0:0] is an explicit range over a scalar, not a bare scalar. */
      check_named("top.nd", "onedef", vpiBitTypespec, 1);
      check(nd && vpi_get(vpiLeftRange, nd) == 0, "onedef left");
      check(nd && vpi_get(vpiRightRange, nd) == 0, "onedef right");

      check_named("top.ny", "nybble_t", vpiLogicTypespec, 4);
      check(spec_of("top.ny") && vpi_get(vpiLeftRange, spec_of("top.ny")) == 3,
            "nybble_t left");

      /* A same-width type with a different name or kind stays distinct. */
      check_named("top.b4", "bit4_t", vpiBitTypespec, 4);
      check_named("top.b2", "byte2_t", vpiLogicTypespec, 8);
      check(spec_of("top.bt") != spec_of("top.b2"), "distinct definitions");

      /* Anonymous built-in declarations stay unnamed. */
      check(name_is(spec_of("top.plain_bit"), 0), "plain bit stays anonymous");
      check(name_is(spec_of("top.plain_one"), 0), "plain [0:0] stays anonymous");
      check(name_is(spec_of("top.plain_vec"), 0), "plain vector stays anonymous");

      /* Multi-range declarations keep their existing typespec. */
      check(multi != 0, "multi-range typespec");
      check(name_is(multi, "multi_t"), "multi-range name unchanged");
      check(multi && vpi_get(vpiType, multi) == vpiLogicTypespec,
            "multi-range kind unchanged");

      if (!failures)
            vpi_printf("PASSED (%u checks)\nPASSED\n", checks_);
      return 0;
}

static void register_probe(void)
{
      s_cb_data cb = {0};
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = check_at_start;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
