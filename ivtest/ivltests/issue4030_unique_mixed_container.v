// ISSUE #4030 regression: a unique group that names one-dimensional integral
// state queues and dynamic arrays directly (IEEE 1800-2017 18.5.5 /
// 1800-2023 18.5.4). Every pair of live leaves participates, including pairs
// within one container and across containers; the group was rejected with a
// "sorry" before this change.
class mixed_c;
  rand logic [3:0] a, b;
  logic [3:0] q[$];
  logic [3:0] d[];
  constraint u { unique {a, b, q, d}; }
endclass

class guard_c;
  rand logic [3:0] a;
  logic [3:0] q[$];
  bit en = 0;
  constraint u { if (en) unique {a, q}; }
endclass

class xz_c;
  rand logic [3:0] a;
  logic [3:0] q[$];
  constraint u { unique {a, q}; }
endclass

class solo_c;
  logic [3:0] s[$];
  constraint u { unique {s}; }
endclass

module issue4030_unique_mixed_container;
  mixed_c m = new;
  guard_c g = new;
  xz_c x = new;
  solo_c s = new;
  int errors = 0;

  task automatic check_distinct;
    foreach (m.q[i]) begin
      if (m.a == m.q[i] || m.b == m.q[i]) begin
        $display("FAIL: scalar collides with queue element %0d", i);
        errors++;
      end
      foreach (m.d[j]) if (m.q[i] == m.d[j]) begin
        $display("FAIL: duplicate across the queue and the dynamic array");
        errors++;
      end
    end
    foreach (m.d[i]) if (m.a == m.d[i] || m.b == m.d[i]) begin
      $display("FAIL: scalar collides with dynamic-array element %0d", i);
      errors++;
    end
    if (m.a == m.b) begin
      $display("FAIL: scalars collide");
      errors++;
    end
  endtask

  initial begin
    // Empty containers are vacuously unique.
    if (!m.randomize()) begin
      $display("FAIL: empty containers rejected");
      errors++;
    end

    // Live state leaves across a queue and a dynamic array.
    m.q = '{4'h1, 4'h2};
    m.d = new[2];
    m.d[0] = 4'h3;
    m.d[1] = 4'h4;
    repeat (40) begin
      if (!m.randomize()) begin
        $display("FAIL: distinct mixed group rejected");
        errors++;
      end else check_distinct();
    end

    // A duplicate inside one container makes the group unsatisfiable.
    m.q = '{4'h5, 4'h5};
    if (m.randomize()) begin
      $display("FAIL: within-container duplicate accepted");
      errors++;
    end

    // A duplicate across the two containers makes the group unsatisfiable.
    m.q = '{4'h3};
    m.d = new[1];
    m.d[0] = 4'h3;
    if (m.randomize()) begin
      $display("FAIL: cross-container duplicate accepted");
      errors++;
    end

    // randomize(null) keeps the class constraints and re-reads mutated state.
    m.d = new[2];
    m.d[0] = 4'h6;
    m.d[1] = 4'h7;
    m.q = '{4'h8, 4'h9};
    if (!m.randomize()) begin
      $display("FAIL: priming randomize rejected");
      errors++;
    end
    repeat (20) begin
      if (!m.randomize(null)) begin
        $display("FAIL: randomize(null) over distinct state rejected");
        errors++;
      end else check_distinct();
    end
    m.q = '{4'ha, 4'ha};
    if (m.randomize(null)) begin
      $display("FAIL: randomize(null) accepted a mutated duplicate");
      errors++;
    end

    // Clearing a container restores vacuous uniqueness for it.
    m.d = new[0];
    m.q = '{4'hb, 4'hc};
    if (!m.randomize()) begin
      $display("FAIL: cleared dynamic array rejected");
      errors++;
    end else check_distinct();

    // A lone state container still requires its own elements to differ.
    s.s = '{4'h1, 4'h1};
    if (s.randomize(null)) begin
      $display("FAIL: lone queue duplicate accepted");
      errors++;
    end
    s.s = '{4'h1, 4'h2};
    if (!s.randomize(null)) begin
      $display("FAIL: lone distinct queue rejected");
      errors++;
    end

    // A disabled guarded group ignores an X state leaf.
    g.q = '{4'h1, 4'h2, 4'bxxxx};
    if (!g.randomize()) begin
      $display("FAIL: disabled guarded group evaluated an X leaf");
      errors++;
    end
    // The enabled guard evaluates the X leaf, which fails per ruling #2726.
    g.en = 1;
    if (g.randomize()) begin
      $display("FAIL: enabled guarded group accepted an X leaf");
      errors++;
    end

    // An evaluated X/Z state leaf fails the group unguarded.
    x.q = '{4'h1, 4'bxx01};
    if (x.randomize()) begin
      $display("FAIL: X/Z state leaf accepted");
      errors++;
    end

    if (errors == 0) $display("PASS");
    else $display("FAILED: %0d errors", errors);
  end
endmodule
