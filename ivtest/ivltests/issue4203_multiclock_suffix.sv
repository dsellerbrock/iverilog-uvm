// IEEE 1800-2017/2023 16.13.1-16.13.3 and 16.12.7: a fixed ##1 suffix after
// a parenthesized multiclocked antecedent resumes on the enclosing clock.
module issue4203_multiclock_suffix;
  reg c = 0, d = 0, w = 1, x = 1, y = 0, z = 0, q = 0;
  always #5 c = ~c;
  always #7 d = ~d;
  initial $assertvacuousoff(1);

  // y is high on the coincident d edges at 35, 105 and 175.
  initial begin
    #34 y = 1; #2 y = 0;
    #68 y = 1; #2 y = 0;
    #68 y = 1; #2 y = 0;
  end
  // z is high only at the next c edges 45 and 115, not at 185.
  initial begin
    #44 z = 1; #2 z = 0;
    #68 z = 1; #2 z = 0;
  end
  // q is high only for the positive attempt at 55; it is false at 125.
  initial begin
    #54 q = 1; #2 q = 0;
  end

  assert property (@(posedge c) w ##1 (x ##1 @(posedge d) y) ##1 z |=> q)
    $display("assert pass at %0t", $time);
  else
    $display("assert fail at %0t", $time);

  assert property (@(posedge c) w ##1 ((x ##1 @(posedge d) y)) ##1 z |=> q)
    $display("double pass at %0t", $time);
  else
    $display("double fail at %0t", $time);

  cover property (@(posedge c) w ##1 (x ##1 @(posedge d) y) ##1 z |=> q)
    $display("cover pass at %0t", $time);

  // Fully explicit clock control for the same three attempts.
  assert property (@(posedge c) w ##1 x ##1 @(posedge d) y |=> @(posedge c) z)
    $display("explicit pass at %0t", $time);
  else
    $display("explicit fail at %0t", $time);

  initial begin
    #210 $display("done");
    $finish;
  end
endmodule
