/*
 * #4429: resolve complete multidimensional unpacked element paths. The
 * first unpacked index selects the first declared axis, not a flat word,
 * and each dimension checks its own numeric-low bounds. Remaining
 * brackets are packed selections on the resolved word.
 */
#include <sv_vpi_user.h>
#include <vpi_user.h>
#include <string.h>

static int fails;

static vpiHandle lookup(const char *path)
{
      return vpi_handle_by_name((char*)path, 0);
}

static void check_null(const char *path, const char *what)
{
      vpiHandle h = lookup(path);
      if (h) {
	    vpi_printf("FAILED: %s resolved (%s)\n", what, path);
	    fails += 1;
	    vpi_release_handle(h);
      }
}

static void check_value(const char *path, const char *want, int want_size,
			const char *what)
{
      vpiHandle h = lookup(path);
      if (!h) {
	    vpi_printf("FAILED: %s missing (%s)\n", what, path);
	    fails += 1;
	    return;
      }
      int size = (int) vpi_get(vpiSize, h);
      s_vpi_value v;
      v.format = vpiHexStrVal;
      vpi_get_value(h, &v);
      const char *got = v.value.str ? v.value.str : "?";
      if (size != want_size || strcmp(got, want) != 0) {
	    vpi_printf("FAILED: %s size=%d value=%s, want size=%d value=%s\n",
		       what, size, got, want_size, want);
	    fails += 1;
      }
}

static void check_handle(const char *path, int want_type, const char *what)
{
      vpiHandle h = lookup(path);
      if (!h) {
	    vpi_printf("FAILED: %s missing (%s)\n", what, path);
	    fails += 1;
	    return;
      }
      int type = (int) vpi_get(vpiType, h);
      if (type != want_type) {
	    vpi_printf("FAILED: %s type=%d want %d\n", what, type,
		       want_type);
	    fails += 1;
      }
}

static void check_deposit(const char *path, unsigned value)
{
      vpiHandle h = lookup(path);
      if (!h) {
	    vpi_printf("FAILED: deposit target missing (%s)\n", path);
	    fails += 1;
	    return;
      }
      s_vpi_vecval vec;
      s_vpi_value v;
      s_vpi_time t;
      vec.aval = (PLI_INT32) value;
      vec.bval = 0;
      v.format = vpiVectorVal;
      v.value.vector = &vec;
      memset(&t, 0, sizeof t);
      t.type = vpiSimTime;
      /* A word deposit can return a null handle even when it stores the
	 value, so the caller checks the stored value instead. */
      (void) vpi_put_value(h, &v, &t, vpiNoDelay);
}

static void check_four_words(const char *what, const char *prefix,
			     const char *const values[4])
{
      static const char *const indices[4] = {
	    "[2][1]", "[2][2]", "[3][1]", "[3][2]"
      };
      for (int i = 0; i < 4; i += 1) {
	    char path[128];
	    snprintf(path, sizeof path, "%s%s", prefix, indices[i]);
	    check_value(path, values[i], 8, what);
      }
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void) user_data;

      static const char *const words[4] = {"11", "22", "33", "44"};
      static const char *const nets[4] = {"b1", "b2", "b3", "b4"};
      static const char *const cube_values[12] = {
	    "1", "2", "3", "4", "5", "6", "7", "8", "9", "a", "b", "c"
      };
      static const char *const cube_paths[12] = {
	    "top.cube[2][0][1]", "top.cube[2][0][2]",
	    "top.cube[2][1][1]", "top.cube[2][1][2]",
	    "top.cube[2][2][1]", "top.cube[2][2][2]",
	    "top.cube[1][0][1]", "top.cube[1][0][2]",
	    "top.cube[1][1][1]", "top.cube[1][1][2]",
	    "top.cube[1][2][1]", "top.cube[1][2][2]"
      };

      check_four_words("matrix words", "top.matrix", words);
      check_four_words("net array words", "top.nmat", nets);
      for (int i = 0; i < 12; i += 1)
	    check_value(cube_paths[i], cube_values[i], 4, "mixed 3-D words");

      /* matrix[2][3] is outside the second axis and must not alias
	 matrix[3][1]. An incomplete tuple must not expose a flat word. */
      check_null("top.matrix[2][3]", "out-of-range second index");
      check_null("top.matrix[3][3]", "out-of-range second index 3");
      /* A partial tuple selects a subarray of the remaining dimensions. */
      {
	    vpiHandle sub = lookup("top.matrix[2]");
	    if (!sub || vpi_get(vpiType, sub) != vpiArrayVar
		|| vpi_get(vpiSize, sub) != 2) {
		  vpi_printf("FAILED: partial tuple did not resolve to subarray\n");
		  fails += 1;
	    }
      }
      check_null("top.matrix[9][1]", "oversized first index");
      check_null("top.matrix[3][1][9]", "out-of-range packed bit");

      /* A direct whole-word deposit changes only its own element. */
      check_deposit("top.matrix[3][1]", 0x5a);
      check_value("top.matrix[3][1]", "5a", 8, "deposited word");
      check_value("top.matrix[3][2]", "44", 8, "sibling after deposit");
      check_value("top.matrix[2][1]", "11", 8, "first word after deposit");

      /* A word with multiple packed dimensions keeps the packed lookup
	 after the unpacked tuple is complete. */
      check_value("top.pm[3][2]", "0788", 16, "packed word");
      check_value("top.pm[3][2][1]", "07", 8, "first packed dimension");
      check_value("top.pm[3][2][0]", "88", 8, "second packed dimension");
      check_value("top.pm[3][2][1][7]", "0", 1, "trailing packed bit 7");
      check_value("top.pm[3][2][0][7]", "1", 1, "trailing packed bit 0/7");

      /* One-dimensional and interconnect lookups keep their behavior. */
      check_value("top.one[2]", "6", 4, "one-dimensional word");
      check_handle("top.m.io", 534, "interconnect root");
      check_handle("top.m.io[2]", 534, "interconnect view");
      check_handle("top.m.io[2][3]", 533, "interconnect leaf");

      vpi_printf(fails ? "FAILED\n" : "PASSED\n");
      if (fails)
	    vpip_set_return_value(1);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$probe4429";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {setup, 0};
