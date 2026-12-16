// IEEE 1800-2017/2023 16.9.3/16.9.4: the strictly prior time-step rule for
// the global clocking sampled value functions. v is 3 from t=1 and 9 from
// t=11; gclk posedges (global ticks) are at 5, 15, 25. A Reactive action at
// a tick must see the sample of the strictly prior tick, not the sample the
// same tick just took; a reader after the tick sees that tick's sample.
// Covers an assertion clock coincident with the global clock and an
// independent one whose edges happen to coincide.
module issue712_gclk_strict;
  bit gclk = 0;
  bit clk2 = 0;
  logic [7:0] v = 0;
  int fails = 0;
  always #5 gclk = ~gclk;
  always #5 clk2 = ~clk2;
  global clocking g @(posedge gclk); endclocking

  initial begin
    #1  v = 3;
    #10 v = 9;
  end

  // Reactive action on an assertion clock coincident with the global ticks.
  c_react: assert property (@(posedge gclk) 1'b1)
    case ($time)
      5: begin
        $display("react@%0t past=%0d changed=%b", $time,
                 $past_gclk(v), $changed_gclk(v));
        if ($past_gclk(v) !== 8'd0 || $changed_gclk(v) !== 1'b1) fails++;
      end
      15: begin
        $display("react@%0t past=%0d changed=%b rose=%b fell=%b stable=%b",
                 $time, $past_gclk(v), $changed_gclk(v), $rose_gclk(v),
                 $fell_gclk(v), $stable_gclk(v));
        if ($past_gclk(v) !== 8'd3 || $changed_gclk(v) !== 1'b1
            || $rose_gclk(v) !== 1'b0 || $fell_gclk(v) !== 1'b0
            || $stable_gclk(v) !== 1'b0) fails++;
      end
      25: begin
        $display("react@%0t past=%0d stable=%b changed=%b", $time,
                 $past_gclk(v), $stable_gclk(v), $changed_gclk(v));
        if ($past_gclk(v) !== 8'd9 || $stable_gclk(v) !== 1'b1
            || $changed_gclk(v) !== 1'b0) fails++;
      end
      default: ;
    endcase

  // Assertion clock independent of the global clock (edges coincide here).
  c_indep: assert property (@(posedge clk2) 1'b1)
    case ($time)
      15: begin
        $display("indep@%0t past=%0d changed=%b", $time,
                 $past_gclk(v), $changed_gclk(v));
        if ($past_gclk(v) !== 8'd3 || $changed_gclk(v) !== 1'b1) fails++;
      end
      default: ;
    endcase

  // Procedural check one time unit after the tick at 15: all five functions
  // must see the tick's sample (v became 9 at t=11, before the tick).
  initial begin
    #16;
    $display("proc@%0t past=%0d rose=%b fell=%b stable=%b changed=%b", $time,
             $past_gclk(v), $rose_gclk(v), $fell_gclk(v), $stable_gclk(v),
             $changed_gclk(v));
    if ($past_gclk(v) !== 8'd9 || $rose_gclk(v) !== 1'b0
        || $fell_gclk(v) !== 1'b0 || $stable_gclk(v) !== 1'b1
        || $changed_gclk(v) !== 1'b0) fails++;
    if (fails == 0)
      $display("PASS");
    else
      $display("FAIL total=%0d", fails);
    $finish(0);
  end
endmodule
