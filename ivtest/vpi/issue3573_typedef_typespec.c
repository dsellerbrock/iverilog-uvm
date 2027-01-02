#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int checks;
static int fails;

static void check(const char *what, int ok)
{
      checks += 1;
      if (!ok) {
            vpi_printf("FAILED: %s\n", what);
            fails += 1;
      }
}

static void check_int(const char *what, int got, int want)
{
      checks += 1;
      if (got != want) {
            vpi_printf("FAILED: %s got %d want %d\n", what, got, want);
            fails += 1;
      }
}

static void check_str(const char *what, const char *got, const char *want)
{
      checks += 1;
      if ((!got && want) || (got && !want) ||
          (got && want && strcmp(got, want) != 0)) {
            vpi_printf("FAILED: %s got %s want %s\n", what,
                       got ? got : "NULL", want ? want : "NULL");
            fails += 1;
      }
}

static vpiHandle spec_of(const char *name, vpiHandle *var)
{
      char path[128];
      snprintf(path, sizeof path, "issue3573_typedef_typespec.%s", name);
      *var = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      check("variable handle", *var != 0);
      vpiHandle spec = *var ? vpi_handle(vpiTypespec, *var) : 0;
      check("typespec handle", spec != 0);
      return spec;
}

static void check_container(const char *label, const char *name,
                            vpiHandle spec, int code, int kind,
                            const char *alias_name)
{
      vpiHandle alias;
      char what[128];

      snprintf(what, sizeof what, "%s typespec code", label);
      check_int(what, spec ? vpi_get(vpiType, spec) : -1, code);
      snprintf(what, sizeof what, "%s typespec name", label);
      check_str(what, spec ? vpi_get_str(vpiName, spec) : 0, name);
      snprintf(what, sizeof what, "%s array kind", label);
      check_int(what, spec ? vpi_get(vpiArrayType, spec) : -1, kind);
      alias = spec ? vpi_handle(vpiTypedefAlias, spec) : 0;
      if (alias_name) {
            snprintf(what, sizeof what, "%s typedef alias", label);
            check(what, alias != 0);
            snprintf(what, sizeof what, "%s alias name", label);
            check_str(what, alias ? vpi_get_str(vpiName, alias) : 0,
                      alias_name);
            snprintf(what, sizeof what, "%s alias array kind", label);
            check_int(what, alias ? vpi_get(vpiArrayType, alias) : -1,
                      kind);
      } else {
            snprintf(what, sizeof what, "%s has no alias", label);
            check(what, alias == 0);
      }
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      vpiHandle var, spec, alias, elem, index;
      (void)user_data;

      /* Original scalar typedef cases. */
      spec = spec_of("t2", &var);
      check_int("t2 type", spec ? vpi_get(vpiType, spec) : -1,
                vpiTimeTypespec);
      check_str("t2 name", spec ? vpi_get_str(vpiName, spec) : 0, 0);
      spec = spec_of("i2", &var);
      check_int("i2 type", spec ? vpi_get(vpiType, spec) : -1,
                vpiIntTypespec);
      check_str("i2 name", spec ? vpi_get_str(vpiName, spec) : 0, 0);
      spec = spec_of("a", &var);
      check_str("a name", spec ? vpi_get_str(vpiName, spec) : 0, "myint");
      alias = spec ? vpi_handle(vpiTypedefAlias, spec) : 0;
      check("a alias", alias != 0);
      spec = spec_of("b", &var);
      check_str("b name", spec ? vpi_get_str(vpiName, spec) : 0, "myint2");
      alias = spec ? vpi_handle(vpiTypedefAlias, spec) : 0;
      check("b alias", alias != 0);
      check_str("b alias name",
                alias ? vpi_get_str(vpiName, alias) : 0, "myint");
      spec = spec_of("t", &var);
      check_str("t name", spec ? vpi_get_str(vpiName, spec) : 0, "my_time");
      alias = spec ? vpi_handle(vpiTypedefAlias, spec) : 0;
      check("t alias", alias != 0);
      spec = spec_of("bt", &var);
      check_str("bt name", spec ? vpi_get_str(vpiName, spec) : 0, "byte_t");
      check_int("bt size", spec ? vpi_get(vpiSize, spec) : -1, 8);

      /* Container typedefs without a nested alias chain. */
      spec = spec_of("tda", &var);
      check_int("tda declared kind", vpi_get(vpiArrayType, var),
                vpiDynamicArray);
      check_container("tda", "int_da_t", spec, vpiArrayTypespec,
                      vpiDynamicArray, 0);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("tda element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);

      spec = spec_of("tq", &var);
      check_container("tq", "int_q_t", spec, vpiArrayTypespec,
                      vpiQueueArray, 0);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("tq element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);

      spec = spec_of("taa", &var);
      check_container("taa", "int_aa_t", spec, vpiArrayTypespec,
                      vpiAssocArray, 0);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      index = spec ? vpi_handle(vpiIndexTypespec, spec) : 0;
      check_int("taa element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);
      check_int("taa index type", index ? vpi_get(vpiType, index) : -1,
                vpiStringTypespec);

      /* Nested typedef aliases of each container kind. */
      spec = spec_of("tda2", &var);
      check_container("tda2", "int_da2_t", spec, vpiArrayTypespec,
                      vpiDynamicArray, "int_da_t");
      spec = spec_of("tq2", &var);
      check_container("tq2", "int_q2_t", spec, vpiArrayTypespec,
                      vpiQueueArray, "int_q_t");
      spec = spec_of("taa2", &var);
      check_container("taa2", "int_aa2_t", spec, vpiArrayTypespec,
                      vpiAssocArray, "int_aa_t");

      /* A container typedef keeps its element typedef name intact. */
      spec = spec_of("tpsda", &var);
      check_container("tpsda", "ps_da_t", spec, vpiArrayTypespec,
                      vpiDynamicArray, 0);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("tpsda element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiStructTypespec);
      check_str("tpsda element name",
                elem ? vpi_get_str(vpiName, elem) : 0, "ps_t");
      check_int("tpsda element size", elem ? vpi_get(vpiSize, elem) : -1, 9);

      if (fails == 0) {
            vpi_printf("PASSED (%d checks)\n", checks);
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe3573";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
