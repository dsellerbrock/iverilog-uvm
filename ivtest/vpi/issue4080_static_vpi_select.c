#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int failures;
static int calls;

static void failed(const char *what)
{
      vpi_printf("FAILED: %s\n", what);
      failures += 1;
}

static const char *name_of(vpiHandle h)
{
      const char *name;
      if (!h)
            return "<null>";
      name = vpi_get_str(vpiName, h);
      return name ? name : "<unnamed>";
}

static const char *full_of(vpiHandle h)
{
      const char *name;
      if (!h)
            return "<null>";
      name = vpi_get_str(vpiFullName, h);
      return name ? name : "<unnamed>";
}

static int int_value(vpiHandle h)
{
      s_vpi_value v;
      if (!h)
            return -1;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static vpiHandle find_port(vpiHandle scope, const char *name)
{
      vpiHandle it = vpi_iterate(vpiPort, scope);
      vpiHandle port;
      while (it && (port = vpi_scan(it))) {
            const char *pname = vpi_get_str(vpiName, port);
            if (pname && !strcmp(pname, name))
                  return port;
      }
      return 0;
}

static void check_concat(vpiHandle high, const char *what,
                         int expected_value)
{
      vpiHandle it;
      vpiHandle op0, op1;
      s_vpi_value v;
      char msg[128];

      if (!high) {
            snprintf(msg, sizeof msg, "%s high connection missing", what);
            failed(msg);
            return;
      }
      snprintf(msg, sizeof msg, "%s high type", what);
      if (vpi_get(vpiType, high) != vpiOperation)
            failed(msg);
      snprintf(msg, sizeof msg, "%s high op type", what);
      if (vpi_get(vpiOpType, high) != vpiConcatOp)
            failed(msg);

      v.format = vpiIntVal;
      vpi_get_value(high, &v);
      snprintf(msg, sizeof msg, "%s concat value", what);
      if (v.value.integer != expected_value)
            failed(msg);

      it = vpi_iterate(vpiOperand, high);
      op0 = it ? vpi_scan(it) : 0;
      op1 = it ? vpi_scan(it) : 0;
      if (!it || !op0 || !op1) {
            failed("concat operands missing");
            return;
      }
      if (vpi_scan(it)) {
            failed("concat has extra operand");
      }

      /* Raw operand 0: bit select, source index is top.idx. */
}

static void check_bit(vpiHandle sel, const char *what,
                      const char *parent_name, int expected_index,
                      int expected_value)
{
      vpiHandle parent = sel ? vpi_handle(vpiParent, sel) : 0;
      vpiHandle index = sel ? vpi_handle(vpiIndex, sel) : 0;
      char msg[128];

      if (!sel) {
            snprintf(msg, sizeof msg, "%s bit select missing", what);
            failed(msg);
            return;
      }
      snprintf(msg, sizeof msg, "%s bit select type", what);
      if (vpi_get(vpiType, sel) != vpiBitSelect)
            failed(msg);
      snprintf(msg, sizeof msg, "%s bit parent", what);
      if (!parent || strcmp(full_of(parent), parent_name))
            failed(msg);
      snprintf(msg, sizeof msg, "%s bit index name", what);
      if (!index || strcmp(name_of(index), "idx"))
            failed(msg);
      snprintf(msg, sizeof msg, "%s bit index value", what);
      if (!index || int_value(index) != expected_index)
            failed(msg);
      snprintf(msg, sizeof msg, "%s bit select value", what);
      if (int_value(sel) != expected_value)
            failed(msg);
}

static void check_indexed(vpiHandle sel, const char *what,
                          const char *parent_name, int expected_base,
                          int expected_width, int expected_direction,
                          int expected_value)
{
      vpiHandle parent = sel ? vpi_handle(vpiParent, sel) : 0;
      vpiHandle base = sel ? vpi_handle(vpiBaseExpr, sel) : 0;
      vpiHandle width = sel ? vpi_handle(vpiWidthExpr, sel) : 0;
      char msg[128];

      if (!sel) {
            snprintf(msg, sizeof msg, "%s indexed part select missing", what);
            failed(msg);
            return;
      }
      snprintf(msg, sizeof msg, "%s indexed type", what);
      if (vpi_get(vpiType, sel) != vpiIndexedPartSelect)
            failed(msg);
      snprintf(msg, sizeof msg, "%s indexed parent", what);
      if (!parent || strcmp(full_of(parent), parent_name))
            failed(msg);
      snprintf(msg, sizeof msg, "%s indexed base name", what);
      if (!base || strcmp(name_of(base), "base"))
            failed(msg);
      snprintf(msg, sizeof msg, "%s indexed base value", what);
      if (!base || int_value(base) != expected_base)
            failed(msg);
      snprintf(msg, sizeof msg, "%s indexed width", what);
      if (!width || vpi_get(vpiType, width) != vpiConstant
          || int_value(width) != expected_width)
            failed(msg);
      snprintf(msg, sizeof msg, "%s indexed direction", what);
      if (vpi_get(vpiIndexedPartSelectType, sel) != expected_direction)
            failed(msg);
      snprintf(msg, sizeof msg, "%s indexed value", what);
      if (int_value(sel) != expected_value)
            failed(msg);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      static const int d_concat[2] = {7, 0};
      static const int d_bit[2] = {1, 0};
      static const int d_part[2] = {3, 0};
      static const int e_concat[2] = {2, 5};
      static const int e_bit[2] = {0, 1};
      static const int e_part[2] = {2, 1};
      static const int idx_value[2] = {1, 6};
      static const int base_value[2] = {4, 2};

      vpiHandle scope = vpi_handle_by_name((PLI_BYTE8 *)"top.u", 0);
      vpiHandle d_port = scope ? find_port(scope, "d") : 0;
      vpiHandle e_port = scope ? find_port(scope, "e") : 0;
      int n = calls < 2 ? calls : 1;

      (void)user_data;
      if (calls >= 2) {
            failed("too many probe calls");
      } else {
            vpiHandle d_high = d_port ? vpi_handle(vpiHighConn, d_port) : 0;
            vpiHandle e_high = e_port ? vpi_handle(vpiHighConn, e_port) : 0;
            vpiHandle d_it = d_high ? vpi_iterate(vpiOperand, d_high) : 0;
            vpiHandle e_it = e_high ? vpi_iterate(vpiOperand, e_high) : 0;
            vpiHandle d_bit_sel = d_it ? vpi_scan(d_it) : 0;
            vpiHandle d_part_sel = d_it ? vpi_scan(d_it) : 0;
            vpiHandle e_bit_sel = e_it ? vpi_scan(e_it) : 0;
            vpiHandle e_part_sel = e_it ? vpi_scan(e_it) : 0;

            if (d_it)
                  vpi_free_object(d_it);
            if (e_it)
                  vpi_free_object(e_it);

            check_concat(d_high, "d", d_concat[n]);
            check_concat(e_high, "e", e_concat[n]);
            check_bit(d_bit_sel, "d", "top.raw", idx_value[n], d_bit[n]);
            check_bit(e_bit_sel, "e", "top.asc", idx_value[n], e_bit[n]);
            check_indexed(d_part_sel, "d", "top.raw", base_value[n], 2,
                          vpiPosIndexed, d_part[n]);
            check_indexed(e_part_sel, "e", "top.asc", base_value[n], 2,
                          vpiNegIndexed, e_part[n]);
            calls += 1;
      }

      if (calls == 2 && failures == 0)
            vpi_printf("STATIC VPI SELECT PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data data;
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = (PLI_BYTE8 *)"$select4080";
      data.calltf = probe;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = {reg, 0};
