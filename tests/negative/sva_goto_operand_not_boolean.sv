// NEG-DIAG: is supported only with a boolean operand
// NEG-DIAG-COUNT: 1
// IEEE 1800-2023 16.9.2: `put[->1]' is a goto-repetition sequence, and
// #2672 lowers that legal repetition operand as a sequence. A nested
// concatenation is still not a boolean, so `always' must refuse it
// instead of silently checking its bare boolean operands.
module sva_goto_operand_not_boolean;
  bit clk = 0, put = 0;
  always #5 clk = ~clk;
  bad: assert property (@(posedge clk) always (put ##1 put));
endmodule
