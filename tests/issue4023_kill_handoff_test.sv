// Issue #4023 (part 1/5 of #3591): cancelling a concurrent attempt must
// reach every checker clock (IEEE 1800-2017/2023 39.5.1, 39.5.3).
//
// u5 shape: a multiclocked sequence `a ##[1:$] b ##1 @(posedge c2) d`.
// After the source match queues the cross-clock handoff, Kill its scope;
// ticking only c2 afterwards must not advance the stale handoff into a
// verdict. Red on main: the stale secondary-clock handoff reports
// success. Also checks that a fresh post-reset attempt succeeds exactly
// once and that an unselected instance is untouched by the scoped kill.
module issue4023_kill_handoff_test;
  bit clk = 0, c2 = 0;
  bit a = 0, b = 0, d = 1;
  int phase = 0;      // 0 warmup, 1 killed window, 2 fresh attempt
  int win_p = 0;      // u_sel verdicts during the killed window (0)
  int fresh_p = 0;    // u_sel passes in phase 2 (1)
  int fresh_f = 0;    // u_sel fails in phase 2 (0)
  int uns_p = 0;      // unselected instance pass actions (exact count)
  int warm_f = 0;     // expected u_sel fail on the warmup edge (a=0)
  int errors = 0;     // anything else from u_sel

  task pos_clk; begin clk = 0; #1; clk = 1; #4; end endtask
  task pos_c2;  begin c2  = 0; #1; c2  = 1; #4; end endtask

  // Selected: killed between its source match and the c2 handoff. As a
  // bare sequence it fails on any clk edge where the prefix cannot
  // start (a=0), so only the killed window and phase 2 are checked.
  u_sel: assert property (@(posedge clk) a ##[1:$] b ##1 @(posedge c2) d)
    begin
      if (phase == 1) win_p += 1;
      else if (phase == 2) fresh_p += 1;
      else errors += 1;
    end
    else begin
      if (phase == 1) win_p += 1;
      else if (phase == 2) fresh_f += 1;
      else warm_f += 1;
    end

  // Unselected instance: must keep reporting while u_sel is killed.
  u_uns: assert property (@(posedge clk) b |-> d)
    uns_p += 1;

  initial begin
    // warmup: one clk edge with a=0; u_sel legitimately fails its
    // unmatchable attempt, u_uns reports a pass
    b = 1; pos_clk;
    if (warm_f != 1 || uns_p != 1 || errors != 0) begin
      $display("FAIL: warmup warm_f=%0d uns_p=%0d errors=%0d",
               warm_f, uns_p, errors);
      $finish;
    end

    // source match on the next edge queues the c2 handoff
    a = 1; pos_clk;          // E1: a sampled, attempt live
    pos_clk;                 // E2: b held -> prefix matches, handoff queued
    #2;
    phase = 1;
    $assertkill(0, u_sel);
    $asserton(0, u_sel);     // Kill disables; re-arm for the fresh attempt
    pos_c2; pos_c2;          // tick only c2
    if (win_p != 0) begin
      $display("FAIL: killed handoff reported %0d verdict(s)", win_p);
      $finish;
    end

    // fresh attempt after the reset must succeed exactly once
    phase = 2;
    a = 1; pos_clk;          // E1': fresh attempt launches
    pos_clk;                 // E2': prefix matches -> handoff queued
    pos_c2;                  // fresh handoff completes
    if (fresh_p != 1 || fresh_f != 0) begin
      $display("FAIL: fresh attempt p=%0d f=%0d", fresh_p, fresh_f);
      $finish;
    end

    // u_uns kept reporting on every clk edge: W, E1, E2, E1', E2'
    if (uns_p != 5) begin
      $display("FAIL: unselected instance uns_p=%0d", uns_p);
      $finish;
    end
    if (errors != 0) begin
      $display("FAIL: %0d unexpected u_sel pass verdict(s)", errors);
      $finish;
    end
    $display("PASS: issue4023 kill handoff canceled on every clock");
    $finish;
  end
endmodule
