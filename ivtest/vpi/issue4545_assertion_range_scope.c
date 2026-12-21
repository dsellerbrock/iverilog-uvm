#include <sv_vpi_user.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static vpiHandle found[16];

static int compare_names(const void *a, const void *b)
{
      const vpiHandle lhs = *(const vpiHandle *) a;
      const vpiHandle rhs = *(const vpiHandle *) b;
      char lname[64], rname[64];
      strncpy(lname, vpi_get_str(vpiName, lhs), sizeof lname - 1);
      lname[sizeof lname - 1] = 0;
      strncpy(rname, vpi_get_str(vpiName, rhs), sizeof rname - 1);
      rname[sizeof rname - 1] = 0;
      return strcmp(lname, rname);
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
            if (count < 16 && vpi_get_str(vpiName, item) != 0)
                  found[count++] = item;
      }

      qsort(found, count, sizeof found[0], compare_names);

      for (int idx = 0; idx < count; idx += 1) {
            printf("%s start=%d:%d end=%d:%d line=%d\n",
                   vpi_get_str(vpiName, found[idx]),
                   (int) vpi_get(vpiStartLine, found[idx]),
                   (int) vpi_get(vpiColumn, found[idx]),
                   (int) vpi_get(vpiEndLine, found[idx]),
                   (int) vpi_get(vpiEndColumn, found[idx]),
                   (int) vpi_get(vpiLineNo, found[idx]));
      }
      return 0;
}

static void register_check(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_issue4545";
      tf.calltf = check_calltf;
      tf.compiletf = check_compiletf;
      tf.sizetf = 0;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = { register_check, 0 };
