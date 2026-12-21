/* Issue #3179: split and broadcast actuals of instance-array ports through
   VPI vpiHighConn. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

static int errors;
static int checks;
static const char*top = "issue3179_instance_array_highconn";

static void fail(const char*path, const char*what)
{
      vpi_printf("FAIL: %s: %s\n", path, what);
      errors += 1;
}

static vpiHandle need(const char*path)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8*)path, 0);
      checks += 1;
      if (!h)
	    fail(path, "not found");
      return h;
}

static vpiHandle highconn(const char*inst, const char*port)
{
      char path[256];
      snprintf(path, sizeof path, "%s.%s", inst, port);
      vpiHandle m = need(inst);
      if (!m)
	    return 0;
      vpiHandle it = vpi_iterate(vpiPort, m), p;
      while (it && (p = vpi_scan(it))) {
	    const char*name = vpi_get_str(vpiName, p);
	    if (!name || strcmp(name, port))
		  continue;
	    checks += 1;
	    vpiHandle hi = vpi_handle(vpiHighConn, p);
	    if (!hi)
		  fail(path, "vpiHighConn is NULL");
	    return hi;
      }
      fail(path, "port not found");
      return 0;
}

static void check_bit_slice(const char*inst, int index, vpiHandle actual)
{
      char path[256];
      snprintf(path, sizeof path, "%s.a", inst);
      vpiHandle hi = highconn(inst, "a");
      if (!hi)
	    return;
      checks += 1;
      if (vpi_get(vpiType, hi) != vpiBitSelect) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "type=%d, want vpiBitSelect",
		     (int)vpi_get(vpiType, hi));
	    fail(path, buf);
      }
      checks += 1;
      if (vpi_get(vpiIndex, hi) != index) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "index=%d, want %d",
		     (int)vpi_get(vpiIndex, hi), index);
	    fail(path, buf);
      }
      checks += 1;
      if (vpi_handle(vpiParent, hi) != actual)
	    fail(path, "wrong vpiParent");
}

static void check_part_slice(const char*inst, int left, int right,
			     vpiHandle actual)
{
      char path[256];
      snprintf(path, sizeof path, "%s.a", inst);
      vpiHandle hi = highconn(inst, "a");
      if (!hi)
	    return;
      checks += 1;
      if (vpi_get(vpiType, hi) != vpiPartSelect) {
	    char buf[64];
	    snprintf(buf, sizeof buf, "type=%d, want vpiPartSelect",
		     (int)vpi_get(vpiType, hi));
	    fail(path, buf);
      }
      checks += 1;
      if (vpi_get(vpiLeftRange, hi) != left
	  || vpi_get(vpiRightRange, hi) != right) {
	    char buf[96];
	    snprintf(buf, sizeof buf, "range=%d:%d, want %d:%d",
		     (int)vpi_get(vpiLeftRange, hi),
		     (int)vpi_get(vpiRightRange, hi), left, right);
	    fail(path, buf);
      }
      checks += 1;
      if (vpi_handle(vpiParent, hi) != actual)
	    fail(path, "wrong vpiParent");
}

static PLI_INT32 check_all(PLI_BYTE8 *user_data)
{
      char g_path[256], h_path[256], b_path[256];
      (void)user_data;
      snprintf(g_path, sizeof g_path, "%s.g", top);
      snprintf(h_path, sizeof h_path, "%s.h", top);
      snprintf(b_path, sizeof b_path, "%s.b", top);
      vpiHandle g = need(g_path);
      vpiHandle h = need(h_path);
      vpiHandle b = need(b_path);
      if (g && h && b) {
	    char inst[256];
	    snprintf(inst, sizeof inst, "%s.ar[0]", top);
	    check_bit_slice(inst, 0, g);
	    snprintf(inst, sizeof inst, "%s.ar[1]", top);
	    check_bit_slice(inst, 1, g);
	    snprintf(inst, sizeof inst, "%s.a2[0]", top);
	    check_part_slice(inst, 1, 0, h);
	    snprintf(inst, sizeof inst, "%s.a2[1]", top);
	    check_part_slice(inst, 3, 2, h);
	    snprintf(inst, sizeof inst, "%s.br[0]", top);
	    vpiHandle hi = highconn(inst, "a");
	    checks += 1;
	    if (hi && hi != b)
		  fail("br[0].a", "broadcast actual is not the whole signal");
	    snprintf(inst, sizeof inst, "%s.br[1]", top);
	    hi = highconn(inst, "a");
	    checks += 1;
	    if (hi && hi != b)
		  fail("br[1].a", "broadcast actual is not the whole signal");
      }
      if (errors == 0)
	    vpi_printf("PASSED\n");
      else
	    vpi_printf("FAILED: %d errors\n", errors);
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$prop3179_check";
      d.calltf = check_all;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
