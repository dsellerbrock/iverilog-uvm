module issue4654_eventually_lower_bound;
  bit clk, a = 1, b = 0;
  int fail = 0;
  assert property (@(posedge clk) s_eventually [2:$] (a |-> b)) else fail++;
  initial begin
    #1 clk = 1;
    #1 clk = 0;
    $assertoff;
    b = 1;
    repeat (4) begin #1 clk = 1; #1 clk = 0; end
    $display("fail=%0d", fail);
    if (fail == 0) $display("PASSED"); else $fatal(1, "FAIL");
    $finish(0);
  end
endmodule
