/* Issue #4249: expose readable and writable VPI bits of fixed variable-array
   words (IEEE 1800-2017/2023 37.17, 38.15, 38.19-38.21, 38.34). Checks named,
   indexed and multi-index identity, cached bit iteration, declared packed
   ranges, scalar/vector controls, deposits, and multidimensional parents. */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failures;
static int checks;

static void ck(const char *what, int got, int want)
{
      checks += 1;
      if (got != want) {
            vpi_printf("FAIL %s got=%d want=%d\n", what, got, want);
            failures += 1;
      }
}

static void ckname(const char *what, vpiHandle h, const char *want)
{
      const char *got = h ? vpi_get_str(vpiFullName, h) : 0;
      checks += 1;
      if (!got || strcmp(got, want) != 0) {
            vpi_printf("FAIL %s name=%s want=%s\n", what,
                       got ? got : "<null>", want);
            failures += 1;
      }
}

static int ival(vpiHandle h)
{
      s_vpi_value v;
      if (!h) return -9999;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static void ckidx(const char *what, vpiHandle h, const char *want)
{
      char buf[128] = "";
      vpiHandle it = h ? vpi_iterate(vpiIndex, h) : 0;
      vpiHandle x;
      while (it && (x = vpi_scan(it))) {
            char text[32];
            snprintf(text, sizeof text, "%d,", ival(x));
            strcat(buf, text);
      }
      checks += 1;
      if (strcmp(buf, want) != 0) {
            vpi_printf("FAIL %s idx=%s want=%s\n", what, buf, want);
            failures += 1;
      }
}

static void deposit(vpiHandle h, int value)
{
      s_vpi_value v;
      v.format = vpiIntVal;
      v.value.integer = value;
      vpi_put_value(h, &v, 0, vpiNoDelay);
}

static PLI_INT32 probe(PLI_BYTE8 *unused)
{
      vpiHandle va = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.va", 0);
      vpiHandle w = vpi_handle_by_index(va, 3);
      vpiHandle b = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.va[3][1]", 0);
      vpiHandle bi = vpi_handle_by_index(w, 1);
      PLI_INT32 mi[2] = {3, 1};
      vpiHandle bm = vpi_handle_by_multi_index(va, 2, mi);
      vpiHandle it, x;
      (void)unused;

      ckname("va word", w, "issue4249_array_word_bits.va[3]");
      ckname("va bit", b, "issue4249_array_word_bits.va[3][1]");
      ck("bit type", b ? vpi_get(vpiType, b) : -1, vpiRegBit);
      ck("vpiVarBit alias", vpiVarBit, vpiRegBit);
      ck("by_index identity", bi == b, 1);
      ck("multi identity", bm == b, 1);
      ck("bit size", b ? vpi_get(vpiSize, b) : -1, 1);
      ck("bit scalar", b ? vpi_get(vpiScalar, b) : -1, 1);
      ck("bit vector", b ? vpi_get(vpiVector, b) : -1, 0);
      ck("bit parent", b ? vpi_handle(vpiParent, b) == w : 0, 1);
      ck("bit index", b ? vpi_get(vpiIndex, b) : -99, 1);
      ckidx("va bit indices", b, "1,3,");
      ck("va bit value", ival(b), 1);
      deposit(b, 0);
      ck("va bit after clear1", ival(b), 0);
      {
            vpiHandle b0 = vpi_handle_by_index(w, 0);
            deposit(b0, 1);
            ck("va bit0 set", ival(b0), 1);
            ck("va bit1 preserved", ival(b), 0);
      }
      it = vpi_iterate(vpiBit, w);
      ck("va bit iterator", it != 0, 1);
      if (it) {
            x = vpi_scan(it);
            ckname("iter0", x, "issue4249_array_word_bits.va[3][1]");
            ck("iter0 identity", x == b, 1);
            x = vpi_scan(it);
            ckname("iter1", x, "issue4249_array_word_bits.va[3][0]");
            ck("iter end", vpi_scan(it) == 0, 1);
      }

      /* Ascending packed range. */
      w = vpi_handle_by_index(vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.asc", 0), 3);
      b = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.asc[3][0]", 0);
      ckname("asc bit0", b, "issue4249_array_word_bits.asc[3][0]");
      ck("asc bit0 value", ival(b), 1);
      ck("asc bit0 idx", b ? vpi_get(vpiIndex, b) : -99, 0);
      {
            vpiHandle b1 = vpi_handle_by_index(w, 1);
            ckname("asc bit1", b1, "issue4249_array_word_bits.asc[3][1]");
            ck("asc bit1 value", ival(b1), 0);
            ckidx("asc word index", w, "3,");
            it = vpi_iterate(vpiBit, w);
            ck("asc bit iterator", it != 0, 1);
            if (it) {
                  x = vpi_scan(it);
                  ckname("asc iter0", x, "issue4249_array_word_bits.asc[3][0]");
                  x = vpi_scan(it);
                  ckname("asc iter1", x, "issue4249_array_word_bits.asc[3][1]");
                  ck("asc iter end", vpi_scan(it) == 0, 1);
            }
      }

      /* Negative descending packed range. */
      w = vpi_handle_by_index(vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.neg", 0), 3);
      b = vpi_handle_by_index(w, -1);
      ckname("neg bit -1", b, "issue4249_array_word_bits.neg[3][-1]");
      ck("neg bit -1 value", ival(b), 1);
      {
            vpiHandle b2 = vpi_handle_by_index(w, -2);
            ckname("neg bit -2", b2, "issue4249_array_word_bits.neg[3][-2]");
            ck("neg bit -2 value", ival(b2), 0);
      }

      /* Explicit one-bit vector and scalar control. */
      w = vpi_handle_by_index(vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.one", 0), 3);
      b = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.one[3][0]", 0);
      ck("one word scalar", w ? vpi_get(vpiScalar, w) : -1, 0);
      ck("one word vector", w ? vpi_get(vpiVector, w) : -1, 1);
      ckname("one bit", b, "issue4249_array_word_bits.one[3][0]");
      ck("one bit value", ival(b), 1);
      ck("one bit parent", b ? vpi_handle(vpiParent, b) == w : 0, 1);
      w = vpi_handle_by_index(vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.sc", 0), 3);
      ck("sc word scalar", w ? vpi_get(vpiScalar, w) : -1, 1);
      ck("sc word vector", w ? vpi_get(vpiVector, w) : -1, 0);
      ck("sc no bit index", w ? vpi_handle_by_index(w, 0) == 0 : 0, 1);
      ck("sc no bit iterator", w ? vpi_iterate(vpiBit, w) == 0 : 0, 1);

      /* Two-state bit vector. */
      w = vpi_handle_by_index(vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.bv", 0), 3);
      b = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.bv[3][1]", 0);
      ckname("bv bit", b, "issue4249_array_word_bits.bv[3][1]");
      ck("bv bit value", ival(b), 1);
      deposit(b, 0);
      ck("bv bit cleared", ival(b), 0);
      {
            vpiHandle b0 = vpi_handle_by_index(w, 0);
            deposit(b0, 1);
            ck("bv bit0 set", ival(b0), 1);
            ck("bv bit1 preserved", ival(b), 0);
      }

      /* Multidimensional unpacked and packed declarations. */
      b = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.vm[1][5][1]", 0);
      ckname("vm bit", b, "issue4249_array_word_bits.vm[1][5][1]");
      ckidx("vm bit indices", b, "1,5,1,");
      ck("vm bit parent", b ? strcmp(vpi_get_str(vpiFullName,
            vpi_handle(vpiParent, b)), "issue4249_array_word_bits.vm[1][5]") == 0 : 0, 1);
      b = vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.mda[6][8][1][3]", 0);
      ckname("mda bit", b, "issue4249_array_word_bits.mda[6][8][1][3]");
      ckidx("mda bit indices", b, "3,1,8,6,");
      ck("mda bit parent", b ? strcmp(vpi_get_str(vpiFullName,
            vpi_handle(vpiParent, b)), "issue4249_array_word_bits.mda[6][8]") == 0 : 0, 1);
      ck("mda bit value", ival(b), 1);
      {
            PLI_INT32 mm[4] = {6, 8, 1, 3};
            ck("mda multi identity", vpi_handle_by_multi_index(
                  vpi_handle_by_name((PLI_BYTE8 *)"issue4249_array_word_bits.mda", 0),
                  4, mm) == b, 1);
      }

      if (!failures) {
            vpi_printf("PASSED (%d checks)\n", checks);
            vpi_printf("PASSED\n");
      } else {
            vpi_printf("FAILURES=%d\n", failures);
      }
      return 0;
}

static void start(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = (PLI_BYTE8 *)"$probe4249";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = {start, 0};
