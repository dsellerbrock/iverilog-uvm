// IEEE 1800-2023 18.4/18.5.9: two ordered scalar rand real properties with
// unary interval bounds are sampled jointly by numeric area.
class ordered_real;
  rand real b, a;
  constraint c { b > a; b <= 3.0; a >= 1.0; a <= 2.0; }
endclass

class fixed_pair;
  rand real x, y;
  constraint c { x == 1.5; x < y; y <= 2.0; }
endclass

class one_ulp_pair;
  rand real x, y;
  constraint c { x == 1.0; x < y; y <= 1.0000000000000002; }
endclass

class impossible_pair;
  rand real a, b;
  constraint c { a >= 2.0; a <= 3.0; a < b; b <= 1.0; }
endclass

module issue4008_real_order_joint;
  ordered_real ordered;
  fixed_pair fixed;
  one_ulp_pair one_ulp;
  impossible_pair impossible;
  int failures = 0;
  int lt = 0;
  int ge2 = 0;
  int i;

  initial begin
    ordered = new;
    fixed = new;
    one_ulp = new;
    impossible = new;

    ordered.srandom(32'h123456);
    for (i = 0; i < 4096; i = i + 1) begin
      if (!ordered.randomize()) failures++;
      else if (!(ordered.a >= 1.0 && ordered.a <= 2.0
                 && ordered.a < ordered.b && ordered.b <= 3.0))
        failures++;
      if (ordered.a < 1.5) lt++;
      if (ordered.b >= 2.0) ge2++;
    end
    if (lt < 2246 || lt > 2532 || ge2 < 2587 || ge2 > 2873)
      failures++;

    repeat (64) begin
      if (!fixed.randomize()
          || fixed.x != 1.5 || !(fixed.x < fixed.y && fixed.y <= 2.0))
        failures++;
      if (!one_ulp.randomize()
          || one_ulp.x != 1.0
          || !(one_ulp.x < one_ulp.y
               && one_ulp.y <= 1.0000000000000002))
        failures++;
    end

    impossible.a = 1.25;
    impossible.b = 2.5;
    if (impossible.randomize() !== 0
        || impossible.a != 1.25 || impossible.b != 2.5)
      failures++;

    if (failures == 0)
      $display("PASS");
    else
      $display("FAIL: %0d lt=%0d ge2=%0d", failures, lt, ge2);
  end
endmodule
