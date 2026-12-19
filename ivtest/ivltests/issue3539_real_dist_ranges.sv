// IEEE 1800-2023 18.5.3: real-valued dist ranges and point items.
class equal_ranges;
  rand real v;
  constraint c { v dist {[1.0:2.0] :/ 1, [5.0:6.0] :/ 1}; }
endclass

class point_and_range;
  rand real a;
  constraint c { a dist {3.3 := 5, [1.0:2.0] :/ 1}; }
endclass

class weighted_ranges;
  rand real v;
  constraint c { v dist {[10.0:11.0] :/ 1, [20.0:21.0] :/ 3}; }
endclass

class pinned_range;
  rand real v;
  constraint c { v == 0.5; v dist {[0.25:0.75] :/ 1}; }
endclass

module issue3539_real_dist_ranges;
  equal_ranges eq;
  point_and_range pr;
  weighted_ranges wr;
  pinned_range pin;
  int eq_low = 0, eq_high = 0, bad = 0;
  int points = 0, range_values = 0;
  int wr_low = 0, wr_high = 0;

  initial begin
    eq = new;
    pr = new;
    wr = new;
    pin = new;
    eq.srandom(3539);
    pr.srandom(3540);
    wr.srandom(3541);

    repeat (1000) begin
      if (!eq.randomize()) bad++;
      else if (eq.v >= 1.0 && eq.v <= 2.0) eq_low++;
      else if (eq.v >= 5.0 && eq.v <= 6.0) eq_high++;
      else bad++;

      if (!pr.randomize()) bad++;
      else if (pr.a == 3.3) points++;
      else if (pr.a >= 1.0 && pr.a <= 2.0) range_values++;
      else bad++;

      if (!wr.randomize()) bad++;
      else if (wr.v >= 10.0 && wr.v <= 11.0) wr_low++;
      else if (wr.v >= 20.0 && wr.v <= 21.0) wr_high++;
      else bad++;

      if (!pin.randomize()) bad++;
      else if (pin.v != 0.5) bad++;
    end

    if (bad != 0)
      $fatal(1, "outside dist ranges: %0d", bad);
    if (eq_low < 350 || eq_high < 350)
      $fatal(1, "equal ranges not balanced: %0d:%0d", eq_low, eq_high);
    if (points < 750 || range_values < 30)
      $fatal(1, "point/range weights not respected: %0d:%0d",
             points, range_values);
    if (wr_high < 600 || wr_low < 100)
      $fatal(1, "weighted ranges not respected: %0d:%0d", wr_low, wr_high);

    $display("PASS");
  end
endmodule
