/*
 * #3716 part 2 / #4429: the production uvm_hdl_* backdoor must read and
 * deposit a complete multidimensional unpacked element, keep X/Z, support
 * a packed bit and part on the resolved word, and reject incomplete or
 * out-of-range coordinates without falling back to a flat word.
 *
 * Build the production functions straight from the umbrella translation
 * unit in HDL-only mode; no Accellera UVM DPI glue or uvm-core is needed.
 */
#define UVM_DPI_HDL_ONLY
#include "../../uvm_dpi/uvm_dpi_iverilog.cc"

static int fails;

static void check(int ok, const char *what)
{
      if (!ok) {
	    vpi_printf("FAILED: %s\n", what);
	    fails += 1;
      }
}

static int read_value(const char *path, unsigned *aval, unsigned *bval)
{
      s_vpi_vecval v;
      memset(&v, 0, sizeof v);
      if (!uvm_hdl_read(const_cast<char*>(path), &v))
	    return 0;
      *aval = (unsigned) v.aval;
      *bval = (unsigned) v.bval;
      return 1;
}

static int deposit_value(const char *path, unsigned aval, unsigned bval)
{
      s_vpi_vecval v;
      v.aval = (PLI_INT32) aval;
      v.bval = (PLI_INT32) bval;
      return uvm_hdl_deposit(const_cast<char*>(path), &v);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void) user_data;
      unsigned aval = 0, bval = 0;

      check(uvm_hdl_check_path(const_cast<char*>("tb.matrix[3][2]")) == 1,
	    "tb.matrix[3][2] resolves");
      check(read_value("tb.matrix[3][2]", &aval, &bval) && aval == 0x67
	    && bval == 0,
	    "tb.matrix[3][2] reads 8'h67");
      check(uvm_hdl_signal_size(const_cast<char*>("tb.matrix[3][2]")) == 8,
	    "tb.matrix[3][2] size is 8");

      /* The X/Z element keeps its bval across reads and later deposits. */
      check(read_value("tb.matrix[3][1]", &aval, &bval) && aval == 0
	    && bval == 0xff,
	    "tb.matrix[3][1] keeps four-state Z");

      /* A packed bit and part on the resolved word. */
      check(uvm_hdl_check_path(const_cast<char*>("tb.matrix[3][2][6]")) == 1,
	    "tb.matrix[3][2][6] resolves");
      check(read_value("tb.matrix[3][2][6]", &aval, &bval) && (aval & 1) == 1
	    && bval == 0,
	    "tb.matrix[3][2][6] reads 1");
      check(uvm_hdl_signal_size(const_cast<char*>("tb.matrix[3][2][6]")) == 1,
	    "tb.matrix[3][2][6] size is 1");
      check(read_value("tb.matrix[3][2][7:4]", &aval, &bval)
	    && (aval & 0xf) == 6,
	    "tb.matrix[3][2][7:4] reads 4'h6");
      check(uvm_hdl_signal_size(const_cast<char*>("tb.matrix[3][2][7:4]")) == 4,
	    "tb.matrix[3][2][7:4] size is 4");

      /* Whole-word deposit and sibling isolation. */
      check(deposit_value("tb.matrix[2][2]", 0x5a, 0),
	    "tb.matrix[2][2] deposit succeeds");
      check(read_value("tb.matrix[2][2]", &aval, &bval) && aval == 0x5a,
	    "tb.matrix[2][2] reads the deposit");
      check(read_value("tb.matrix[2][1]", &aval, &bval) && aval == 0x11,
	    "tb.matrix[2][1] unchanged after sibling deposit");

      /* Part deposit on a fully resolved word, still isolated. */
      check(deposit_value("tb.matrix[3][2][7:4]", 0x9, 0),
	    "tb.matrix[3][2][7:4] deposit succeeds");
      check(read_value("tb.matrix[3][2]", &aval, &bval) && aval == 0x97,
	    "tb.matrix[3][2] reads the part deposit");
      check(read_value("tb.matrix[2][2]", &aval, &bval) && aval == 0x5a,
	    "tb.matrix[2][2] unchanged after part deposit");
      check(read_value("tb.matrix[3][1]", &aval, &bval) && aval == 0
	    && bval == 0xff,
	    "tb.matrix[3][1] still Z after deposits");

      /* Incomplete and invalid coordinates fail and change nothing. */
      check(uvm_hdl_check_path(const_cast<char*>("tb.matrix[2]")) == 0,
	    "tb.matrix[2] prefix is rejected");
      check(uvm_hdl_check_path(const_cast<char*>("tb.matrix[2][9]")) == 0,
	    "tb.matrix[2][9] is rejected");
      check(!read_value("tb.matrix[2]", &aval, &bval),
	    "tb.matrix[2] read is rejected");
      check(!deposit_value("tb.matrix[2][9]", 0x77, 0),
	    "tb.matrix[2][9] deposit is rejected");
      check(read_value("tb.matrix[2][1]", &aval, &bval) && aval == 0x11,
	    "tb.matrix[2][1] unchanged after rejected deposit");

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
      tf.tfname = "$probe3716";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

extern "C" {
      void (*vlog_startup_routines[])(void) = {setup, 0};
}
