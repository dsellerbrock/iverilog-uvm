// IEEE 1800-2023 18.5.3: nonzero dist weights cannot make randomize()
// fail when a weight expression reads an unfixed random variable.
class unfixed_weight;
  rand bit p;
  rand bit [3:0] r;
  constraint c {
    r inside {1, 9};
    p dist {0 :/ r, 1 :/ 1};
  }
endclass

class coupled_weight;
  rand bit value;
  rand bit weight;
  constraint c { value dist {0 := (weight + 1), 1 := 1}; }
endclass

class multi_dist_weight;
  rand bit value;
  rand bit [3:0] other;
  rand bit weight;
  constraint c {
    other == value;
    value dist {0 := 1, 1 := 2};
    other dist {0 := (weight + 1), 1 := 1};
  }
endclass

module issue3105_random_dist_weight;
  unfixed_weight f = new;
  coupled_weight g = new;
  multi_dist_weight h = new;
  int p0 = 0, p1 = 0, r1 = 0, r9 = 0, bad = 0;

  initial begin
    f.srandom(3105);
    repeat (200) begin
      if (!f.randomize()) bad++;
      else if (f.r == 1 || f.r == 9) begin
        if (f.r == 1) r1++;
        else r9++;
        if (f.p == 0) p0++;
        else if (f.p == 1) p1++;
        else bad++;
      end else bad++;
    end

    g.srandom(31051);
    repeat (100)
      if (!g.randomize()) bad++;

    h.srandom(31052);
    repeat (100)
      if (!h.randomize() || h.value != h.other) bad++;

    if (bad != 0)
      $fatal(1, "random-dependent dist weights failed: %0d", bad);
    if (p0 == 0 || p1 == 0 || r1 == 0 || r9 == 0)
      $fatal(1, "unfixed random-dependent weight lost outcomes: p=%0d:%0d r=%0d:%0d",
             p0, p1, r1, r9);
    $display("PASS");
  end
endmodule
