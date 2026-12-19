// IEEE 1800-2017/2023 16.9.1 and 16.9.9: throughout binds more tightly
// than within, and both operators accept nested sequence expressions.
// The grouped spelling must behave the same as the precedence spelling.
module top;
  bit clk = 0;
  bit a = 1, b = 1, c = 1, d = 1, e = 1;
  always #5 clk = ~clk;

  int fail1 = 0, fail2 = 0;
  assert property (@(posedge clk) a throughout b ##1 c within d ##1 e)
    else fail1++;
  assert property (@(posedge clk) (a throughout (b ##1 c)) within (d ##1 e))
    else fail2++;

  initial begin
    #16;
    if (fail1 == 0 && fail2 == 0)
      $display("PASS");
    else
      $display("FAIL %0d %0d", fail1, fail2);
    $finish;
  end
endmodule
