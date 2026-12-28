// IEEE 1800-2023 6.12, 11.3.1, 11.4.3, 11.4.13, 18.3, 18.4, 18.4.1 and
// 18.6.3: an active real product inside constraint uses the rounded binary64
// product, samples uniformly over the legal numeric interval, and rolls back
// bitwise when no legal value exists.
class scaled_product;
  rand real a;
  constraint c { a * 2.0 inside {[2.0:4.0]}; }
endclass

class commuted_product;
  rand real a;
  constraint c { 1.0 * a inside {[0.0:2.0]}; }
endclass

class negative_clip;
  rand real a;
  constraint c {
    -2.0 * a inside {[-4.0:-2.0]};
    a <= 1.75;
    soft a >= 1.25;
  }
endclass

class subnormal_zero;
  rand real a;
  constraint c {
    a > 0.0;
    a * 0.5 inside {[0.0:0.0]};
  }
endclass

class empty_product;
  rand real a;
  constraint c {
    a > 0.0;
    a * 1.0e308 inside {[0.0:0.0]};
  }
endclass

class conflicting_product;
  rand real a;
  constraint c {
    a * 2.0 inside {[2.0:4.0]};
    a > 3.0;
  }
endclass

module issue4364_real_product_sampling;
  scaled_product scaled;
  commuted_product commuted;
  negative_clip negative;
  subnormal_zero subnormal;
  empty_product empty;
  conflicting_product conflicting;
  int failures = 0;
  int lower_half = 0;
  int upper_half = 0;
  bit [63:0] saved_bits;
  bit [63:0] restored_bits;

  initial begin
    scaled = new;
    repeat (16) begin
      if (!scaled.randomize()
          || !(scaled.a >= 1.0 && scaled.a <= 2.0)
          || !(scaled.a * 2.0 >= 2.0 && scaled.a * 2.0 <= 4.0))
        failures++;
    end

    commuted = new;
    repeat (256) begin
      if (!commuted.randomize()
          || !(commuted.a >= 0.0 && commuted.a <= 2.0)
          || !(commuted.a * 1.0 >= 0.0 && commuted.a * 1.0 <= 2.0))
        failures++;
      else if (commuted.a < 1.0)
        lower_half++;
      else
        upper_half++;
    end
    if (lower_half < 96 || upper_half < 96)
      failures++;

    negative = new;
    repeat (32) begin
      if (!negative.randomize()
          || !(negative.a >= 1.25 && negative.a <= 1.75)
          || !(-2.0 * negative.a >= -4.0
               && -2.0 * negative.a <= -2.0))
        failures++;
    end

    subnormal = new;
    repeat (8) begin
      if (!subnormal.randomize()
          || $realtobits(subnormal.a) !== 64'h0000000000000001)
        failures++;
    end

    empty = new;
    empty.a = 3.25;
    saved_bits = $realtobits(empty.a);
    if (empty.randomize())
      failures++;
    restored_bits = $realtobits(empty.a);
    if (restored_bits !== saved_bits)
      failures++;

    conflicting = new;
    conflicting.a = -0.0;
    saved_bits = $realtobits(conflicting.a);
    if (conflicting.randomize())
      failures++;
    restored_bits = $realtobits(conflicting.a);
    if (restored_bits !== saved_bits)
      failures++;

    if (failures == 0)
      $display("PASS");
    else
      $display("FAIL: %0d", failures);
  end
endmodule
