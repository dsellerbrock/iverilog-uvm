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
  bit clk_s = 0, q = 0;
  int pass_s = 0, fail_s = 0, weak_ok = 0;
  always @(posedge clk_s) q = 1;
  assert property (@(posedge clk_s) s_eventually q) pass_s++;
  else fail_s++;
  a_weak: assert property (@(posedge clk) eventually [1:3] 1'b0) weak_ok++;
  initial begin
    $assertvacuousoff(0, issue4653_assert_control_wide.a_weak);
    #1 clk_s = 1;
    #4 clk = 1;
    #1 clk = 0;
    #1 rst = 1;
    #1 rst = 0;
    p = 1;
    #2 clk = 1;
    #1 $finish(0);
  end
  final begin
    if (pass == 1 && fail == 0 && pass1 == 0 && fail1 > 0
        && pass2 == 0 && fail2 > 0 && pass_s == 0 && fail_s == 1
        && weak_ok == 1)
      $display("PASSED");
    else
      $display("FAIL pass=%0d/%0d pass1=%0d/%0d pass2=%0d/%0d pass_s=%0d/%0d weak=%0d",
               pass, fail, pass1, fail1, pass2, fail2, pass_s, fail_s,
               weak_ok);
  end
endmodule
