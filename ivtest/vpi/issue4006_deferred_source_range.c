#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static vpiHandle found[16];
static int printed;

static int compare_handles(const void *a, const void *b)
{
      const vpiHandle lhs = *(const vpiHandle *) a;
      const vpiHandle rhs = *(const vpiHandle *) b;
      int lc = (int) vpi_get(vpiLineNo, lhs);
      int rc = (int) vpi_get(vpiLineNo, rhs);
      if (lc != rc) return lc - rc;
      int ls = (int) vpi_get(vpiStartLine, lhs);
      int rs = (int) vpi_get(vpiStartLine, rhs);
      if (ls != rs) return ls - rs;
      int lcol = (int) vpi_get(vpiColumn, lhs);
      int rcol = (int) vpi_get(vpiColumn, rhs);
      if (lcol != rcol) return lcol - rcol;
      return (int) vpi_get(vpiType, lhs) - (int) vpi_get(vpiType, rhs);
}

static PLI_INT32 start_calltf(p_cb_data data)
{
      (void) data;
      if (printed) return 0;
      printed = 1;
      vpiHandle iter = vpi_iterate(vpiAssertion, 0);
      vpiHandle item;
      int count = 0;

      while (iter != 0 && (item = vpi_scan(iter)) != 0) {
            if (count < 16) found[count++] = item;
      }

      qsort(found, count, sizeof found[0], compare_handles);
      printf("count=%d\n", count);

      for (int idx = 0; idx < count; idx += 1) {
            const char *file = vpi_get_str(vpiFile, found[idx]);
            char filebuf[1024];
            strncpy(filebuf, file ? file : "(null)", sizeof filebuf - 1);
            filebuf[sizeof filebuf - 1] = 0;
            printf("type=%d line=%d start=%d:%d end=%d:%d file=%s\n",
                   (int) vpi_get(vpiType, found[idx]),
                   (int) vpi_get(vpiLineNo, found[idx]),
                   (int) vpi_get(vpiStartLine, found[idx]),
                   (int) vpi_get(vpiColumn, found[idx]),
                   (int) vpi_get(vpiEndLine, found[idx]),
                   (int) vpi_get(vpiEndColumn, found[idx]),
                   filebuf);
      }
      return 0;
}

static void register_check(void)
{
      s_cb_data cb;
      memset(&cb, 0, sizeof cb);
      cb.reason = cbStartOfSimulation;
      cb.cb_rtn = start_calltf;
      vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { register_check, 0 };
