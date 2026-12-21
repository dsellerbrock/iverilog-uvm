// IEEE 1800-2017/2023 16.13.3, 16.14.6, 16.16: checker actual clocks must not
// leak out of a parenthesized actual, default clocking must not be overridden,
// and clock expressions, edges, iff conditions and scopes must match. Temporal
// checker actuals are still limited to supported assertion/sequence contexts.
module issue4540_parenthesized_unclocked;
  bit clk = 0, a = 1, b = 1, ok = 1;
  always #5 clk = ~clk;
  checker c(sequence s, input logic ok);
    assert property (s |-> ok);
  endchecker
  c u(@(posedge clk) a ##1 b, ok);
endmodule

module issue4540_parenthesized_cover;
  bit clk = 0, a = 1, b = 1;
  always #5 clk = ~clk;
  checker c(sequence s, input logic p);
    cover property (p ##1 s);
  endchecker
  c u(@(posedge clk) a ##1 b, 1'b1);
endmodule

module issue4540_default_clocking;
  bit clk1 = 0, clk2 = 0, a = 1, b = 1, ok = 1;
  always #7 clk1 = ~clk1;
  always #5 clk2 = ~clk2;
  checker c(sequence s, input logic ok, input logic clk1);
    default clocking cb @(posedge clk1); endclocking
    assert property (s |-> ok);
  endchecker
  c u(@(posedge clk2) a ##1 b, ok, clk1);
endmodule

module issue4540_anyedge_mismatch;
  bit clk = 0, a = 1, b = 1, ok = 1;
  always #5 clk = ~clk;
  checker c(sequence s, input logic ok);
    assert property (@(clk) s |-> ok);
  endchecker
  c u(@(posedge clk) a ##1 b, ok);
endmodule

module issue4540_clock_expr_mismatch;
  bit clk = 0, a = 1, b = 1, ok = 1;
  always #5 clk = ~clk;
  checker c(event clk, sequence s, input logic ok);
    assert property (@(clk iff (a & b)) s |-> ok);
  endchecker
  c u(posedge clk, @(posedge clk iff (a | b)) a ##1 b, ok);
endmodule

module issue4540_iff_expr_mismatch;
  bit clk = 0, en = 0, a = 1, b = 1, ok = 1;
  always #5 clk = ~clk;
  checker c(event clk, sequence s, input logic en, input logic ok);
    assert property (@(clk iff (en == 1'b1)) s |-> ok);
  endchecker
  c u(posedge clk, @(posedge clk iff (en == 1'b0)) a ##1 b, en, ok);
endmodule

module issue4540_iff_missing;
  bit clk = 0, en = 0, a = 1, b = 1, ok = 1;
  always #5 clk = ~clk;
  checker c(event clk, sequence s, input logic en, input logic ok);
    assert property (@(clk iff en) s |-> ok);
  endchecker
  c u(posedge clk, @(posedge clk) a ##1 b, en, ok);
endmodule

module sub4540;
  bit clk = 0, a = 1, b = 1;
  always #5 clk = ~clk;
  sequence s_sub; @(posedge clk) a ##1 b; endsequence
endmodule

module issue4540_cross_scope;
  bit clk = 0, ok = 1;
  always #7 clk = ~clk;
  sub4540 u_sub();
  checker c(event clk, sequence s, input logic ok);
    assert property (@clk s |-> ok);
  endchecker
  c u(posedge clk, u_sub.s_sub, ok);
endmodule

module issue4540_temporal_value_use;
  bit clk = 0, a = 1, b = 1;
  always #5 clk = ~clk;
  sequence named_ab; @(posedge clk) a ##1 b; endsequence
  event tick;
  checker c(event tick, sequence s);
    p: assert property (@tick !s);
  endchecker
  c u(tick, named_ab);
endmodule
