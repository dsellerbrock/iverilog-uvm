// IEEE 1800-2017/2023 17.2, 17.3: a sequence-typed checker input cannot
// take a property-only actual such as weak(a).
checker issue4311_property_actual_checker(sequence s);
  check: assert property (s);
endchecker

module issue4311_checker_inline_sequence_property_actual;
  bit a = 1, b = 1;
  issue4311_property_actual_checker positional(weak(a));
  issue4311_property_actual_checker named(.s(weak(b)));
endmodule
