`timescale 1ns/1ns
// IEEE 1800-2017/2023 16.8.1, 16.13.3, 16.16: checker sequence actuals can be
// used more than once, in grouped operands, with non-overlapping implication,
// after a delayed prefix, and Boolean actuals can bind to sequence formals.
checker uses_chk(event clk, sequence s, input logic ok, input logic d,
                 output int failures = 0);
  a_imp: assert property (@clk s |-> ok) else failures += 1;
  a_nimp: assert property (@clk s |=> ok) else failures += 1;
  a_and: assert property (@clk (s and d) |-> ok) else failures += 1;
  c_self: cover property (@clk s ##1 s);
  c_imp_self: cover property (@clk s |-> s);
endchecker
checker delayed_chk(event clk, sequence s, input logic p, input logic c,
                    output int hits = 0);
  d_hit: cover property (@clk p ##1 s ##2 c) hits += 1;
endchecker
checker bool_chk(event clk, sequence s, input logic ok,
                 output int failures = 0);
  b_imp: assert property (@clk s |-> ok) else failures += 1;
endchecker
module issue4540_checker_sequence_uses;
  bit clk = 0, a = 1, b = 1, d = 1, ok = 1;
  always #5 clk = ~clk;
  sequence named_ab; @(posedge clk) a ##1 b; endsequence
  int failures, hits, bool_failures;
  uses_chk u(posedge clk, named_ab, ok, d, failures);
  delayed_chk v(posedge clk, named_ab, 1'b1, 1'b1, hits);
  bool_chk w(posedge clk, 1'b1, ok, bool_failures);
  initial begin
    #100;
    if (failures !== 0)
      $fatal(1, "sequence actual failures=%0d", failures);
    if (hits === 0)
      $fatal(1, "delayed prefix did not match");
    if (bool_failures !== 0)
      $fatal(1, "boolean actual failures=%0d", bool_failures);
    $display("PASSED");
    $finish(0);
  end
endmodule
