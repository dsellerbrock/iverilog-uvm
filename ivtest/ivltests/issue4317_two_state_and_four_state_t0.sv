// Issue #4317 regression guard, from the #4368 fix: a two-state variable
// publishes its value on the initialization list and its time-zero
// assignment driver delivers it once in the Active region (IEEE
// 1800-2017/2023 4.9.1, 6.8 Table 6-7, 9.4.2). A four-state variable must
// not drive its net before time 0: the net reads z through a static
// initializer and settles to x after time starts (6.7, 10.3). Both shapes
// must hold at the same time.
module top;

  integer errors = 0;

  // Two-state source: exactly one time-zero negedge on the driven tri.
  bit b2s;
  tri t2s;
  int n2s = 0;
  assign t2s = b2s;
  always @(negedge t2s) n2s += 1;

  // Four-state source default x: the driven net is z before time 0.
  logic r4s;
  wire w4s;
  assign w4s = r4s;
  logic seen4s;

  function automatic int peek();
    seen4s = w4s;
    return 1;
  endfunction

  int init4s = peek();

  initial begin
    if (seen4s !== 1'bz) begin
      $display("FAILED startup four-state net %b (expected z)", seen4s);
      errors += 1;
    end
    #1;
    if (n2s != 1 || t2s !== 1'b0) begin
      $display("FAILED two-state negedge n=%0d t=%b", n2s, t2s);
      errors += 1;
    end
    if (w4s !== 1'bx) begin
      $display("FAILED settled four-state net %b (expected x)", w4s);
      errors += 1;
    end
    if (errors != 0)
      $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end

endmodule
