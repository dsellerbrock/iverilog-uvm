#include <stdio.h>
#include <string.h>
#include "sv_vpi_user.h"

/* Use the standard codes even when building against baseline headers. */
#ifndef vpiInterconnectNet
#define vpiInterconnectNet 533
#endif
#ifndef vpiInterconnectArray
#define vpiInterconnectArray 534
#endif

static int failed;
static int checks;

static void expect(int ok, const char *name, const char *property)
{
      checks += 1;
      if (!ok) {
            vpi_printf("Failed: %s (%s)\n", name, property);
            failed = 1;
      }
}

static vpiHandle by_name(const char *name)
{
      vpiHandle obj = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      expect(obj != 0, name, "object exists");
      return obj;
}

static int integer_value(vpiHandle obj)
{
      s_vpi_value value = {.format = vpiIntVal};
      if (!obj) return -1;
      vpi_get_value(obj, &value);
      return value.value.integer;
}

static void check_null_typespec(const char *name)
{
      vpiHandle obj = by_name(name);
      if (!obj) return;
      expect(vpi_get(vpiType, obj) == vpiInterconnectArray, name,
             "interconnect array");
      expect(vpi_handle(vpiTypespec, obj) == 0, name, "null typespec");
}

static void check_leaf_kind(const char *name, int value)
{
      vpiHandle obj = by_name(name);
      if (!obj) return;
      expect(vpi_get(vpiType, obj) == vpiInterconnectNet, name,
             "interconnect net");
      expect(vpi_get(vpiNetType, obj) == vpiInterconnect, name, "net kind");
      expect(integer_value(obj) == value, name, "driven value");
}

static void check_logic_leaf(const char *name, int value)
{
      check_leaf_kind(name, value);
      vpiHandle obj = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      vpiHandle spec = obj ? vpi_handle(vpiTypespec, obj) : 0;
      expect(spec != 0, name, "has typespec");
      if (!spec) return;
      expect(vpi_get(vpiType, spec) == vpiLogicTypespec, name,
             "logic typespec kind");
      expect(vpi_get(vpiSize, spec) == 1, name, "logic typespec size");
}

static void check_enum_leaf(const char *name, int value)
{
      check_leaf_kind(name, value);
      vpiHandle obj = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      vpiHandle spec = obj ? vpi_handle(vpiTypespec, obj) : 0;
      expect(spec != 0, name, "has typespec");
      if (!spec) return;
      expect(vpi_get(vpiType, spec) == vpiEnumTypespec, name,
             "enum typespec kind");
      const char *type_name = vpi_get_str(vpiName, spec);
      expect(type_name && strcmp(type_name, "state_t") == 0, name,
             "enum type name");

      vpiHandle iter = vpi_iterate(vpiEnumConst, spec);
      vpiHandle item;
      int count = 0;
      int idle = -1;
      int active = -1;
      while (iter && (item = vpi_scan(iter))) {
            const char *literal = vpi_get_str(vpiName, item);
            if (literal && strcmp(literal, "IDLE") == 0)
                  idle = integer_value(item);
            if (literal && strcmp(literal, "ACTIVE") == 0)
                  active = integer_value(item);
            count += 1;
      }
      expect(count == 2, name, "enum literal count");
      expect(idle == 0, name, "enum IDLE value");
      expect(active == 1, name, "enum ACTIVE value");
}

static void check_index_resolution(const char *root_name,
                                   const char *leaf_name, int index)
{
      vpiHandle root = by_name(root_name);
      vpiHandle leaf = by_name(leaf_name);
      if (!root || !leaf) return;
      expect(vpi_handle_by_index(root, index) == leaf, leaf_name,
             "by-index identity");
      expect(vpi_handle_by_multi_index(root, 1, &index) == leaf, leaf_name,
             "multi-index identity");
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;

      /* Packed and unpacked roots, plus intermediate packed array levels in
         the mixed-rank declaration, keep a null typespec. */
      check_null_typespec("top.bus");
      check_null_typespec("top.struct_bus");
      check_null_typespec("top.mixed_rank");
      check_null_typespec("top.mixed_rank[-2]");
      check_null_typespec("top.mixed_rank[-2][5]");
      check_null_typespec("top.mixed_rank[-2][5][4]");
      check_null_typespec("top.ialias.alias_bus");

      /* Directly selected leaves get the distinct connected endpoint types. */
      check_logic_leaf("top.bus[0]", 0);
      check_enum_leaf("top.bus[1]", 1);
      check_index_resolution("top.bus", "top.bus[0]", 0);
      check_index_resolution("top.bus", "top.bus[1]", 1);

      /* The whole-array port alias maps the same connected positions by
         canonical bit offset despite the reversed declaration bounds. */
      check_enum_leaf("top.ialias.alias_bus[0]", 1);
      check_logic_leaf("top.ialias.alias_bus[1]", 0);
      check_index_resolution("top.ialias.alias_bus",
                             "top.ialias.alias_bus[0]", 0);
      check_index_resolution("top.ialias.alias_bus",
                             "top.ialias.alias_bus[1]", 1);

      /* A whole-array concrete packed-struct port maps each concrete member
         subtype to the corresponding declared leaf position. */
      check_enum_leaf("top.struct_bus[0]", 1);
      check_logic_leaf("top.struct_bus[1]", 0);
      check_index_resolution("top.struct_bus", "top.struct_bus[0]", 0);
      check_index_resolution("top.struct_bus", "top.struct_bus[1]", 1);

      if (!failed) {
            vpi_printf("PASSED (%d checks)\n", checks);
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {.type = vpiSysTask, .tfname = "$probe4019",
                            .calltf = probe};
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {setup, 0};
