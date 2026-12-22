module gclk_postponed_matched_fail;
  bit clk;
  global clocking gclk @(posedge clk); endclocking
  sequence s;
    @(posedge clk) 1'b1;
  endsequence
  initial $display("%b", $past_gclk(1'b0 || s.matched));
endmodule
