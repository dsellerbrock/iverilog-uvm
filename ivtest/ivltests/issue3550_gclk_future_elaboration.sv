module outside_prop;
  bit gclk = 0, a = 0;
  always #5 gclk = ~gclk;
  global clocking g @(posedge gclk); endclocking
  initial $display("%b", $future_gclk(a));
endmodule
module action_blk;
  bit gclk = 0, a = 0;
  always #5 gclk = ~gclk;
  global clocking g @(posedge gclk); endclocking
  a1: assert property (@(posedge gclk) a) $display("%b", $future_gclk(a));
endmodule
module no_gclk;
  bit clk = 0, a = 0;
  always #5 clk = ~clk;
  a1: assert property (@(posedge clk) $future_gclk(a));
endmodule
