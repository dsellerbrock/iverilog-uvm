// IEEE 1800-2017/2023 16.7 and 16.9.1: ranged cycle-delay concatenation
// after a grouped sequence combinator.
module top;
  logic clk = 0;
  always #5 clk = ~clk;

  logic a1, b1, c1;
  logic a2, b2, c2;
  logic a3, b3, c3;
  logic a4, b4, c4, d4;
  logic a6, b6, c6;
  logic a7, b7, c7;
  int p1 = 0, p2 = 0, p3 = 0, p4 = 0, p6 = 0, p7 = 0;
  int ff = 0;

  t1: cover property (@(posedge clk) (a1 and b1) ##[1:2] c1) p1++;
  t2: cover property (@(posedge clk) (a2 or b2) ##[0:1] c2) p2++;
  t3: cover property (@(posedge clk) (a3 and b3) ##[1:$] c3) p3++;
  t4: cover property (@(posedge clk) a4 ##2 (b4[*0] or c4) ##1 d4) p4++;
  t6: cover property (@(posedge clk) (a6 and b6) ##[*] c6) p6++;
  t7: cover property (@(posedge clk) (a7 and b7) ##[+] c7) p7++;
  // A match outside the bounded window fails the implication consequent.
  tf: assert property (@(posedge clk)
        (a1 && b1) |-> ((a1 and b1) ##[1:2] c1)) else ff++;

  task check(input bit ok, input string what);
    if (!ok) begin
      $display("FAIL %s p1=%0d p2=%0d p3=%0d p4=%0d p6=%0d p7=%0d ff=%0d",
               what, p1, p2, p3, p4, p6, p7, ff);
      $fatal(1);
    end
  endtask

  initial begin
    a1 = 0; b1 = 0; c1 = 0;
    a2 = 0; b2 = 0; c2 = 0;
    a3 = 0; b3 = 0; c3 = 0;
    a4 = 0; b4 = 0; c4 = 0; d4 = 0;
    a6 = 0; b6 = 0; c6 = 0;
    a7 = 0; b7 = 0; c7 = 0;

    // [1:2] can succeed only at the second delay when c is low at the first.
    @(negedge clk); a1 = 1; b1 = 1; c1 = 0;
    // tf starts here; keep c1 low through both allowed delays, then high.
    @(negedge clk); a1 = 0; b1 = 0; c1 = 0;
    @(posedge clk); #1;
    check(p1 == 0 && ff == 0, "range not yet matched");
    @(negedge clk); c1 = 1;
    @(posedge clk); #1;
    check(p1 == 1 && ff == 0, "range matched at second delay");
    @(negedge clk); c1 = 0;
    @(posedge clk); #1;
    check(p1 == 1 && ff == 0, "range does not repeat");

    // The same window fails when c stays low at both allowed delays.
    @(negedge clk); a1 = 1; b1 = 1; c1 = 0;
    @(negedge clk); a1 = 0; b1 = 0; c1 = 0;
    @(negedge clk); c1 = 0;
    @(posedge clk); #1;
    check(p1 == 1 && ff == 1, "candidate outside range fails");
    @(negedge clk); c1 = 1;
    @(posedge clk); #1;
    check(p1 == 1 && ff == 1, "late c does not revive failed attempt");
    @(negedge clk); c1 = 0;

    // A zero-inclusive range matches on the start tick and at the next tick.
    @(negedge clk); a2 = 1; c2 = 1;
    @(posedge clk); #1;
    check(p2 == 1, "zero-inclusive range zero delay");
    @(negedge clk); a2 = 0; c2 = 0;
    @(negedge clk); a2 = 1; c2 = 0;
    @(negedge clk); a2 = 0; c2 = 1;
    @(posedge clk); #1;
    check(p2 == 2, "zero-inclusive range one delay");
    @(negedge clk); c2 = 0;

    // An unbounded upper bound can match after more than two delays.
    @(negedge clk); a3 = 1; b3 = 1; c3 = 0;
    @(negedge clk); a3 = 0; b3 = 0;
    @(negedge clk);
    @(negedge clk);
    @(posedge clk); #1;
    check(p3 == 0, "unbounded range still pending");
    @(negedge clk); c3 = 1;
    @(posedge clk); #1;
    check(p3 == 1, "unbounded range matched late");
    @(negedge clk); c3 = 0;

    // The empty alternative matches after the fixed leading delay.
    @(negedge clk); a4 = 1; b4 = 0; c4 = 0; d4 = 0;
    @(negedge clk); a4 = 0;
    @(negedge clk);
    @(negedge clk); d4 = 1;
    @(posedge clk); #1;
    check(p4 == 1, "empty alternative after fixed delay");
    @(negedge clk); d4 = 0;

    // `##[*]` includes the zero delay.
    @(negedge clk); a6 = 1; b6 = 1; c6 = 1;
    @(posedge clk); #1;
    check(p6 == 1, "star range zero delay");
    @(negedge clk); a6 = 0; b6 = 0; c6 = 0;

    // `##[+]` excludes the zero delay but accepts the next tick.
    @(negedge clk); a7 = 1; b7 = 1; c7 = 1;
    @(posedge clk); #1;
    check(p7 == 0, "plus range excludes zero delay");
    @(negedge clk); a7 = 0; b7 = 0; c7 = 1;
    @(posedge clk); #1;
    check(p7 == 1, "plus range matches one delay");
    @(negedge clk); c7 = 0;

    $display("PASS");
    $finish;
  end
endmodule
