#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static vpiHandle found[16];

static int compare_handles(const void *a, const void *b)
{
      const vpiHandle lhs = *(const vpiHandle *) a;
      const vpiHandle rhs = *(const vpiHandle *) b;
      int tc = (int) vpi_get(vpiType, lhs) - (int) vpi_get(vpiType, rhs);
      if (tc != 0) return tc;
      const char *ln = vpi_get_str(vpiName, lhs);
      const char *rn = vpi_get_str(vpiName, rhs);
      return strcmp(ln ? ln : "", rn ? rn : "");
}

static PLI_INT32 check_compiletf(PLI_BYTE8 *name)
{
      (void) name;
      return 0;
}

static PLI_INT32 check_calltf(PLI_BYTE8 *name)
{
      (void) name;
      vpiHandle iter = vpi_iterate(vpiAssertion, 0);
      vpiHandle item;
      int count = 0;

      while (iter != 0 && (item = vpi_scan(iter)) != 0) {
            if (count < 16) found[count++] = item;
      }

      qsort(found, count, sizeof found[0], compare_handles);

      for (int idx = 0; idx < count; idx += 1) {
            const char *file = vpi_get_str(vpiFile, found[idx]);
            char filebuf[1024];
            strncpy(filebuf, file ? file : "(null)", sizeof filebuf - 1);
            filebuf[sizeof filebuf - 1] = 0;
            printf("%s type=%d line=%d start=%d:%d end=%d:%d file=%s\n",
                   vpi_get_str(vpiName, found[idx]),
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
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_immediate_source_range";
      tf.calltf = check_calltf;
      tf.compiletf = check_compiletf;
      tf.sizetf = 0;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_check, 0 };
