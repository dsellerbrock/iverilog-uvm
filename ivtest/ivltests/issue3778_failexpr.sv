module issue3778_failexpr;
  reg clk = 0;
  reg a = 1;
  reg b = 1;

  always #5 clk = ~clk;

  initial begin
    $setup_issue3778_failexpr;
    #22 a = 0;
    #5  b = 0;
    #13 $check_issue3778_failexpr;
    $finish(0);
  end

  ap_signal: assert property (@(posedge clk) a) else $display("FAIL_SIGNAL");
  ap_and: assert property (@(posedge clk) a && b) else $display("FAIL_AND");
endmodule
