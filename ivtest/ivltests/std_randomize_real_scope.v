// IEEE 1800-2023 18.4/18.12: std::randomize() accepts a real (and
// realtime) destination and draws a uniform value over the finite range
// of the type. The draw comes from the caller's process RNG, so a
// reseed replays it bit-exactly. IEEE 1800-2017 rejects the real
// destination; that edition is covered by std_randomize_real_scope_2017_fail.

module test;

  int  failed = 0;
  real r;
  realtime rt;
  int  i;
  longint b0, b1, c0, c1;

  `define check(cond, msg) \
    if (!(cond)) begin \
      $display("FAILED: %0s", msg); \
      failed = 1; \
    end

  function automatic bit is_finite(input real v);
    longint bits;
    bits = $realtobits(v);
    return ((bits & 64'h7ff0000000000000) != 64'h7ff0000000000000);
  endfunction

  task automatic check_automatic_local;
    real loc;
    `check(std::randomize(loc) === 1, "automatic local returned false")
    `check(is_finite(loc), "automatic local is not finite")
    `check(loc > 1.0 || loc < -1.0, "automatic local has magnitude <= 1")
  endtask

  initial begin
    int seed;
    int draws;
    int positive;
    int negative;
    int changed;

    seed = 32'h1234_5678;

    // A discarded-result call must still randomize the destination.
    void'($urandom(seed));
    void'(std::randomize(r));
    `check(is_finite(r), "discarded-result call is not finite")
    `check(r > 1.0 || r < -1.0, "discarded-result call has magnitude <= 1")

    // Repeated draws reach both signs and magnitudes above 1, always
    // finite.
    void'($urandom(seed));
    positive = 0;
    negative = 0;
    for (draws = 0; draws < 32; draws = draws + 1) begin
      `check(std::randomize(r) === 1, "expression call returned false")
      `check(is_finite(r), "draw is not finite")
      if (r > 1.0)
        positive = positive + 1;
      else if (r < -1.0)
        negative = negative + 1;
    end
    `check(positive > 0, "no draw above 1")
    `check(negative > 0, "no draw below -1")

    // A realtime destination takes the same path.
    void'(std::randomize(rt));
    `check(is_finite(rt), "realtime draw is not finite")
    `check(rt > 1.0 || rt < -1.0, "realtime draw has magnitude <= 1")

    // An integral sibling keeps its ordinary draw.
    changed = 0;
    for (draws = 0; draws < 8; draws = draws + 1) begin
      i = 0;
      void'(std::randomize(r, i));
      if (i != 0)
        changed = changed + 1;
    end
    `check(changed > 0, "integral sibling was not randomized")

    // Reseeding the process RNG replays the same real draws bit-exactly.
    void'($urandom(seed));
    void'(std::randomize(r));
    b0 = $realtobits(r);
    void'(std::randomize(r));
    b1 = $realtobits(r);
    void'($urandom(seed));
    void'(std::randomize(r));
    c0 = $realtobits(r);
    void'(std::randomize(r));
    c1 = $realtobits(r);
    `check(b0 === c0, "first draw did not replay after reseed")
    `check(b1 === c1, "second draw did not replay after reseed")

    check_automatic_local;

    if (!failed)
      $display("PASSED");
  end

endmodule
