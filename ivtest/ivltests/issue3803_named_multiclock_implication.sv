module m;
  bit clk1 = 0, clk2 = 0;
  bit a = 1, b = 1, c = 1;
  sequence s1;
    a ##1 b;
  endsequence
  sequence s2;
    c ##1 a;
  endsequence
  sequence mult_s;
    @(posedge clk1) a ##1 @(posedge clk2) s2;
  endsequence
  property mult_p;
    mult_s |=> mult_s;
  endproperty
  int passes = 0;
  assert property (mult_p) passes++;
  initial begin
    #1 clk1 = 1; #1 clk1 = 0;
    #1 clk2 = 1; #1 clk2 = 0;
    #1 clk1 = 1; #1 clk1 = 0;
    #2 $display("passes=%0d", passes); $finish;
  end
endmodule
