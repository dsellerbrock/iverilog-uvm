// IEEE 1800-2017/2023 17.2, 17.3, 16.8.1 and 16.9.2: a sequence-typed
// checker formal may not be the operand of goto [->] or nonconsecutive [=]
// repetition, regardless of the corresponding actual argument (here a
// Boolean), because a sequence_expr may not be written in that position.
checker issue4310_goto(sequence s, event tick);
  assert property (@tick s[->1]);
endchecker
checker issue4310_nonconsec(sequence s, event tick);
  assert property (@tick s[=1]);
endchecker
module issue4310_top;
  bit a;
  event tick;
  issue4310_goto u_goto(a, tick);
  issue4310_nonconsec u_nonconsec(a, tick);
endmodule
