module nested;
  bit gclk = 0, a = 0, b = 0;
  always #5 gclk = ~gclk;
  global clocking g @(posedge gclk); endclocking
  a1: assert property (@(posedge gclk) $future_gclk(a || $rising_gclk(b)));
endmodule
module matchitem;
  bit gclk = 0, a = 0, b = 0, c = 0;
  always #5 gclk = ~gclk;
  global clocking g @(posedge gclk); endclocking
  sequence s; bit v; (a, v = a) ##1 (b == v)[->1]; endsequence
  a2: assert property (@(posedge gclk) s |=> $future_gclk(c));
endmodule
