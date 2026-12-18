// IEEE 1800-2023 18.5: real arithmetic expressions in constraints must be
// solvable even when no direct bound on the random variable is recorded.
class scaled_real;
  rand real a;
  constraint c { a * 2.0 inside {[2.0:4.0]}; }
endclass

class negated_real;
  rand real a;
  constraint c { a * -2.0 inside {[-4.0:-2.0]}; }
endclass

module issue3538_real_arithmetic_constraint;
  scaled_real scaled;
  negated_real negated;
  int failures = 0;

  initial begin
    scaled = new;
    negated = new;
    repeat (32) begin
      if (!scaled.randomize()
          || !(scaled.a >= 1.0 && scaled.a <= 2.0))
        failures++;
      if (!negated.randomize()
          || !(negated.a >= 1.0 && negated.a <= 2.0))
        failures++;
    end
    if (failures == 0)
      $display("PASS");
    else
      $display("FAIL: %0d", failures);
  end
endmodule
