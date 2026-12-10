module sva_compound_iff_implies_test;
  bit clk = 0, a = 0, b = 0;
  int iff_pass = 0, iff_fail = 0, implies_pass = 0, implies_fail = 0;
  int vacuous_iff = 0, vacuous_implies = 0;
  int delayed_iff = 0, delayed_implies = 0;
  int same_start_fail = 0, covered = 0, fully_vacuous_cover = 0;
  int associated = 0, failed = 0;
  int actual_pass = 0, false_pair = 0, vacuous_left = 0;
  bit rhs_now = 0;
  always #5 clk = ~clk;

  property holds;
    1'b1 |-> 1'b1;
  endproperty

  property fails;
    1'b1 |-> 1'b0;
  endproperty

  property identity(property operand);
    operand;
  endproperty

  assert property (@(posedge clk) (1'b1 |-> a) iff (1'b1 |-> b))
    iff_pass++; else iff_fail++;
  assert property (@(posedge clk) (1'b1 |-> a) implies (1'b1 |-> b))
    implies_pass++; else implies_fail++;
  // Both operands pass vacuously, as in the issue reproducer.
  assert property (@(posedge clk) (1'b0 |-> a) iff (1'b0 |-> b))
    vacuous_iff++; else failed++;
  assert property (@(posedge clk) (1'b0 |-> a) implies (1'b0 |-> b))
    vacuous_implies++; else failed++;

  // Both operands remain pending until the following clock tick.
  assert property (@(posedge clk) (1'b1 |=> 1'b1) iff (1'b1 |=> 1'b1))
    delayed_iff++; else failed++;
  assert property (@(posedge clk) (1'b1 |=> 1'b1) implies (1'b1 |=> 1'b1))
    delayed_implies++; else failed++;
  // The right property samples at the original attempt tick.
  assert property (@(posedge clk) (1'b1 |=> 1'b1) implies (1'b1 |-> rhs_now))
    else same_start_fail++;
  // iff binds more tightly than implies, and implies associates right.
  assert property (@(posedge clk) fails iff holds implies holds)
    associated++; else failed++;
  assert property (@(posedge clk) fails implies holds implies fails)
    associated++; else failed++;
  assert property (@(posedge clk) identity(1'b1 iff (1'b1 |-> 1'b1)))
    actual_pass++; else failed++;
  assert property (@(posedge clk) fails iff fails)
    false_pair++; else failed++;
  assert property (@(posedge clk) (1'b0 |-> a) implies holds)
    vacuous_left++; else failed++;

  cover property (@(posedge clk) (1'b0 |-> a) iff holds) covered++;
  cover property (@(posedge clk) (1'b0 |-> a) iff (1'b0 |-> b))
    fully_vacuous_cover++;

  initial begin
    #6;
    if (delayed_iff != 0 || delayed_implies != 0 || same_start_fail != 0) begin
      $display("FAIL delayed operands reported before completion");
      $fatal(1);
    end
    rhs_now = 1;
    #10;
    if (delayed_iff != 1 || delayed_implies != 1 || same_start_fail != 1) begin
      $display("FAIL delayed iff %0d implies %0d same-start failure %0d",
               delayed_iff, delayed_implies, same_start_fail);
      $fatal(1);
    end
  end
  initial begin
    repeat (4) begin
      @(posedge clk); #1;
      if (a) begin a = 0; b = 1; end
      else a = 1;
    end
    if (iff_pass != 2 || iff_fail != 2 ||
        implies_pass != 3 || implies_fail != 1 ||
        vacuous_iff != 4 || vacuous_implies != 4 ||
        associated != 8 || failed != 0 || covered != 4 ||
        fully_vacuous_cover != 0 || actual_pass != 4) begin
      $display("FAIL iff %0d/%0d implies %0d/%0d",
               iff_pass, iff_fail, implies_pass, implies_fail);
      $display("FAIL vacuous iff %0d implies %0d", vacuous_iff, vacuous_implies);
      $display("FAIL precedence passes %0d unexpected failures %0d cover %0d/%0d",
               associated, failed, covered, fully_vacuous_cover);
      $fatal(1);
    end
    $assertvacuousoff(0);
    @(posedge clk); #1;
    if (vacuous_iff != 4 || vacuous_implies != 4 || vacuous_left != 4 ||
        false_pair != 5 || failed != 0) begin
      $display("FAIL vacuity iff %0d implies %0d vacuous left %0d false pair %0d",
               vacuous_iff, vacuous_implies, vacuous_left, false_pair);
      $fatal(1);
    end
    $display("PASS compound iff and implies");
    $finish;
  end
endmodule
