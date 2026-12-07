// IEEE 1800-2017 §6.12/§6.12.2 (1800-2023 §6.12/§6.12.1): a scalar
// shortreal variable holds binary32 precision. Every store into it
// (blocking, NBA, formal argument, force, initializer) rounds to the
// nearest 32-bit float before it compares, stores or notifies.
//
// Pre-fix: shortreal vars stored binary64, so 0.1 kept the double
// pattern 3fb999999999999a, 16777217 stayed exact and 1e39 was a
// finite double.
module shortreal_scalar_test;

  integer errors = 0;
  integer changes = 0;

  shortreal r;
  shortreal rinit = 16777217;
  real q;
  shortreal rf;

  // Downstream consumer of a forced value.
  wire [63:0] rf_bits = $realtobits(real'(rf));

  always @(r) if (r == 16777216.0) changes++;

  task automatic t_auto(shortreal x);
    if ($realtobits(real'(x)) !== 64'h3fb99999a0000000) begin
      $display("FAIL: automatic formal x = %h", $realtobits(real'(x)));
      errors++;
    end
  endtask

  task t_static(shortreal x);
    if ($realtobits(real'(x)) !== 64'h3fb99999a0000000) begin
      $display("FAIL: static formal x = %h", $realtobits(real'(x)));
      errors++;
    end
  endtask

  task chk_bits(input shortreal v, input [63:0] want, input string what);
    if ($realtobits(real'(v)) !== want) begin
      $display("FAIL: %s = %h, want %h", what, $realtobits(real'(v)), want);
      errors++;
    end
  endtask

  initial begin
    // 0.1 promotes to the binary32 pattern of 0.1f.
    q = 0.1;
    r = 0.1;
    if (r == q) begin
      $display("FAIL: shortreal 0.1 compares equal to real 0.1");
      errors++;
    end
    chk_bits(r, 64'h3fb99999a0000000, "0.1 promoted");

    // Declaration initializer rounds too.
    chk_bits(rinit, 64'h4170000000000000, "init 16777217");

    // Rounding to the nearest float: 2^24+1 -> 2^24.
    r = 16777217;
    if (r != 16777216.0) begin
      $display("FAIL: 16777217 did not round: %f", r);
      errors++;
    end

    // NBA after the update: 16777217 rounds to 16777216, the same
    // float the blocking write above stored, so the read shows
    // 16777216 and there must be no new value-change event.
    r <= 16777217;
    #1;
    if ($realtobits(real'(r)) !== 64'h4170000000000000) begin
      $display("FAIL: NBA value %f", r);
      errors++;
    end
    // Two writes that round to the same float: one value change.
    if (changes != 1) begin
      $display("FAIL: %0d value changes, want 1", changes);
      errors++;
    end

    // Finite overflow stays finite just below the boundary and
    // becomes infinity above it.
    r = 3.4028235e38;
    if ($realtobits(real'(r)) !== 64'h47efffffe0000000) begin
      $display("FAIL: near-max shortreal = %h", $realtobits(real'(r)));
      errors++;
    end
    r = 3.4028236e38;
    chk_bits(r, 64'h7ff0000000000000, "overflow 3.4028236e38");
    r = 1e39;
    chk_bits(r, 64'h7ff0000000000000, "overflow 1e39");

    // Signed zero and subnormal preservation.
    r = -0.0;
    if ($realtobits(real'(r)) !== 64'h8000000000000000) begin
      $display("FAIL: -0.0 = %h", $realtobits(real'(r)));
      errors++;
    end
    r = 1e-40;   // subnormal float
    if (r <= 0.0 || r >= 1.2e-38) begin
      $display("FAIL: subnormal 1e-40 = %h", $shortrealtobits(r));
      errors++;
    end

    // Value formals, automatic and static.
    t_auto(0.1);
    t_static(0.1);

    // Force normalizes before storage and fanout.
    force rf = 16777217;
    #1;
    if ($realtobits(real'(rf)) !== 64'h4170000000000000
        || rf_bits !== 64'h4170000000000000) begin
      $display("FAIL: forced shortreal read %h consumer %h",
               $realtobits(real'(rf)), rf_bits);
      errors++;
    end
    release rf;

    if (errors == 0)
      $display("PASS: shortreal scalars hold binary32 precision");
    else
      $display("FAIL: %0d errors", errors);
    $finish;
  end

endmodule
