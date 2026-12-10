/*
 * #4428: the Icarus uvm_hdl_* backdoor must reject unpacked array objects.
 * An exact array handle, or an array reached as the prefix of a failed
 * element lookup, is not one scalar or packed object and must not report
 * success (IEEE 1800-2017 7.4.5/7.4.6).
 *
 * Build the production backdoor functions straight from the umbrella
 * translation unit in HDL-only mode, so this module does not need the
 * Accellera UVM DPI glue or an installed uvm-core.
 */
#define UVM_DPI_HDL_ONLY
#include "../../uvm_dpi/uvm_dpi_iverilog.cc"

static int failures;

static void check(int ok, const char *what)
{
      if (!ok) {
	    vpi_printf("FAILED: %s\n", what);
	    failures += 1;
      }
}

static int read_word(const char *path, unsigned *value)
{
      s_vpi_vecval vec;
      vec.aval = vec.bval = 0;
      if (!uvm_hdl_read(const_cast<char*>(path), &vec))
	    return 0;
      *value = (unsigned) vec.aval & 0xff;
      return 1;
}

static int deposit_word(const char *path, unsigned value)
{
      s_vpi_vecval vec;
      vec.aval = (PLI_INT32) value;
      vec.bval = 0;
      return uvm_hdl_deposit(const_cast<char*>(path), &vec);
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void) user_data;
      unsigned value = 0;

      /* Prove the production module is loaded and reading a word works. */
      check(read_word("tb.mem[2]", &value) && value == 0x67,
	    "tb.mem[2] reads 8'h67");

      /* The pre-fix defects: both of these returned 1. */
      check(uvm_hdl_check_path(const_cast<char*>("tb.mem[0]")) == 0,
	    "tb.mem[0] check_path is rejected");
      check(uvm_hdl_check_path(const_cast<char*>("tb.mem")) == 0,
	    "tb.mem check_path is rejected");

      check(uvm_hdl_signal_size(const_cast<char*>("tb.mem")) == 0,
	    "tb.mem signal_size is rejected");
      check(uvm_hdl_signal_size(const_cast<char*>("tb.mem[2]")) == 8,
	    "tb.mem[2] signal_size is 8");

      /* Rejected reads and deposits report failure and change nothing. */
      check(!read_word("tb.mem[0]", &value), "tb.mem[0] read is rejected");
      check(!deposit_word("tb.mem", 0x5a), "tb.mem deposit is rejected");
      check(!deposit_word("tb.mem[0]", 0x5a), "tb.mem[0] deposit is rejected");
      check(read_word("tb.mem[2]", &value) && value == 0x67,
	    "tb.mem[2] unchanged after rejected deposits");
      check(read_word("tb.mem[5]", &value) && value == 0x33,
	    "tb.mem[5] unchanged after rejected deposits");

      /* Valid word and packed bit/part operations keep working. */
      check(deposit_word("tb.mem[2]", 0x5a), "tb.mem[2] deposit succeeds");
      check(read_word("tb.mem[2]", &value) && value == 0x5a,
	    "tb.mem[2] reads the deposit");
      check(read_word("tb.word[3:0]", &value) && value == 0x5,
	    "tb.word[3:0] reads 4'h5");
      check(read_word("tb.word[5]", &value) && value == 1,
	    "tb.word[5] reads 1'b1");
      check(deposit_word("tb.word[7:4]", 0x3), "tb.word[7:4] deposit succeeds");
      check(read_word("tb.word", &value) && value == 0x35,
	    "tb.word reads the part deposit");

      /* Force and release take the exact lookup; arrays are rejected and
	 valid objects still work. */
      {
	    s_vpi_vecval vec;
	    vec.aval = 0x77;
	    vec.bval = 0;
	    check(!uvm_hdl_force(const_cast<char*>("tb.mem"), &vec),
		  "tb.mem force is rejected");
	    check(!uvm_hdl_release(const_cast<char*>("tb.mem")),
		  "tb.mem release is rejected");
	    check(uvm_hdl_force(const_cast<char*>("tb.word"), &vec),
		  "tb.word force succeeds");
	    check(read_word("tb.word", &value) && value == 0x77,
		  "tb.word reads the forced value");
	    check(uvm_hdl_release(const_cast<char*>("tb.word")),
		  "tb.word release succeeds");
      }

      vpi_printf(failures ? "FAILED\n" : "PASSED\n");
      if (failures)
	    vpip_set_return_value(1);
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$probe_uvm_hdl";
      tf.calltf = probe;
      vpi_register_systf(&tf);
}

extern "C" {
      void (*vlog_startup_routines[])(void) = {setup, 0};
}
