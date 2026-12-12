/*
 * #4160: uvm_hdl_force and uvm_hdl_release on one word of a fixed unpacked
 * array must force and release that singular variable (IEEE 1800-2017/2023
 * 10.6.2). Build the production backdoor functions straight from the
 * umbrella translation unit in HDL-only mode.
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

static int force_word(const char *path, unsigned value)
{
      s_vpi_vecval vec;
      vec.aval = (PLI_INT32) value;
      vec.bval = 0;
      return uvm_hdl_force(const_cast<char*>(path), &vec);
}

static PLI_INT32 probe_force(PLI_BYTE8 *user_data)
{
      (void) user_data;
      unsigned value = 0;
      check(force_word("tb.data[1]", 0x55), "tb.data[1] force succeeds");
      check(read_word("tb.data[1]", &value) && value == 0x55,
	    "tb.data[1] reads the forced value");
      check(read_word("tb.data[0]", &value) && value == 0x00,
	    "tb.data[0] is untouched by the force");
      return 0;
}

static PLI_INT32 probe_release(PLI_BYTE8 *user_data)
{
      (void) user_data;
      check(uvm_hdl_release(const_cast<char*>("tb.data[1]")),
	    "tb.data[1] release succeeds");
      return 0;
}

static void setup(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$probe_force";
      tf.calltf = probe_force;
      vpi_register_systf(&tf);

      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$probe_release";
      tf.calltf = probe_release;
      vpi_register_systf(&tf);
}

extern "C" {
      void (*vlog_startup_routines[])(void) = {setup, 0};
}
