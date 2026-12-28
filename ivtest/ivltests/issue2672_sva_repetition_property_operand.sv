module issue2672_sva_repetition_property_operand;
  bit clk = 0, stop = 0, put = 0, go = 1;
  int fails = 0;
  always #5 clk = ~clk;

  assert property (@(posedge clk) if (go) put[->2]) else fails++;
  assert property (@(posedge clk) always put[->1]) else fails++;
  assert property (@(posedge clk) nexttime put[->1]) else fails++;
  assert property (@(posedge clk) reject_on(stop) put[->2]) else fails++;

  initial begin
    #42;
    if (fails != 0)
      $fatal(1, "repetition property operands failed %0d times", fails);
    $display("PASSED");
    $display("fails=%0d", fails);
    $finish;
  end
endmodule
