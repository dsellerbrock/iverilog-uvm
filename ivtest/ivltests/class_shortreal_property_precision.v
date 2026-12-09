// IEEE 1800-2017/2023 6.12: a shortreal stores a binary32 value. A class
// property of type shortreal must therefore return the binary32 value
// promoted to double, not the original binary64 value: 0.1 reads back as
// 0.100000001490116..., 16777217 rounds to 16777216, and a finite double
// beyond the binary32 range reads back as infinity. A real property in
// the same class keeps its binary64 value.

module test;

  int failed = 0;

  class Base;
    shortreal inherited_short = 0.1;
    real      inherited_real  = 0.1;
  endclass

  class C extends Base;
    shortreal s;
    static shortreal ss;
    real      d;
    function new();
      s = 0.1;
    endfunction
  endclass

  C c;
  C c2;
  real r;

  `define check(what, expr, expect) \
    r = expr; \
    if ($realtobits(r) !== expect) begin \
      $display("FAILED: %0s: got %h, expected %h", what, $realtobits(r), \
               expect); \
      failed = 1; \
    end

  initial begin
    c = new;
    c2 = new;

    // A constructor assignment to a shortreal property stores binary32.
    `check("constructor assignment", c.s, 64'h3fb99999a0000000)
    // An inherited shortreal property behaves the same way.
    `check("inherited shortreal property", c.inherited_short,
           64'h3fb99999a0000000)
    // A real property in the same class keeps the binary64 value.
    `check("inherited real property", c.inherited_real,
           64'h3fb999999999999a)

    // An external assignment stores binary32 as well.
    c.s = 0.1;
    `check("external assignment", c.s, 64'h3fb99999a0000000)
    // A compound assignment rounds the stored value.
    c.s += 1.0;
    `check("compound assignment", c.s, 64'h3ff19999a0000000)

    // 2**24 + 1 is not representable in binary32; it rounds to 2**24.
    c.s = 16777217.0;
    `check("round at 2**24", c.s, 64'h4170000000000000)
    // A finite double beyond the binary32 range becomes infinity.
    c.s = 1.0e300;
    `check("positive overflow", c.s, 64'h7ff0000000000000)
    c.s = -1.0e300;
    `check("negative overflow", c.s, 64'hfff0000000000000)
    // The real property is unaffected by the shortreal rounding.
    c.d = 1.0e300;
    `check("real property keeps binary64", c.d, 64'h7e37e43c8800759c)

    // One static shortreal property is shared by every object.
    C.ss = 0.1;
    `check("static property, second object", c2.ss, 64'h3fb99999a0000000)

    if (!failed)
      $display("PASSED");
  end

endmodule
