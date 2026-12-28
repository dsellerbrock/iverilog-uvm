// IEEE 1800-2017/2023 16.9.4: $falling_gclk compares the LSB of the operand
// sampled at the evaluation tick with the LSB sampled at the first strictly
// later global clock tick.

// The supplied falling case: five PASS lines at 15, 25, 35, 45, and 55.
module issue4328_falling_basic;
  timeunit 1ns;
  timeprecision 1ns;
  bit gclk = 0, a = 0;
  int cnt = 0;
  always #5 gclk = ~gclk;
  always @(negedge gclk) cnt++;
  global clocking g @(posedge gclk); endclocking
  initial #12 a = 1;
  p: assert property (@(posedge gclk) ($falling_gclk(a)) == (0))
    $display("PASS %0t", $time);
  else
    $display("FAIL %0t", $time);
  initial #60 $finish;
endmodule

// Falling positives for 1/X/Z->0, negatives for transitions into X/Z, and
// ascending packed-range/MSB-only cases.  The same module also checks both
// edge functions with overlapping global ticks and a disable iff pulse
// strictly between completed source attempts.
module issue4328_falling_edges;
  timeunit 1ns;
  timeprecision 1ns;
  bit gclk = 0;
  logic op = 1'b1;
  logic [0:7] av = 8'b00000001;
  global clocking g @(posedge gclk); endclocking
  always #5 gclk = ~gclk;

  // Scalar operand timelines: 1->0, 0->X, X->0, 0->Z, Z->0, 0->1, 1->0.
  initial begin
    #6  op = 1'b0;
    #10 op = 1'bx;
    #10 op = 1'b0;
    #10 op = 1'bz;
    #10 op = 1'b0;
    #10 op = 1'b1;
    #10 op = 1'b0;
  end

  // Ascending packed range: only the rightmost (LSB) index counts.  A
  // transition of the MSB alone must not create a falling edge.
  initial begin
    #6  av = 8'b10000001;
    #10 av = 8'b10000000;
    #10 av = 8'b00000000;
    #10 av = 8'b00000001;
  end

  p_op: assert property (@(posedge gclk) $falling_gclk(op))
    $display("op PASS %0t", $time);
  else
    $display("op FAIL %0t", $time);

  p_av: assert property (@(posedge gclk) $falling_gclk(av))
    $display("av PASS %0t", $time);
  else
    $display("av FAIL %0t", $time);

  initial #76 $finish;
endmodule

// Overlapping edge evaluations: global ticks at 5, 25, 45; assertion ticks
// at 10, 15, 25.  Current LSBs are 0, 1, 1; global samples are 1 at 25 and
// 0 at 45.  Attempt 10 rises, attempt 15 has no edge, and attempt 25 falls.
module issue4328_edge_overlap;
  timeunit 1ns;
  timeprecision 1ns;
  bit gclk = 0, aclk = 0, sig = 0, dis = 0;
  bit exp_rise = 1, exp_fall = 0;
  int passes = 0, fails = 0;
  global clocking g @(posedge gclk); endclocking

  initial begin
    #5  gclk = 1; #1 gclk = 0;
    #19 gclk = 1; #1 gclk = 0;
    #19 gclk = 1; #1 gclk = 0;
  end
  initial begin
    #10 aclk = 1; #1 aclk = 0;
    #4  aclk = 1; #1 aclk = 0;
    #9  aclk = 1; #1 aclk = 0;
  end
  initial begin
    #12 sig = 1;
    #18 sig = 0;
  end
  initial begin
    #11 exp_rise = 0; exp_fall = 0;
    #5  exp_rise = 0; exp_fall = 1;
  end
  initial begin
    #20 dis = 1;
    #1  dis = 0;
  end

  p_edges: assert property (@(posedge aclk) disable iff (dis)
    ($rising_gclk(sig) === exp_rise) && ($falling_gclk(sig) === exp_fall))
    begin passes++; $display("PASS %0t", $time); end
    else begin fails++; $display("FAIL %0t", $time); end

  initial begin
    #50;
    if (passes != 3 || fails != 0)
      $fatal(1, "Wrong edge counts passes=%0d fails=%0d", passes, fails);
    $finish;
  end
endmodule

// Postponed future sample: event e is true at source ticks 5 and 25, false at
// global tick 15, and triggered in an ordinary assertion's Reactive action at
// global tick 35.  The falling PASS is dispatched at 16 and the fail at 36.
module issue4328_falling_postponed;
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
    #5  -> e;
    #20 -> e;
  end
  initial begin
    #34 cond = 1;
  end

  q: assert property (@(posedge gclk) cond) begin
    cond = 0;
    -> e;
    $display("trigger %0t", $time);
  end else ;

  p: assert property (@(posedge aclk) $falling_gclk(e.triggered))
    $display("PASS %0t", $time);
  else
    $display("FAIL %0t", $time);

  initial #50 $finish;
endmodule
