// Issue #4167: IEEE 1800-2023 21.2.1.6 says a packed structure type shall
// print as an assignment pattern with named elements. A packed-struct
// expression must render the same way as a plain variable: a function
// result, a conditional whose two arms have that structure type, and a
// member select that is itself a packed structure.
//
// The conditional is the case that used to lose its member layout: the
// target intentionally omits net_type on a TERNARY node, so %p saw only
// the packed vector and printed its numeric value.

module tb;
  typedef struct packed { logic [3:0] a; bit [3:0] b; } k_t;
  typedef struct packed { logic [1:0] t; k_t inner; } n_t;

  k_t k = '{a: 4'h3, b: 4'h5};
  k_t k2 = '{a: 4'h3, b: 4'h5};
  n_t n;
  logic pick = 1'b1;
  logic pick0 = 1'b0;
  logic pickx = 1'bx;
  int i1 = 7;
  int i2 = 8;
  int errors = 0;
  string got;

  function automatic k_t same(k_t x);
    return x;
  endfunction

  initial begin
    n = '{t: 2'b01, inner: k};

    got = $sformatf("%p", k);
    if (got != "'{a:3, b:5}") begin
      errors += 1;
      $display("FAILED variable: %0s", got);
    end

    got = $sformatf("%p", same(k));
    if (got != "'{a:3, b:5}") begin
      errors += 1;
      $display("FAILED function: %0s", got);
    end

    got = $sformatf("%p", pick ? k : k2);
    if (got != "'{a:3, b:5}") begin
      errors += 1;
      $display("FAILED conditional true: %0s", got);
    end

    got = $sformatf("%p", pick0 ? k : k2);
    if (got != "'{a:3, b:5}") begin
      errors += 1;
      $display("FAILED conditional false: %0s", got);
    end

    got = $sformatf("%p", pickx ? k : k2);
    if (got != "'{a:3, b:5}") begin
      errors += 1;
      $display("FAILED conditional x: %0s", got);
    end

    got = $sformatf("%p", n.inner);
    if (got != "'{a:3, b:5}") begin
      errors += 1;
      $display("FAILED member: %0s", got);
    end

    // An integral conditional keeps its ordinary numeric rendering.
    got = $sformatf("%p", pick ? i1 : i2);
    if (got != "7") begin
      errors += 1;
      $display("FAILED integral conditional: %0s", got);
    end

    if (errors != 0) $fatal(1, "FAILED: %0d checks", errors);
    $display("PASSED");
  end
endmodule
