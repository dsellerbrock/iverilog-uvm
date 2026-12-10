// IEEE 1800-2017/2023 16.12.10: nexttime accepts a compound property_expr.
module sva_nested_property_test;
  bit clk = 0;
  bit a = 1;
  bit b = 0;
  integer failures = 0;

  always #5 clk = ~clk;

  assert property (@(posedge clk) nexttime (a |-> b))
    else failures++;

  initial begin
    // Attempts at 5, 15 and 25 evaluate the nested implication at 15,
    // 25 and 35 respectively. Each implication must fail once.
    #36;
    if (failures == 3)
      $display("PASS: nexttime evaluates its nested implication");
    else
      $fatal(1, "FAIL: expected 3 nested implication failures, got %0d", failures);
    $finish;
  end
endmodule
