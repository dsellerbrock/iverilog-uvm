module issue1591_failexpr;
  reg clk = 0;
  reg a = 1;
  reg b = 1;

  always #5 clk = ~clk;

  initial begin
    $setup_issue1591_failexpr;
    #22 a = 0;
    #5  b = 0;
    #13 $check_issue1591_failexpr;
    $finish(0);
  end

  always @(posedge clk)
    immediate_signal: assert (a) else ;
  always @(posedge clk)
    immediate_and: assert (a && b) else ;
endmodule
