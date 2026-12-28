// ISSUE #4030/#4031: a rand queue or dynamic array beside another operand in
// a unique group solves its active elements and shares uniqueness with the
// scalar leaves (IEEE 1800-2017 18.5.5 / 1800-2023 18.5.4).
class mixed_rand_c;
  rand logic [3:0] a;
  rand logic [3:0] q[$];
  constraint u { q.size() inside {[0:2]}; unique {a, q}; }
endclass

module issue4030_unique_rand_mixed;
  mixed_rand_c c = new;
  int errors = 0;
  initial begin
    repeat (40) begin
      if (!c.randomize()) begin
        $display("FAIL: mixed rand group rejected");
        errors++;
      end
      if (c.q.size() > 2) begin
        $display("FAIL: queue size outside constraint");
        errors++;
      end
      foreach (c.q[i]) if (c.a == c.q[i]) begin
        $display("FAIL: scalar collides with queue element");
        errors++;
      end
    end
    if (errors == 0) $display("PASSED");
    else $display("FAILED: %0d errors", errors);
  end
endmodule
