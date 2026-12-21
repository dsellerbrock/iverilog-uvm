// Issue #2876: a named multiclocked sequence used on both sides of an
// implication must supply its full clock flow to the property (IEEE
// 1800-2017/2023 16.13.3/16.13.4).
module issue2876_named_multiclock_implication;
  logic clk = 0, clk1 = 0, clk2 = 0;
  logic a = 0, b = 0, c = 0, d = 0;
  int failures = 0;
  always #5 clk = ~clk;
  always #7 clk1 = ~clk1;
  always #11 clk2 = ~clk2;

  sequence s1; a ##1 b; endsequence
  sequence s2; c ##1 d; endsequence
  sequence mult_s;
    @(posedge clk) a ##1 @(posedge clk1) s1 ##1 @(posedge clk2) s2;
  endsequence
  property mult_p; mult_s |=> mult_s; endproperty

  ap: assert property (mult_p) else failures++;

  initial begin
    #200;
    if (failures != 0) $fatal(1, "unexpected assertion failures: %0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
