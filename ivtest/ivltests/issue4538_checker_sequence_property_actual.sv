// IEEE 1800-2017/2023 16.12.9, 17.2: a followed-by property operator cannot
// supply a sequence-typed checker input.
checker issue4538_property_actual_checker(sequence s);
  assert property (s);
endchecker
module issue4538_checker_sequence_property_actual;
  bit clk = 1, a = 1, b = 1;
  issue4538_property_actual_checker followed_ov(.s(@(posedge clk) a #-# b));
  issue4538_property_actual_checker followed_nov(.s(@(posedge clk) a #=# b));
endmodule
