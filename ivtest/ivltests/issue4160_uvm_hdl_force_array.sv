// Issue #4160: uvm_hdl_force on one word of a fixed unpacked array must hold
// the word until release (IEEE 1800-2017/2023 10.6.2: an element of an
// unpacked array is a singular variable). The production uvm_hdl_* backdoor
// is exercised through the VPI module that includes the umbrella source.
module tb;
  logic [7:0] data [0:1];
  int errors = 0;

  initial begin
    data[0] = 8'h00;
    data[1] = 8'h00;
    #1;

    $probe_force;                          // force tb.data[1] = 8'h55
    data[0] = 8'h12;
    data[1] = 8'h34;                       // blocking write must not win
    if (data[0] !== 8'h12 || data[1] !== 8'h55) begin
      $display("FAILED blocking=%h/%h", data[0], data[1]);
      errors = errors + 1;
    end

    data[1] <= 8'h56;                      // nor may a nonblocking write
    #1;
    if (data[0] !== 8'h12 || data[1] !== 8'h55) begin
      $display("FAILED nba=%h/%h", data[0], data[1]);
      errors = errors + 1;
    end

    $probe_release;                        // release tb.data[1]
    data[1] = 8'h78;
    if (data[0] !== 8'h12 || data[1] !== 8'h78) begin
      $display("FAILED release=%h/%h", data[0], data[1]);
      errors = errors + 1;
    end

    if (!errors)
      $display("PASSED");
  end
endmodule
