#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failed;
static int cb_a_count, cb_sa_count, cb_m_count;
static vpiHandle h_a, h_sa, h_m;

static vpiHandle need_handle(const char *name)
{
      vpiHandle handle = vpi_handle_by_name((PLI_BYTE8 *)name, 0);
      if (!handle) {
            vpi_printf("FAIL missing handle %s\n", name);
            failed = 1;
      }
      return handle;
}

static int get_int(vpiHandle handle)
{
      s_vpi_value value;
      memset(&value, 0, sizeof value);
      value.format = vpiIntVal;
      vpi_get_value(handle, &value);
      return value.value.integer;
}

static void expect_int(const char *name, int expected)
{
      vpiHandle handle = need_handle(name);
      if (!handle)
            return;
      int actual = get_int(handle);
      if (actual != expected) {
            vpi_printf("FAIL %s: got %d expected %d\n",
                       name, actual, expected);
            failed = 1;
      }
}

static PLI_INT32 value_changed(p_cb_data data)
{
      if (data->obj == h_a)
            cb_a_count += 1;
      else if (data->obj == h_sa)
            cb_sa_count += 1;
      else if (data->obj == h_m)
            cb_m_count += 1;
      return 0;
}

static void register_change(vpiHandle handle)
{
      s_cb_data data;
      if (!handle)
            return;
      memset(&data, 0, sizeof data);
      data.reason = cbValueChange;
      data.cb_rtn = value_changed;
      data.obj = handle;
      vpi_register_cb(&data);
}

static PLI_INT32 class_fixed_array_cases(PLI_BYTE8 *unused)
{
      vpiHandle bit;
      s_vpi_error_info err;
      (void)unused;

      expect_int("top.c.a[010]", 10);
      expect_int("top.c.a[08]", 8);
      expect_int("top.c.a[4]", -5);
      if (vpi_handle_by_name((PLI_BYTE8 *)"top.c.a[0x1]", 0) != 0) {
            vpi_printf("FAIL top.c.a[0x1] resolved as hex\n");
            failed = 1;
      }
      bit = need_handle("top.s.b[0]");
      if (bit)
            vpi_printf("BIT type=%d\n", (int)vpi_get(vpiType, bit));
      memset(&err, 0, sizeof err);
      if (vpi_chk_error(&err)) {
            vpi_printf("FAIL packed struct bit-select set VPI error\n");
            failed = 1;
      }

      if (vpi_handle_by_name((PLI_BYTE8 *)"top.c.arr.x", 0) != 0) {
            vpi_printf("FAIL top.c.arr.x resolved as arr[0].x\n");
            failed = 1;
      }
      expect_int("top.c.arr[0].x", 5);
      expect_int("top.c.arr[1].x", 6);

      vpiHandle m = need_handle("top.c.m");
      if (m && vpi_get(vpiSize, m) != 6) {
            vpi_printf("FAIL top.c.m size\n");
            failed = 1;
      }
      expect_int("top.c.m[1][2]", 42);
      expect_int("top.c.m[0][1]", 11);
      if (m) {
            vpiHandle sub = vpi_handle_by_index(m, 1);
            if (!sub || vpi_get(vpiSize, sub) != 3) {
                  vpi_printf("FAIL top.c.m subarray\n");
                  failed = 1;
            } else {
                  vpiHandle word = vpi_handle_by_index(sub, 2);
                  if (!word || get_int(word) != 42) {
                        vpi_printf("FAIL top.c.m subarray word\n");
                        failed = 1;
                  }
            }
            vpiHandle iter = vpi_iterate(vpiMemoryWord, m);
            int count = 0;
            vpiHandle word;
            while (iter && (word = vpi_scan(iter))) {
                  (void)word;
                  count += 1;
            }
            if (count != 6) {
                  vpi_printf("FAIL top.c.m iteration count %d\n", count);
                  failed = 1;
            }
      }

      vpiHandle q0 = need_handle("top.c.q[0]");
      if (q0) {
            s_vpi_value value;
            memset(&value, 0, sizeof value);
            value.format = vpiStringVal;
            vpi_get_value(q0, &value);
            vpi_printf("Q0=%s\n",
                       value.format == vpiStringVal && value.value.str
                             ? value.value.str : "(none)");
            if (value.format != vpiStringVal || !value.value.str
                || strcmp(value.value.str, "'{7, 8}") != 0) {
                  vpi_printf("FAIL top.c.q[0] value\n");
                  failed = 1;
            }
      }

      vpiHandle word = need_handle("top.c.a[4]");
      if (word) {
            int sign = vpi_get(vpiSigned, word);
            vpi_printf("SIGNED=%d\n", sign);
            if (sign != 1) {
                  vpi_printf("FAIL top.c.a[4] is not signed\n");
                  failed = 1;
            }
      }

      h_a = need_handle("top.c.a[4]");
      h_sa = need_handle("top.c.sa[5]");
      h_m = need_handle("top.c.m[1][2]");
      register_change(h_a);
      register_change(h_sa);
      register_change(h_m);
      return 0;
}

static PLI_INT32 class_fixed_array_check(PLI_BYTE8 *unused)
{
      (void)unused;
      vpi_printf("CALLBACKS=%d %d %d\n",
                 cb_a_count, cb_sa_count, cb_m_count);
      if (cb_a_count != 2 || cb_sa_count != 2 || cb_m_count != 2) {
            vpi_printf("FAIL callbacks\n");
            failed = 1;
      }
      if (failed)
            vpi_printf("FAILED\n");
      else
            vpi_printf("PASSED\n");
      return 0;
}

static void register_vpi(void)
{
      s_vpi_systf_data data;
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = (PLI_BYTE8 *)"$vpi_class_fixed_array_cases";
      data.calltf = class_fixed_array_cases;
      vpi_register_systf(&data);
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = (PLI_BYTE8 *)"$vpi_class_fixed_array_check";
      data.calltf = class_fixed_array_check;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_vpi, 0 };
