// ISSUE #4031 regression: a rand queue or dynamic array beside scalars,
// fixed-array slices, state containers, or frozen containers in a unique
// group (IEEE 1800-2017 18.5.5 / 1800-2023 18.5.4). The container count is
// solved before its elements; disabled or non-rand containers contribute
// their live element values; every leaf in the group must differ.
class small_c;
  rand bit a;
  rand bit q[$];
  constraint c { q.size() inside {[0:2]}; unique {a, q}; }
endclass

class mix_c;
  rand bit [3:0] a;
  rand bit [3:0] q[$];
  rand bit [3:0] f[3];
  constraint c { q.size() inside {[0:2]}; unique {a, q, f[0:1]}; }
endclass

class frozen_c;
  rand bit [3:0] d[];
  bit [3:0] fq[$];
  constraint c { d.size() inside {[0:2]}; unique {d, fq}; }
endclass

class mode_c;
  rand bit a;
  rand bit q[$];
  constraint c { q.size() inside {[0:1]}; unique {a, q}; }
endclass

module issue4031_unique_mixed_rand_container;
  small_c s = new;
  mix_c m = new;
  frozen_c f = new;
  mode_c r = new;
  int errors = 0;
  bit seen0 = 0, seen1 = 0;

  task automatic check_small;
    if (s.q.size() != 0 && s.q.size() != 1) begin
      $display("FAIL: small queue size %0d", s.q.size());
      errors++;
    end
    if (s.q.size() == 0) seen0 = 1;
    if (s.q.size() == 1) begin
      seen1 = 1;
      if (s.a == s.q[0]) begin
        $display("FAIL: small scalar collides with queue element");
        errors++;
      end
    end
  endtask

  task automatic check_mix;
    bit [3:0] leaves[$];
    leaves.push_back(m.a);
    leaves.push_back(m.f[0]);
    leaves.push_back(m.f[1]);
    foreach (m.q[i]) leaves.push_back(m.q[i]);
    foreach (leaves[i]) foreach (leaves[j])
      if (i < j && leaves[i] == leaves[j]) begin
        $display("FAIL: mixed group duplicate %p", leaves);
        errors++;
      end
  endtask

  initial begin
    bit [3:0] saved_q[];
    bit saved_a;

    // Sizes 0 and 1 are both feasible and observed; size 2 is infeasible
    // because the 1-bit scalar and two 1-bit queue elements cannot all differ.
    repeat (80) begin
      if (!s.randomize()) begin
        $display("FAIL: small group rejected");
        errors++;
      end else check_small();
    end
    if (!seen0 || !seen1) begin
      $display("FAIL: small sizes not observed: zero=%0b one=%0b", seen0, seen1);
      errors++;
    end

    // Forcing the infeasible size must fail and restore the prior state.
    s.a = 1'b1;
    s.q = '{1'b0, 1'b1};
    if (s.randomize() with { q.size() == 2; }) begin
      $display("FAIL: forced infeasible size 2 accepted");
      errors++;
    end
    if (s.a !== 1'b1 || s.q.size() != 2 || s.q[0] !== 1'b0 || s.q[1] !== 1'b1) begin
      $display("FAIL: failed randomize changed state a=%b q=%p", s.a, s.q);
      errors++;
    end

    // Rand queue beside a scalar and a fixed-array slice.
    repeat (40) begin
      if (!m.randomize()) begin
        $display("FAIL: mixed queue/slice group rejected");
        errors++;
      end else check_mix();
    end

    // Rand dynamic array beside a non-rand state queue.
    f.fq = '{4'h3};
    repeat (30) begin
      if (!f.randomize()) begin
        $display("FAIL: dynamic array beside state queue rejected");
        errors++;
      end else begin
        foreach (f.d[i]) begin
          if (f.d[i] == 4'h3) begin
            $display("FAIL: dynamic element collides with state queue");
            errors++;
          end
          foreach (f.d[j]) if (i < j && f.d[i] == f.d[j]) begin
            $display("FAIL: dynamic elements collide");
            errors++;
          end
        end
      end
    end

    // Frozen queue via rand_mode(0): contributes live state only.
    r.q = '{1'b0};
    r.q.rand_mode(0);
    repeat (10) begin
      if (!r.randomize()) begin
        $display("FAIL: frozen queue group rejected");
        errors++;
      end else if (r.a !== 1'b1 || r.q.size() != 1 || r.q[0] !== 1'b0) begin
        $display("FAIL: frozen queue was solved or collided a=%b q=%p", r.a, r.q);
        errors++;
      end
    end

    // Explicit selection: selecting only the scalar freezes the queue.
    r.q.rand_mode(1);
    r.q = '{1'b0};
    repeat (10) begin
      if (!r.randomize(a)) begin
        $display("FAIL: explicit scalar selection rejected");
        errors++;
      end else if (r.a !== 1'b1 || r.q.size() != 1 || r.q[0] !== 1'b0) begin
        $display("FAIL: explicit scalar selection changed q or collided");
        errors++;
      end
    end

    // Explicit selection of only the queue freezes the scalar.
    r.a = 1'b0;
    r.q = '{1'b0};
    repeat (10) begin
      if (!r.randomize(q)) begin
        $display("FAIL: explicit queue selection rejected");
        errors++;
      end else if (r.a !== 1'b0 || r.q.size() > 1
                   || (r.q.size() == 1 && r.q[0] !== 1'b1)) begin
        $display("FAIL: explicit queue selection collided a=%b q=%p", r.a, r.q);
        errors++;
      end
    end

    if (errors == 0) $display("PASSED");
    else $display("FAILED: %0d errors", errors);
  end
endmodule
