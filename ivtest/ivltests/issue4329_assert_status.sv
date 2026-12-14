// IEEE 1800-2017/2023 40.5.2: on an assertion handle, vpiCovered reports
// whether the assertion was covered at least once, vpiCoveredMax reports the
// maximum coverage, and vpiAssertFailureCovered reports the failures.
module issue4329_assert_status;
  bit clk = 0;
  int bad = 0;

  always #5 clk = ~clk;

  p_pass: assert property (@(posedge clk) 1'b1);
  p_fail: assert property (@(posedge clk) bad);

  initial begin
    #6 $finish;
  end
endmodule
