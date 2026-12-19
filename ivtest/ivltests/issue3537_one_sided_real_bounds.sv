// IEEE 1800-2023 18.5: real constraints with one missing bound must be
// solvable with a finite value in the constrained half-line.
class positive_real;
  rand real v;
  constraint c { v > 0.0; }
endclass

class negative_real;
  rand real v;
  constraint c { v < 0.0; }
endclass

class nonnegative_real;
  rand real v;
  constraint c { v >= 0.0; }
endclass

class nonpositive_real;
  rand real v;
  constraint c { v <= 0.0; }
endclass

class inside_upper_real;
  rand real v;
  constraint c { v inside {[1.0:$]}; }
endclass

class coupled_real;
  rand real a, b;
  constraint c { a >= 1.0; a <= 2.0; b > a; b < 3.0; }
endclass

module issue3537_one_sided_real_bounds;
  positive_real pos;
  negative_real neg;
  nonnegative_real nonneg;
  nonpositive_real nonpos;
  inside_upper_real upper;
  coupled_real coupled;
  int failures = 0;

  initial begin
    pos = new;
    neg = new;
    nonneg = new;
    nonpos = new;
    upper = new;
    coupled = new;
    repeat (32) begin
      if (!pos.randomize() || !(pos.v > 0.0)) failures++;
      if (!neg.randomize() || !(neg.v < 0.0)) failures++;
      if (!nonneg.randomize() || !(nonneg.v >= 0.0)) failures++;
      if (!nonpos.randomize() || !(nonpos.v <= 0.0)) failures++;
      if (!upper.randomize() || !(upper.v >= 1.0)) failures++;
      if (!coupled.randomize()
          || !(coupled.a >= 1.0 && coupled.a <= 2.0
               && coupled.b > coupled.a && coupled.b < 3.0))
        failures++;
    end
    if (failures == 0)
      $display("PASS");
    else
      $display("FAIL: %0d", failures);
  end
endmodule
