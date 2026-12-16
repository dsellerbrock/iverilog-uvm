// IEEE 1800-2017/2023 16.5.1: a clocking-block input used in a property
// declared inside that clocking block must be sampled with #1step.
module tb;
  logic clk = 0, a = 0;
  always #5 clk = !clk;
  clocking cb @(posedge clk);
    input #2 a;
    property p; a; endproperty
  endclocking
  ap: assert property (cb.p);
  initial begin #20 $finish; end
endmodule
