// IEEE 1800-2017/2023 16.13.3, 16.16: a checker actual clock must match the
// clock of the segment it supplies. Complex clock expressions must resolve to
// the same concrete signals, not only the same text.
module issue4551_multiclock_mismatch;
  bit clk1 = 0, clk2 = 0, a = 1, b = 1, c = 1;
  always #5 clk1 = ~clk1;
  always #7 clk2 = ~clk2;
  checker chk(event clk1, event clk2, sequence s, input logic a);
    p: assert property (@clk1 a |-> @clk2 s);
  endchecker
  chk u(posedge clk1, posedge clk2, @(posedge clk1) b ##1 c, a);
endmodule

module issue4551_complex_clock_scope;
  bit sel = 1, clk1 = 0, clk2 = 0;
  bit other_sel = 0, other_clk1 = 0, other_clk2 = 0;
  bit a = 1, b = 1, c = 1;
  always #5 clk1 = ~clk1;
  always #7 clk2 = ~clk2;
  always #11 other_clk1 = ~other_clk1;
  always #13 other_clk2 = ~other_clk2;
  checker chk(input logic sel, input logic clk1, input logic clk2,
              sequence s, input logic a);
    p: assert property (@(sel ? clk1 : clk2) a |-> s);
  endchecker
  chk u(other_sel, other_clk1, other_clk2, @(sel ? clk1 : clk2) b ##1 c, a);
endmodule
