`timescale 1ns/1ns
// IEEE 1800-2017/2023 17.2, 17.3, 16.8.1: an inline sequence actual is
// allowed as the whole property of a static checker assertion when bound
// positionally. The caller clock and sequence belong to this instance.
checker q06(sequence s);
  check_q06: assert property (s)
    else $display("q06 fail at %0t", $time);
endchecker

module issue4311_checker_inline_sequence_positional;
  bit clk = 0, a = 1, b = 1;
  always #5 clk = ~clk;

  q06 u(@(posedge clk) a ##1 b);

  initial begin
    #24 b = 0;
    #2 $display("q06 done");
    $finish(0);
  end
endmodule
