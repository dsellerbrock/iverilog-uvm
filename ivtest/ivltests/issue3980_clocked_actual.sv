`timescale 1ns/1ns
module issue3980_clocked_actual;
  logic clk0 = 0, clk1 = 0;
  always #5 clk0 = ~clk0;
  always #7 clk1 = ~clk1;

  logic a = 0, b = 0;
  logic d = 0, e = 0, f = 0;
  logic x = 0, y = 0, z = 0;
  int reports[4];
  int dpass = 0, apass = 0;
  time dtime = 0, atime = 0;

  task automatic verdict(int id, bit passed, bit expected, time tick);
    if (passed != expected || $time != tick)
      $fatal(1, "case %0d pass=%b at %0t, expected %b at %0t",
             id, passed, $time, expected, tick);
    reports[id]++;
  endtask

  property p_whole(sequence q); q; endproperty
  property p_tail(sequence q); q ##1 f; endproperty
  property p_flow(sequence q); q ##1 z; endproperty

  // A clocked sequence actual supplies the leading clock when the assertion
  // site has no clock.
  lead_whole: cover property (p_whole(@(posedge clk0) a ##1 b))
    verdict(0, 1, 1, 15);
  direct_whole: cover property (@(posedge clk0) a ##1 b)
    verdict(1, 1, 1, 15);

  // The supplied leading clock also clocks the enclosing continuation.
  lead_tail: cover property (p_tail(@(posedge clk0) d ##1 e))
    verdict(2, 1, 1, 25);
  direct_tail: cover property (@(posedge clk0) d ##1 e ##1 f)
    verdict(3, 1, 1, 25);

  // A parenthesized clock-changing actual keeps its internal clock change;
  // the continuation after the actual resumes the enclosing clock.
  direct_flow: cover property (@(posedge clk0)
      x ##1 @(posedge clk1) y ##1 @(posedge clk0) z)
    begin dpass++; dtime = $time; end
  actual_flow: cover property (@(posedge clk0) p_flow((x ##1 @(posedge clk1) y)))
    begin apass++; atime = $time; end

  initial begin
    #1 a = 1; d = 1; x = 1; y = 1;
    #5 a = 0; d = 0; x = 0;
    #2 z = 1;
    #4 b = 1; e = 1;
    #5 b = 0; e = 0;
    #5 f = 1; #5 f = 0;
    #25 y = 0; z = 0;
    #20;
    if (dpass != apass || dtime != atime || apass == 0 || atime == 0)
      $fatal(1, "flow mismatch direct=%0d/%0t actual=%0d/%0t",
             dpass, dtime, apass, atime);
    for (int i = 0; i < 4; i++)
      if (reports[i] != 1)
        $fatal(1, "case %0d reports=%0d", i, reports[i]);
    $display("PASSED");
    $finish(0);
  end
endmodule
