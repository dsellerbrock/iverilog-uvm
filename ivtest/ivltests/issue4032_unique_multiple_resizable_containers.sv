// ISSUE #4032 regression: mixed integral uniqueness across multiple active
// resizable class containers under IEEE 1800-2017 18.4/18.5.5/18.5.10 and
// IEEE 1800-2023 18.4/18.5.4/18.5.9. Size tuples come from the size formula,
// each expanded tuple is proved with a noncommitting hard probe, and a legal
// unordered choice weights each tuple by its number of legal completions.
class split_c;
  rand bit q[$];
  rand bit d[];
  constraint c {
    q.size() + d.size() inside {2, 3};
    unique {q, d};
  }
endclass

class bounded_c;
  rand bit q[$:1];
  rand bit d[];
  constraint c {
    q.size() + d.size() inside {2, 3};
    unique {q, d};
  }
endclass

class frozen_c;
  rand bit q[$];
  rand bit d[];
  constraint c {
    q.size() + d.size() inside {2, 3};
    unique {q, d};
  }
endclass

class collision_c;
  rand bit q[$];
  rand bit d[];
  constraint c {
    q.size() == 1;
    d.size() == 1;
    q[0] == d[0];
    unique {q, d};
  }
endclass

module issue4032_unique_multiple_resizable_containers;
  split_c s = new;
  bounded_c b = new;
  frozen_c f = new;
  collision_c col = new;
  int errors = 0;
  bit seen02 = 0, seen11 = 0, seen20 = 0;
  bit bseen02 = 0, bseen11 = 0, bseen20 = 0;

  task automatic check_group(input bit qv[$], input bit dv[]);
    foreach (qv[i]) begin
      foreach (qv[j]) if (i < j && qv[i] == qv[j]) begin
        $display("FAIL: duplicate inside queue %p", qv);
        errors++;
      end
      foreach (dv[j]) if (qv[i] == dv[j]) begin
        $display("FAIL: duplicate across containers q=%p d=%p", qv, dv);
        errors++;
      end
    end
    foreach (dv[i]) foreach (dv[j]) if (i < j && dv[i] == dv[j]) begin
      $display("FAIL: duplicate inside dynamic array %p", dv);
      errors++;
    end
  endtask

  initial begin
    int total;

    // All three feasible size splits of total 2 must occur under a fixed seed;
    // total 3 is infeasible for bit leaves in a unique group and never occurs.
    s.srandom(32'h4032_0001);
    repeat (48) begin
      if (!s.randomize()) begin
        $display("FAIL: split randomization rejected");
        errors++;
      end else begin
        total = s.q.size() + s.d.size();
        if (total != 2) begin
          $display("FAIL: feasible total was %0d", total);
          errors++;
        end
        if (s.q.size() == 0 && s.d.size() == 2) seen02 = 1;
        if (s.q.size() == 1 && s.d.size() == 1) seen11 = 1;
        if (s.q.size() == 2 && s.d.size() == 0) seen20 = 1;
        check_group(s.q, s.d);
      end
    end
    if (!seen02 || !seen11 || !seen20) begin
      $display("FAIL: size splits missing zero-two=%0b one-one=%0b two-zero=%0b",
               seen02, seen11, seen20);
      errors++;
    end

    // Forcing only total size 3 must fail and restore both containers.
    s.q = '{1'b1, 1'b0};
    s.d = new[2];
    s.d[0] = 1'b0;
    s.d[1] = 1'b1;
    if (s.randomize() with { q.size() + d.size() == 3; }) begin
      $display("FAIL: forced infeasible total size 3 accepted");
      errors++;
    end
    if (s.q.size() != 2 || s.q[0] !== 1'b1 || s.q[1] !== 1'b0
        || s.d.size() != 2 || s.d[0] !== 1'b0 || s.d[1] !== 1'b1) begin
      $display("FAIL: failed total 3 changed state q=%p d=%p", s.q, s.d);
      errors++;
    end

    // Bounded queue: the declared bound [$:1] allows at most two elements.
    b.srandom(32'h4032_0002);
    repeat (32) begin
      if (!b.randomize()) begin
        $display("FAIL: bounded queue randomization rejected");
        errors++;
      end else begin
        if (b.q.size() > 2) begin
          $display("FAIL: bounded queue size %0d", b.q.size());
          errors++;
        end
        if (b.q.size() + b.d.size() != 2) begin
          $display("FAIL: bounded group total %0d", b.q.size() + b.d.size());
          errors++;
        end
        if (b.q.size() == 0 && b.d.size() == 2) bseen02 = 1;
        if (b.q.size() == 1 && b.d.size() == 1) bseen11 = 1;
        if (b.q.size() == 2 && b.d.size() == 0) bseen20 = 1;
        check_group(b.q, b.d);
      end
    end
    if (!bseen02 || !bseen11 || !bseen20) begin
      $display("FAIL: bounded splits missing zero-two=%0b one-one=%0b two-zero=%0b",
               bseen02, bseen11, bseen20);
      errors++;
    end

    // One frozen container contributes fixed live leaves; for two bits {1,0}
    // no active element remains legal, so the dynamic array must stay empty.
    f.q = '{1'b1, 1'b0};
    f.q.rand_mode(0);
    f.srandom(32'h4032_0003);
    repeat (10) begin
      if (!f.randomize()) begin
        $display("FAIL: frozen queue randomization rejected");
        errors++;
      end else if (f.q.size() != 2 || f.q[0] !== 1'b1 || f.q[1] !== 1'b0
                   || f.d.size() != 0) begin
        $display("FAIL: frozen queue state q=%p d=%p", f.q, f.d);
        errors++;
      end
    end

    // Cross-container duplicate constraints make the fixed size pair infeasible.
    col.srandom(32'h4032_0004);
    if (col.randomize()) begin
      $display("FAIL: cross-container duplicate accepted");
      errors++;
    end

    if (errors == 0) $display("PASSED");
    else $display("FAILED: %0d errors", errors);
  end
endmodule
