// Issue #4317 (part 1 of #3502): an undelayed explicit continuous
// assignment from a whole packed two-state variable must deliver its
// value with one Active event at time zero (IEEE 1800-2017/2023
// 4.9.1, 6.6, 6.8 Table 6-7, 9.4.2), so time-zero waiters see the
// edge to the destination net.
module top;

  integer failures = 0;

  task check(int ok, string what);
    begin
      if (!ok) begin
        failures += 1;
        $display("FAILED: %s", what);
      end
    end
  endtask

  // C1: bare bit source (default 0) drives a tri. Exactly one
  // time-zero negedge; flag set through NBA by time 1.
  bit b1;
  tri t1;
  int n1 = 0;
  bit flag1;
  assign t1 = b1;
  always @(negedge t1) begin
    n1 += 1;
    flag1 <= 1'b1;
  end

  // C2: explicit bit b=0 initialization, same expectations.
  bit b2 = 1'b0;
  tri t2;
  int n2 = 0;
  bit flag2;
  assign t2 = b2;
  always @(negedge t2) flag2 <= 1'b1;
  always @(negedge t2) n2 += 1;

  // C3: bare bit with an equal initial-block write: no change event,
  // still exactly one time-zero negedge from the staged preload, and
  // the flag set through NBA by time 1.
  bit b3;
  tri t3;
  int n3 = 0;
  bit flag3;
  assign t3 = b3;
  initial b3 = 1'b0;
  always @(negedge t3) n3 += 1;
  always @(negedge t3) flag3 <= 1'b1;

  // C4: later changes and a time-zero live write: the live value
  // wins, the staged default is not replayed over it.
  bit b4;
  tri t4;
  int n4 = 0, p4 = 0;
  assign t4 = b4;
  always @(negedge t4) n4 += 1;
  always @(posedge t4) p4 += 1;
  initial begin
    b4 = 1'b1;      // live time-zero write, before the scheduler runs
    #0;
    check(t4 === 1'b1, "C4 live time-zero write reaches the net");
    #1;
    b4 = 1'b0;
    #1;
    check(n4 == 1 && p4 == 1 && t4 === 1'b0,
          "C4 one negedge, one posedge, no stale replay");
  end

  // C5: resolved case: the driver changes but the resolved net value
  // does not, so no spurious edge fires.
  bit b5 = 1'b1;
  wor w5;
  int n5 = 0;
  assign w5 = b5;
  assign w5 = 1'b1;
  always @(negedge w5) n5 += 1;
  initial begin
    #1 b5 = 1'b0;   // driver changes; w5 stays 1 through the other driver
    #1;
    check(w5 === 1'b1 && n5 == 0, "C5 resolved value unchanged, no edge");
  end

  // C6: full width vector and a part-select destination keep correct
  // values through the eligible and the ordinary paths.
  bit [3:0] v6;
  tri [3:0] t6;
  tri [7:0] t6p;
  assign t6 = v6;
  assign t6p[3:0] = v6;
  initial begin
    #1;
    check(t6 === 4'b0000 && t6p[3:0] === 4'b0000, "C6 zero preload values");
    v6 = 4'b0101;
    #1;
    check(t6 === 4'b0101 && t6p[3:0] === 4'b0101 && t6p[7:4] === 4'bzzzz,
          "C6 later value and untouched slice");
  end

  // C7: drive strengths pass through the time-zero driver: two weak1
  // drivers resolve to 1; when one drops to 0 at equal strength the
  // net resolves to X (the weak driver is really driving).
  bit b7 = 1'b1;
  bit c7 = 1'b1;
  tri t7;
  int n7 = 0;
  assign (weak0, weak1) t7 = b7;
  assign (weak0, weak1) t7 = c7;
  always @(negedge t7) n7 += 1;
  initial begin
    #1;
    check(t7 === 1'b1, "C7 weak drivers resolve to 1");
    c7 = 1'b0;
    #1;
    check(t7 === 1'bx, "C7 equal-strength conflict resolves to X");
  end

  // C8: negative control outside the eligible shape: a delayed
  // assignment delivers at its delay, not at time zero.
  bit b8 = 1'b1;
  tri t8;
  int n8 = 0;
  assign #1 t8 = b8;
  always @(negedge t8) n8 += 1;
  initial begin
    #0;
    check(t8 !== 1'b1 && n8 == 0, "C8 no time-zero delivery");
    #2;
    check(t8 === 1'b1 && n8 == 0, "C8 delayed delivery, no spurious edge");
  end

  initial begin
    #1;
    check(n1 == 1 && flag1 === 1'b1 && t1 === 1'b0,
          "C1 one time-zero negedge, NBA flag set");
    check(n2 == 1 && flag2 === 1'b1 && t2 === 1'b0,
          "C2 explicit zero bit, one time-zero negedge");
    check(n3 == 1 && flag3 === 1'b1 && t3 === 1'b0,
	  "C3 equal initial write, one negedge, NBA flag set");
    #3;
    if (failures == 0)
      $display("PASS");
    else
      $display("FAIL: %0d checks failed", failures);
  end

endmodule
