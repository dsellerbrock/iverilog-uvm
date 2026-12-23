/* Issue #4017: ordinary net arrays expose typedef names, indexed subarray
   typespecs, and element typespecs on their words (IEEE 1800-2017
   37.17/37.23; 1800-2023 37.17/37.25). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

#ifndef vpiElemTypespec
#define vpiElemTypespec 704
#endif

static unsigned failures;
static unsigned checks;

static void fail(const char *what, const char *detail)
{
      vpi_printf("FAIL: %s (%s)\n", what, detail ? detail : "");
      failures += 1;
}

static void expect(int condition, const char *what)
{
      checks += 1;
      if (!condition)
            fail(what, "check failed");
}

static int int_value(vpiHandle h)
{
      s_vpi_value value;
      value.format = vpiIntVal;
      if (!h) return -1;
      vpi_get_value(h, &value);
      return value.value.integer;
}

static vpiHandle typespec_of(const char *path)
{
      vpiHandle obj = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      checks += 1;
      if (!obj) {
            fail(path, "object not found");
            return 0;
      }
      vpiHandle spec = vpi_handle(vpiTypespec, obj);
      checks += 1;
      if (!spec) fail(path, "typespec is null");
      return spec;
}

static void check_array(const char *path, vpiHandle spec, const char *name,
                        int left, int right, int size, int ndims)
{
      char label[128];
      snprintf(label, sizeof label, "%s array typespec", path);
      if (!spec) return;
      expect(vpi_get(vpiType, spec) == vpiArrayTypespec, label);
      expect(vpi_get(vpiArrayType, spec) == vpiStaticArray, label);
      const char *got_name = vpi_get_str(vpiName, spec);
      if (!name)
            expect(got_name == 0, label);
      else
            expect(got_name && strcmp(got_name, name) == 0, label);
      expect(vpi_get(vpiLeftRange, spec) == left, label);
      expect(vpi_get(vpiRightRange, spec) == right, label);
      expect(vpi_get(vpiSize, spec) == size, label);
      expect(int_value(vpi_handle(vpiLeftRange, spec)) == left, label);
      expect(int_value(vpi_handle(vpiRightRange, spec)) == right, label);
      vpiHandle it = vpi_iterate(vpiRange, spec);
      vpiHandle range;
      int count = 0;
      while (it && (range = vpi_scan(it))) count += 1;
      expect(count == ndims, label);
}

static void check_leaf(const char *path, vpiHandle leaf, int type,
                       const char *name, int left, int right, int size,
                       int scalar, int vector)
{
      char label[128];
      snprintf(label, sizeof label, "%s leaf typespec", path);
      if (!leaf) return;
      expect(vpi_get(vpiType, leaf) == type, label);
      const char *got_name = vpi_get_str(vpiName, leaf);
      if (!name)
            expect(got_name == 0, label);
      else
            expect(got_name && strcmp(got_name, name) == 0, label);
      expect(vpi_get(vpiLeftRange, leaf) == left, label);
      expect(vpi_get(vpiRightRange, leaf) == right, label);
      expect(vpi_get(vpiSize, leaf) == size, label);
      expect(vpi_get(vpiScalar, leaf) == scalar, label);
      expect(vpi_get(vpiVector, leaf) == vector, label);
}

static void check_hex(const char *path, const char *want)
{
      char label[128];
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
      s_vpi_value value;
      value.format = vpiHexStrVal;
      snprintf(label, sizeof label, "%s value", path);
      if (!h) {
            fail(label, "object not found");
            return;
      }
      vpi_get_value(h, &value);
      expect(value.value.str && strcmp(value.value.str, want) == 0, label);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;

      vpiHandle bits = typespec_of("issue4017_net_array_typespec.bits");
      check_array("bits", bits, 0, 1, -2, 4, 1);
      if (bits) {
            vpiHandle elem = vpi_handle(vpiElemTypespec, bits);
            check_leaf("bits", elem, vpiLogicTypespec, 0, 7, 0, 8,
                       0, 1);
      }
      vpiHandle bits_word =
            typespec_of("issue4017_net_array_typespec.bits[1]");
      check_leaf("bits[1]", bits_word, vpiLogicTypespec, 0, 7, 0, 8,
                 0, 1);

      vpiHandle words = typespec_of("issue4017_net_array_typespec.words");
      check_array("words", words, 0, 3, 0, 4, 1);
      if (words) {
            vpiHandle elem = vpi_handle(vpiElemTypespec, words);
            check_leaf("words", elem, vpiLogicTypespec, "word_t",
                       7, 0, 8, 0, 1);
      }
      vpiHandle words_word =
            typespec_of("issue4017_net_array_typespec.words[3]");
      check_leaf("words[3]", words_word, vpiLogicTypespec, "word_t",
                 7, 0, 8, 0, 1);

      vpiHandle tbl = typespec_of("issue4017_net_array_typespec.tbl");
      check_array("tbl", tbl, "table_t", 3, 0, 4, 2);
      if (tbl) {
            vpiHandle d1 = vpi_handle(vpiElemTypespec, tbl);
            check_array("tbl d1", d1, 0, 1, 2, 2, 1);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, d1);
            check_leaf("tbl", leaf, vpiLogicTypespec, "word_t",
                       7, 0, 8, 0, 1);
      }
      vpiHandle tbl_sub = typespec_of("issue4017_net_array_typespec.tbl[3]");
      expect(tbl_sub && vpi_get(vpiType, tbl_sub) == vpiArrayTypespec,
             "tbl[3] indexed typespec is an array");
      check_array("tbl[3]", tbl_sub, 0, 1, 2, 2, 1);
      if (tbl_sub) {
            vpiHandle leaf = vpi_handle(vpiElemTypespec, tbl_sub);
            check_leaf("tbl[3]", leaf, vpiLogicTypespec, "word_t",
                       7, 0, 8, 0, 1);
      }
      vpiHandle tbl_word =
            typespec_of("issue4017_net_array_typespec.tbl[3][1]");
      check_leaf("tbl[3][1]", tbl_word, vpiLogicTypespec, "word_t",
                 7, 0, 8, 0, 1);

      vpiHandle alias =
            typespec_of("issue4017_net_array_typespec.tbl_alias");
      check_array("tbl_alias", alias, "table_alias_t", 3, 0, 4, 2);
      if (alias) {
            vpiHandle d1 = vpi_handle(vpiElemTypespec, alias);
            check_array("tbl_alias d1", d1, 0, 1, 2, 2, 1);
            vpiHandle leaf = vpi_handle(vpiElemTypespec, d1);
            check_leaf("tbl_alias", leaf, vpiLogicTypespec, "word_t",
                       7, 0, 8, 0, 1);
      }
      vpiHandle alias_sub =
            typespec_of("issue4017_net_array_typespec.tbl_alias[2]");
      check_array("tbl_alias[2]", alias_sub, 0, 1, 2, 2, 1);

      vpiHandle port = typespec_of("issue4017_net_array_typespec.u.port");
      check_array("u.port", port, 0, 2, -1, 4, 1);
      if (port) {
            vpiHandle elem = vpi_handle(vpiElemTypespec, port);
            check_leaf("u.port", elem, vpiLogicTypespec, 0, 7, 0, 8,
                       0, 1);
      }
      vpiHandle port_word =
            typespec_of("issue4017_net_array_typespec.u.port[2]");
      check_leaf("u.port[2]", port_word, vpiLogicTypespec, 0, 7, 0, 8,
                 0, 1);

      check_hex("issue4017_net_array_typespec.bits[1]", "11");
      check_hex("issue4017_net_array_typespec.words[3]", "44");
      check_hex("issue4017_net_array_typespec.tbl[3][1]", "55");
      check_hex("issue4017_net_array_typespec.tbl_alias[2][1]", "77");
      check_hex("issue4017_net_array_typespec.u.port[2]", "88");

      if (!failures) {
            vpi_printf("PASSED (%u checks)\n", checks);
            vpi_printf("PASSED\n");
      }
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf = {0};
      tf.type = vpiSysTask;
      tf.tfname = "$probe4017";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { setup, 0 };
