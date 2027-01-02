// IEEE 1800-2017/2023 16.8.1(a), 16.13.5: the ending clock of a bound
// sequence formal used with .triggered must match the consuming clock.
module issue3992_sequence_formal_triggered_clock_error;
  logic clk = 0, a = 0, b = 0;
  always #5 clk = ~clk;
  sequence w(sequence q);
    q.triggered;
  endsequence
  p_bad: assert property (@(posedge clk) w(@(negedge clk) a ##1 b));
endmodule
