// IEEE 1800-2023 §18.5.1/§18.8: an implicit constraint prototype with no
// external constraint block is an empty constraint block, so
// constraint_mode() shall address it.  Pre-fix: constraint_mode() on a
// bodiless prototype was a compile error.
class C;
  rand bit [3:0] x;
  constraint p3;
endclass

module bodiless_constraint_prototype_test;
  initial begin
    C c;
    c = new;

    // Default: enabled (empty constraint).
    if (c.p3.constraint_mode() !== 1) begin
      $display("FAIL: bodiless prototype queried as disabled by default");
      $fatal(1);
    end

    // Disable, then re-enable.
    c.p3.constraint_mode(0);
    if (c.p3.constraint_mode() !== 0) begin
      $display("FAIL: disabled bodiless prototype queried as enabled");
      $fatal(1);
    end
    c.p3.constraint_mode(1);
    if (c.p3.constraint_mode() !== 1) begin
      $display("FAIL: re-enabled bodiless prototype queried as disabled");
      $fatal(1);
    end

    // An empty constraint constrains nothing: randomize() always succeeds.
    if (!c.randomize()) begin
      $display("FAIL: randomize() failed with enabled bodiless prototype");
      $fatal(1);
    end

    $display("PASS: bodiless constraint prototype constraint_mode()");
  end
endmodule
