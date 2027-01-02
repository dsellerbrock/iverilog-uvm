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

static vpiHandle typespec_of(const char *name, vpiHandle *var)
{
      char path[128];
      snprintf(path, sizeof path, "issue4690_container_typespec.%s", name);
      *var = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      check("variable handle", *var != 0);
      vpiHandle spec = *var ? vpi_handle(vpiTypespec, *var) : 0;
      check("typespec handle", spec != 0);
      check_int("typespec code", spec ? vpi_get(vpiType, spec) : -1,
                vpiArrayTypespec);
      check_str("direct array typespec name",
                spec ? vpi_get_str(vpiName, spec) : 0, 0);
      return spec;
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      vpiHandle var, spec, elem, index, nested;
      (void)user_data;

      /* Dynamic arrays and queues with integral elements. */
      spec = typespec_of("da", &var);
      check_int("da declared kind", vpi_get(vpiArrayType, var),
                vpiDynamicArray);
      check_int("da typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiDynamicArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("da element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);

      spec = typespec_of("q", &var);
      check_int("q declared kind", vpi_get(vpiArrayType, var), vpiQueueArray);
      check_int("q typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiQueueArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("q element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);

      /* Associative arrays: string, wildcard, and integral keys. */
      spec = typespec_of("aa", &var);
      check_int("aa declared kind", vpi_get(vpiArrayType, var),
                vpiAssocArray);
      check_int("aa typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiAssocArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      index = spec ? vpi_handle(vpiIndexTypespec, spec) : 0;
      check_int("aa element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);
      check_int("aa index type", index ? vpi_get(vpiType, index) : -1,
                vpiStringTypespec);

      spec = typespec_of("aaw", &var);
      check_int("aaw typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiAssocArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("aaw element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);
      check("aaw wildcard has no index typespec",
            spec && vpi_handle(vpiIndexTypespec, spec) == 0);

      spec = typespec_of("aai", &var);
      check_int("aai typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiAssocArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      index = spec ? vpi_handle(vpiIndexTypespec, spec) : 0;
      check_int("aai element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiIntTypespec);
      check_int("aai index type", index ? vpi_get(vpiType, index) : -1,
                vpiIntTypespec);

      /* Packed-struct element typespecs keep the element typedef name. */
      spec = typespec_of("pda", &var);
      check_int("pda typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiDynamicArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("pda element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiStructTypespec);
      check_str("pda element name",
                elem ? vpi_get_str(vpiName, elem) : 0, "ps_t");
      check_int("pda element size", elem ? vpi_get(vpiSize, elem) : -1, 9);

      spec = typespec_of("pqa", &var);
      check_int("pqa typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiQueueArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("pqa element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiStructTypespec);
      check_str("pqa element name",
                elem ? vpi_get_str(vpiName, elem) : 0, "ps_t");

      spec = typespec_of("paa", &var);
      check_int("paa typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiAssocArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      index = spec ? vpi_handle(vpiIndexTypespec, spec) : 0;
      check_int("paa element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiStructTypespec);
      check_str("paa element name",
                elem ? vpi_get_str(vpiName, elem) : 0, "ps_t");
      check_int("paa index type", index ? vpi_get(vpiType, index) : -1,
                vpiStringTypespec);

      /* Enum element typespecs keep the element typedef name. */
      spec = typespec_of("eda", &var);
      check_int("eda typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiDynamicArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("eda element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiEnumTypespec);
      check_str("eda element name",
                elem ? vpi_get_str(vpiName, elem) : 0, "e_t");

      spec = typespec_of("eq", &var);
      check_int("eq typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiQueueArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("eq element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiEnumTypespec);
      check_str("eq element name",
                elem ? vpi_get_str(vpiName, elem) : 0, "e_t");

      /* String and real element typespecs. */
      spec = typespec_of("sda", &var);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("sda element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiStringTypespec);
      spec = typespec_of("sq", &var);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("sq element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiStringTypespec);
      spec = typespec_of("rda", &var);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("rda element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiRealTypespec);
      spec = typespec_of("rq", &var);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("rq element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiRealTypespec);

      /* A queue of queues exposes the nested array typespec chain. */
      spec = typespec_of("qq", &var);
      check_int("qq typespec kind", spec ? vpi_get(vpiArrayType, spec) : -1,
                vpiQueueArray);
      elem = spec ? vpi_handle(vpiElemTypespec, spec) : 0;
      check_int("qq element type", elem ? vpi_get(vpiType, elem) : -1,
                vpiArrayTypespec);
      check_int("qq element array kind",
                elem ? vpi_get(vpiArrayType, elem) : -1, vpiQueueArray);
      nested = elem ? vpi_handle(vpiElemTypespec, elem) : 0;
      check_int("qq nested element type",
                nested ? vpi_get(vpiType, nested) : -1, vpiIntTypespec);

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
      d.tfname = "$probe4690";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
