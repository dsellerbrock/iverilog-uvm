module issue3549;
  bit gclk = 0, a = 0;
  int cnt = 0;
  always #5 gclk = ~gclk;
  always @(negedge gclk) cnt++;
  global clocking g @(posedge gclk); endclocking
  initial #12 a = 1;

  p1: assert property (@(posedge gclk) ($steady_gclk(a)) == (cnt != 0))
    $display("steady PASS %0t", $time); else $display("steady FAIL %0t", $time);
  p2: assert property (@(posedge gclk) ($changing_gclk(a)) == (cnt == 0))
    $display("changing PASS %0t", $time); else $display("changing FAIL %0t", $time);

  initial #60 $finish;
endmodule
