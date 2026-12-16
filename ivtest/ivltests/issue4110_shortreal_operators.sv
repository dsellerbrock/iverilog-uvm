// IEEE 1800-2017/2023 6.12, 11.3.1, 11.4.11, 11.8.1-11.8.2:
// scalar operators whose floating operands are all shortreal keep the
// shortreal subtype and round each intermediate result to binary32.
module shortreal_operators_test;
  localparam shortreal CA = 16777216.0;
  localparam shortreal CB = 1.0;
  localparam real FOLDED = (CA + CB) - CA;
  localparam real FOLDED_SUM = CA + CB;
  localparam real FOLDED_MIXED = (CA + 1.0) - CA;
  localparam real FOLDED_COND = 1'b0 ? (CA + CB) : 16777217;

  integer errors;
  shortreal a, b, t, ws, inc;
  real r, r2, ra, rb, rr;
  bit sel;
  wire real w_diff;
  wire real w_mixed;
  wire real w_sum;
  assign w_diff = (a + b) - a;
  assign w_mixed = (a + 1.0) - a;
  assign w_sum = a + b;
  assign ws = a + b;

  task automatic check_bits(input real got, input [63:0] want,
                            input string what);
    if ($realtobits(got) !== want) begin
      $display("FAIL: %s = %h, want %h", what, $realtobits(got), want);
      errors++;
    end
  endtask

  initial begin
    errors = 0;
    a = 16777216.0;
    b = 1.0;
    ra = 16777216.0;
    rb = 1.0;
    sel = 1'b0;
    #1;

    // Continuous path: intermediate addition must round to binary32.
    if (w_diff != 0.0) begin
      $display("FAIL: continuous (a+b)-a = %f", w_diff);
      errors++;
    end
    if (w_mixed != 1.0) begin
      $display("FAIL: continuous real-operand (a+1.0)-a = %f", w_mixed);
      errors++;
    end
    check_bits(w_sum, 64'h4170000000000000, "continuous a+b");
    check_bits(real'(ws), 64'h4170000000000000, "continuous shortreal a+b");

    // Procedural path.
    r = (a + b) - a;
    if (r != 0.0) begin
      $display("FAIL: procedural (a+b)-a = %f", r);
      errors++;
    end
    r = (a + 1.0) - a;
    if (r != 1.0) begin
      $display("FAIL: procedural real-operand (a+1.0)-a = %f", r);
      errors++;
    end
    r = a + b;
    check_bits(r, 64'h4170000000000000, "procedural a+b assigned to real");
    t = a + b;
    check_bits(real'(t), 64'h4170000000000000, "procedural shortreal a+b");
    r2 = (ra + rb) - ra;
    if (r2 != 1.0) begin
      $display("FAIL: real operands (ra+rb)-ra = %f", r2);
      errors++;
    end

    // Comparisons use the common operand precision.
    if ((a + b) != a) begin
      $display("FAIL: (a+b) comparison did not use shortreal precision");
      errors++;
    end
    if (!((a + b) == 16777216.0)) begin
      $display("FAIL: (a+b) == 16777216.0");
      errors++;
    end
    if (!((a + 1.0) == 16777217.0)) begin
      $display("FAIL: real-operand (a+1.0) == 16777217.0");
      errors++;
    end

    // Conditional arms combining integral and shortreal values share the
    // shortreal result subtype.
    r = sel ? (a + b) : 16777217;
    check_bits(r, 64'h4170000000000000, "conditional integral arm");
    sel = 1'b1;
    r = sel ? (a + b) : 16777217;
    check_bits(r, 64'h4170000000000000, "conditional shortreal arm");
    r = sel ? 16777217 : (a + b);
    check_bits(r, 64'h4170000000000000,
               "selected integral conditional arm");

    // Folded constants preserve the shortreal result subtype.
    if (FOLDED != 0.0) begin
      $display("FAIL: folded (CA+CB)-CA = %f", FOLDED);
      errors++;
    end
    check_bits(FOLDED_SUM, 64'h4170000000000000, "folded CA+CB");
    if (FOLDED_MIXED != 1.0) begin
      $display("FAIL: folded mixed (CA+1.0)-CA = %f", FOLDED_MIXED);
      errors++;
    end
    check_bits(FOLDED_COND, 64'h4170000000000000,
               "folded integral conditional");

    // Prefix increment/decrement returns the rounded value that was written.
    inc = 16777215.0;
    r = ++inc;
    if (r != 16777216.0 || inc != 16777216.0) begin
      $display("FAIL: first ++inc = %f inc = %f", r, inc);
      errors++;
    end
    r = ++inc;
    check_bits(r, 64'h4170000000000000, "rounded ++inc result");
    check_bits(real'(inc), 64'h4170000000000000, "rounded ++inc target");
    inc = -16777216.0;
    r = --inc;
    check_bits(r, 64'hc170000000000000, "rounded --inc result");
    check_bits(real'(inc), 64'hc170000000000000, "rounded --inc target");

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
    $finish;
  end
endmodule
