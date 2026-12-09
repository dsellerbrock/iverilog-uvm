// IEEE 1800-2017/2023 14.3-14.4 and 16.5.1 positive controls: an input
// with the implicit #1step skew, and an input with an explicit unqualified
// #1step overriding a #2 block default, are qualified operands of a
// concurrent assertion. Both assertions must pass on every clock edge.
module main;
  logic clk = 0;
  logic a = 1;
  logic b = 1;
  int passes = 0;
  int fails = 0;
  always #5 clk = ~clk;
  clocking cb_implicit @(posedge clk);
    input a;          // implicit #1step
  endclocking
  clocking cb_override @(posedge clk);
    default input #2;
    input #1step b;   // explicit #1step overrides the #2 default
  endclocking
  assert property (@(posedge clk) cb_implicit.a) passes++; else fails++;
  assert property (@(posedge clk) cb_override.b) passes++; else fails++;
  initial begin
    #200;
    $display("passes=%0d fails=%0d", passes, fails);
    if (passes == 40 && fails == 0)
      $display("PASSED");
    else
      $display("FAILED passes=%0d fails=%0d", passes, fails);
    $finish;
  end
endmodule
