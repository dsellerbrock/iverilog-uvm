// ISSUE #4033 regression: compare live real state queue, dynamic-array and
// scalar leaves numerically in grouped uniqueness (IEEE 1800-2023 18.5.4).
// The group stays under the enclosing constraint guard, treats +0.0 and -0.0
// as equal, and is vacuously true with fewer than two expanded members.
class mixed_real_state;
  real q[$];
  real d[];
  real s;
  constraint u { unique {q, d, s}; }
endclass

class guarded_real_state;
  real q[$];
  real d[];
  real s;
  bit en = 0;
  constraint u { if (en) unique {q, d, s}; }
endclass

class solo_real_state;
  real q[$];
  constraint u { unique {q}; }
endclass

module issue4033_unique_real_state;
  mixed_real_state m = new;
  guarded_real_state g = new;
  solo_real_state solo = new;
  int errors = 0;

  task automatic check(input bit got, input bit want, input string what);
    if (got !== want) begin
      $display("FAIL: %s got=%0b want=%0b", what, got, want);
      errors++;
    end
  endtask

  initial begin
    bit got;

    // Distinct fractional values in a queue, dynamic array and scalar.
    m.q = '{1.25, 2.5};
    m.d = new[2];
    m.d[0] = 1.5;
    m.d[1] = 2.25;
    m.s = 3.75;
    got = m.randomize(null);
    check(got, 1'b1, "distinct fractional group");

    // Mutating a fractional value creates a cross-container duplicate.
    m.d[1] = 1.25;
    got = m.randomize(null);
    check(got, 1'b0, "cross queue/array duplicate");
    m.d[1] = 2.5;
    got = m.randomize(null);
    check(got, 1'b0, "second cross queue/array duplicate");

    // Removing the duplicate restores feasibility.
    m.d[1] = 2.0;
    got = m.randomize(null);
    check(got, 1'b1, "cross duplicate removed");

    // A duplicate within one container is rejected.
    m.q = '{4.5, 4.5};
    m.d = new[1];
    m.d[0] = 1.5;
    m.s = 9.5;
    got = m.randomize(null);
    check(got, 1'b0, "within-queue duplicate");

    // A duplicate between a container leaf and a scalar peer is rejected.
    m.q = '{6.25};
    m.d = new[0];
    m.s = 6.25;
    got = m.randomize(null);
    check(got, 1'b0, "queue/scalar duplicate");

    // Opposite signed zeros are equal in a real uniqueness group.
    m.q = '{$bitstoreal(64'h0), $bitstoreal(64'h8000000000000000)};
    m.d = new[0];
    m.s = 1.0;
    if ($realtobits(m.q[1]) !== 64'h8000000000000000) begin
      $display("FAIL: negative zero was not stored");
      errors++;
    end
    got = m.randomize(null);
    check(got, 1'b0, "opposite signed zeros in queue");

    // Opposite signed zeros across a state container and a scalar peer.
    m.q = '{$bitstoreal(64'h0)};
    m.d = new[0];
    m.s = $bitstoreal(64'h8000000000000000);
    got = m.randomize(null);
    check(got, 1'b0, "opposite signed zeros queue/scalar");

    // A distinct negative zero is legal.
    m.q = '{$bitstoreal(64'h8000000000000000), 2.0};
    m.d = new[0];
    m.s = 1.0;
    got = m.randomize(null);
    check(got, 1'b1, "distinct signed zero");

    // Clearing both collections leaves only the scalar: fewer than two
    // expanded members is vacuously unique.
    m.q.delete();
    m.d = new[0];
    m.s = 2.25;
    got = m.randomize(null);
    check(got, 1'b1, "cleared containers vacuous");

    // One container cleared, one singleton and a distinct scalar peer.
    m.q.delete();
    m.d = new[1];
    m.d[0] = 1.5;
    m.s = 2.25;
    got = m.randomize(null);
    check(got, 1'b1, "singleton array and scalar distinct");
    m.d[0] = 2.25;
    got = m.randomize(null);
    check(got, 1'b0, "array/scalar duplicate after clear");

    // Standalone state container vacuity and duplicate checks.
    solo.q.delete();
    got = solo.randomize(null);
    check(got, 1'b1, "solo empty queue vacuous");
    solo.q = '{1.25};
    got = solo.randomize(null);
    check(got, 1'b1, "solo singleton queue vacuous");
    solo.q = '{1.25, 1.25};
    got = solo.randomize(null);
    check(got, 1'b0, "solo duplicate queue");
    solo.q = '{1.25, 2.5};
    got = solo.randomize(null);
    check(got, 1'b1, "solo distinct queue");

    // The enclosing parent guard skips the unique group when disabled and
    // evaluates it when enabled.
    g.q = '{1.5};
    g.d = new[1];
    g.d[0] = 1.5;
    g.s = 2.5;
    g.en = 0;
    got = g.randomize(null);
    check(got, 1'b1, "disabled guard ignores duplicate");
    g.en = 1;
    got = g.randomize(null);
    check(got, 1'b0, "enabled guard detects duplicate");
    g.d[0] = 2.0;
    g.s = 3.0;
    got = g.randomize(null);
    check(got, 1'b1, "enabled guard distinct");

    if (errors == 0) $display("PASSED");
    else $fatal(1, "FAILED: %0d errors", errors);
  end
endmodule
