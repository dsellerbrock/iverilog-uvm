// IEEE 1800-2017/2023 16.13.2 and 16.13.3: grouping parentheses around a
// multiclocked subsequence are transparent.  `((x ##1 @(posedge d) y))'
// is the same antecedent as `(x ##1 @(posedge d) y)', with the same clocks
// and the same delays.
//
// c toggles every 5 units and d every 7 units, so y matches on posedge d
// at 21 and again at 77.  The attempt that starts at posedge c=15 completes
// its antecedent at 21, and a nonoverlapping implication checks z at the
// next posedge c=25, where z is true.  The attempts that start at c=65 and
// c=75 complete at 77 and check z at c=85, where z is false.
module issue4202_multiclock_grouping;
  reg c = 0, d = 0, w = 1, x = 1, y = 0, z = 0;

  always #5 c = ~c;
  always #7 d = ~d;

  // Report only nonvacuous outcomes, so a "pass" line proves that the
  // grouped antecedent actually matched.
  initial $assertvacuousoff(1);

  initial begin
    #20 y = 1; #10 y = 0;
    #46 y = 1; #10 y = 0;
  end

  initial begin
    #24 z = 1;
    #60 z = 0;
  end

  // The single-group form is the control: it already compiled on main.
  control: assert property (@(posedge c) w ##1 (x ##1 @(posedge d) y) |=> z)
    $display("control pass at %0t", $time);
  else
    $display("control fail at %0t", $time);

  // The redundant group must behave exactly the same way.
  redundant: assert property (@(posedge c) w ##1 ((x ##1 @(posedge d) y)) |=> z)
    $display("redundant pass at %0t", $time);
  else
    $display("redundant fail at %0t", $time);

  initial begin
    #100 $display("done");
    $finish;
  end
endmodule
