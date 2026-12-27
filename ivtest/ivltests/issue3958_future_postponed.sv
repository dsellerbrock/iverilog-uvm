// IEEE 1800-2017/2023 4.4.2.9, 16.5.1, 16.9.4, 16.14.1: an event-triggered
// operand of $future_gclk needs a Postponed sample, so verdict dispatch moves
// to the next VVP precision step while ordinary future samples keep their
// global-tick dispatch.  A completed endpoint also survives a later Kill.
module issue3958_future_postponed;
  timeunit 1ns;
  timeprecision 1ns;
  bit gclk = 0, aclk = 0, cond = 0;
  event e;
  global clocking g @(posedge gclk); endclocking

  always #5 gclk = ~gclk;
  initial begin
    #5  aclk = 1; #1 aclk = 0;
    #19 aclk = 1; #1 aclk = 0;
  end
  initial begin
    #6 cond = 1;
  end

  // The ordinary assertion's Reactive action triggers e only at global tick 15.
  q: assert property (@(posedge gclk) cond) begin
    cond = 0;
    -> e;
    $display("trigger %0t", $time);
  end else ;

  // Source ticks 5 and 25 have next global ticks 15 and 35.
  p: assert property (@(posedge aclk) $future_gclk(e.triggered))
    $display("postponed PASS %0t", $time);
  else
    $display("postponed FAIL %0t", $time);

  f: assert property (@(posedge aclk) $future_gclk(1'b1))
    $display("future PASS %0t", $time);
  else
    $display("future FAIL %0t", $time);

  k: assert property (@(posedge aclk) $future_gclk(e.triggered))
    $display("kill PASS %0t", $time);
  else
    $display("kill FAIL %0t", $time);

  initial begin
    #15 $assertkill(0, k);
  end
  initial #50 $finish;
endmodule
