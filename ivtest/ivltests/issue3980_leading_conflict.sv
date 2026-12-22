module issue3980_leading_conflict;
  logic clk0 = 0, clk1 = 0, a = 0, b = 0, c = 0;
  always #5 clk0 = ~clk0;
  always #7 clk1 = ~clk1;
  property p(sequence q); q ##1 c; endproperty
  ap: assert property (@(posedge clk0) p(@(posedge clk1) a ##1 b));
endmodule
