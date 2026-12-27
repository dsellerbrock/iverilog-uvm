module issue4653_assert_control_wide;
  bit clk, rst, p;
  int pass = 0, fail = 0;
  assert property (@(posedge clk) disable iff (rst) s_eventually p) pass++;
  else fail++;
  logic [1:0] x = 2'b10;
  logic [7:0] w = 8'h80;
  int pass1 = 0, fail1 = 0, pass2 = 0, fail2 = 0;
  assert property (@(posedge clk) s_eventually not (x)) pass1++;
  else fail1++;
  assert property (@(posedge clk) eventually [0:0] not (w)) pass2++;
  else fail2++;
  initial begin
    #5 clk = 1;
    #1 clk = 0;
    #1 rst = 1;
    #1 rst = 0;
    p = 1;
    #2 clk = 1;
    #1 $finish(0);
  end
  final begin
    if (pass == 1 && fail == 0 && pass1 == 0 && fail1 > 0
        && pass2 == 0 && fail2 > 0)
      $display("PASSED");
    else
      $display("FAIL");
  end
endmodule
