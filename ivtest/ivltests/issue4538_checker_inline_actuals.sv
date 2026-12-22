`timescale 1ns/1ns
// IEEE 1800-2017/2023 17.2, 17.3, 16.8.1, 16.9.6, 16.12.9, 16.13.3:
// checker actuals keep named '$', inline sequence actuals on property and
// untyped formals, legal within sequences, and their own leading clock.
checker c_max(max);
endchecker
checker c_within(sequence s);
  assert property (s);
endchecker
checker c_prop(property p);
  assert property (p);
endchecker
checker c_untyped(p);
  assert property (p);
endchecker
checker c_mc(sequence s);
  assert property (s);
endchecker
module issue4538_checker_inline_actuals;
  bit clk = 0, c1 = 0, c2 = 0, a = 1, b = 1, c = 1;
  always #5 clk = ~clk;
  always #7 c1 = ~c1;
  always #11 c2 = ~c2;
  c_max u_max(.max($));
  c_within u_within(.s(@(posedge clk) a within (b ##1 c)));
  c_prop u_prop(.p(@(posedge clk) a ##1 b));
  c_untyped u_untyped(@(posedge clk) a ##1 b);
  c_mc u_mc((@(posedge c1) a ##1 @(posedge c2) b));
  initial begin
    #40;
    $display("issue4538 done");
    $finish(0);
  end
endmodule
