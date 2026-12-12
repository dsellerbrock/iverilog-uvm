// Issue #4368: before time 0's processes start, a net has its default
// value z (IEEE 1800-2017/2023 6.7). A continuous assignment has not
// evaluated yet, and a variable's default x is not a driver output, so a
// net driven from a variable must not read x from a static initializer.
// After time 0 starts, the continuous assignment settles and the net
// takes the driver value.

module tb;
  logic r;
  wire wv, wc;

  assign wv = r;
  assign wc = 1'b1;

  logic init_wv, init_wc;
  int errors = 0;

  function automatic int peek();
    init_wv = wv;
    init_wc = wc;
    return 1;
  endfunction

  int a = peek();

  initial begin
    if (init_wv !== 1'bz) begin
      errors += 1;
      $display("FAILED static initializer variable-driven net %b (expected z)",
               init_wv);
    end
    if (init_wc !== 1'bz) begin
      errors += 1;
      $display("FAILED static initializer constant-driven net %b (expected z)",
               init_wc);
    end

    #1;
    if (wv !== 1'bx) begin
      errors += 1;
      $display("FAILED t1 variable-driven net %b (expected x)", wv);
    end
    if (wc !== 1'b1) begin
      errors += 1;
      $display("FAILED t1 constant-driven net %b (expected 1)", wc);
    end

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
