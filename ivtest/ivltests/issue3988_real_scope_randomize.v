// IEEE 1800-2023 18.4/18.12: constrained real scope randomization draws
// uniformly from finite intervals, accepts captured scalar real bounds and
// open endpoints, commits integral siblings transactionally, and restores
// the process RNG on failure.
module issue3988_real_scope_randomize;
  real v, lo, hi;
  int i, r, failures, low_half, seed;
  int after_fail, expected;

  initial begin
    failures = 0;
    seed = 32'h1357_2468;

    // Exact interval reproducer and broad equal-width half counts.
    void'($urandom(seed));
    low_half = 0;
    for (i = 0; i < 200; i = i + 1) begin
      r = std::randomize(v) with { v inside {[1.0:2.0]}; };
      if (!r || !(v >= 1.0 && v <= 2.0) || v != v) failures = failures + 1;
      if (v < 1.5) low_half = low_half + 1;
    end
    if (low_half < 60 || low_half > 140) begin
      $display("distribution half count %0d", low_half);
      failures = failures + 1;
    end

    // Captured scalar real bounds, including mutable values.
    lo = -1.5; hi = 2.5; v = 9.0;
    r = std::randomize(v) with { v inside {[lo:hi]}; };
    if (!r || !(v >= lo && v <= hi)) failures = failures + 1;
    for (i = 0; i < 16; i = i + 1) begin
      lo = -4.0 - i; hi = 4.0 + i;
      r = std::randomize(v) with { v > lo; v < hi; };
      if (!r || !(v > lo && v < hi)) failures = failures + 1;
    end

    // Singleton intervals and equality.
    v = 0.0;
    r = std::randomize(v) with { v inside {[3.5:3.5]}; };
    if (!r || v != 3.5) failures = failures + 1;
    v = 0.0;
    r = std::randomize(v) with { v == -2.25; };
    if (!r || v != -2.25) failures = failures + 1;
    lo = -7.5; v = 0.0;
    r = std::randomize(v) with { v == lo; };
    if (!r || v != -7.5) failures = failures + 1;

    // Strict comparison endpoints and reversed direct comparisons.
    for (i = 0; i < 64; i = i + 1) begin
      r = std::randomize(v) with { v > 1.0; v < 2.0; };
      if (!r || !(v > 1.0 && v < 2.0)) failures = failures + 1;
    end
    hi = 5.25;
    r = std::randomize(v) with { 2.0 <= v; v <= hi; };
    if (!r || !(v >= 2.0 && v <= 5.25)) failures = failures + 1;

    // Successful integral sibling commits with the real destination.
    v = 0.0; i = 0;
    r = std::randomize(v, i) with { v >= 5.0; v <= 6.0; i == 7; };
    if (!r || !(v >= 5.0 && v <= 6.0) || i != 7) failures = failures + 1;

    // Contradictory interval preserves both destinations.
    v = 7.5; i = 42;
    r = std::randomize(v, i) with { v > 2.0; v < 1.0; i == 7; };
    if (r || v != 7.5 || i != 42) failures = failures + 1;

    // Failure also leaves the next process RNG draw unchanged.
    void'($urandom(seed));
    r = std::randomize(v, i) with { v inside {[3.0:2.0]}; i == 7; };
    after_fail = $urandom;
    if (r || v != 7.5 || i != 42) failures = failures + 1;
    void'($urandom(seed));
    expected = $urandom;
    if (after_fail !== expected) failures = failures + 1;

    // Bare statement form uses the same constrained-real lowering.
    v = 0.0;
    std::randomize(v) with { v >= 5.0; v <= 6.0; };
    if (!(v >= 5.0 && v <= 6.0)) failures = failures + 1;
    lo = 10.0; hi = 12.0; v = 0.0;
    std::randomize(v) with { v inside {[lo:hi]}; };
    if (!(v >= 10.0 && v <= 12.0)) failures = failures + 1;

    if (failures == 0) begin
      $display("PASSED");
      $finish;
    end
    $fatal(1, "FAILED %0d", failures);
  end
endmodule
