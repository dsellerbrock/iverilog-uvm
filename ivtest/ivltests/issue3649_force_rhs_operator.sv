// IEEE 1800-2017/2023 10.6: a force whose RHS is an operator expression
// follows its operands. `force y = x + 1` must keep tracking x.
module issue3649_force_rhs_operator;
  int y; int x = 10;
  logic [31:0] z; logic [31:0] w = 10;

  initial begin
    #1 force y = x + 1; force z = w + 1;
    #1 x = 20; w = 20;
    #1 if (y !== 21 || z !== 21)
         $fatal(1, "y=%0d z=%0d (expected 21 21)", y, z);
    $display("PASSED");
    $finish;
  end
endmodule
