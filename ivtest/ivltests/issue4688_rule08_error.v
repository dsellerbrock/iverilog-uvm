module t; bit clk; logic a = 1; logic o; clocking cb @(posedge clk); output o; endclocking
  assign o = a; initial #1 $display("ok %b", o); endmodule
