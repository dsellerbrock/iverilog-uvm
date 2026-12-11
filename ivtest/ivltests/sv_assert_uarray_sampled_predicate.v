// IEEE 1800-2017/2023 16.9.3: a sampled predicate over a whole fixed
// unpacked array must compile in both editions. The assertion-registration
// block that reports a failing predicate must not re-elaborate the raw
// aggregate comparison without its sampled-array lowering (#4490).

module uarray_predicate #(
  parameter int N = 2
) (
  input logic clk,
  input logic [7:0] lhs [N],
  input logic [7:0] rhs [N]
);
  int failures;

  Equal_A: assert property (@(posedge clk) lhs == $past(rhs))
    else failures++;
  Stable_A: assert property (@(posedge clk) $stable(lhs))
    else failures++;
  NotChanged_A: assert property (@(posedge clk) !$changed(lhs))
    else failures++;
endmodule

module sv_assert_uarray_sampled_predicate;
  logic clk = 0;
  logic [7:0] lhs1 [1], rhs1 [1];
  logic [7:0] lhs3 [3], rhs3 [3];
  int errors;

  uarray_predicate #(.N(1)) u1 (.clk, .lhs(lhs1), .rhs(rhs1));
  uarray_predicate #(.N(3)) u3 (.clk, .lhs(lhs3), .rhs(rhs3));

  initial begin
    lhs1 = '{default: 8'h00};
    rhs1 = '{default: 8'h00};
    lhs3 = '{default: 8'h00};
    rhs3 = '{default: 8'h00};
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #1;
    if (u1.failures != 0 || u3.failures != 0) begin
      $display("FAILED u1=%0d u3=%0d", u1.failures, u3.failures);
      errors++;
    end
    if (errors == 0)
      $display("PASSED");
  end
endmodule
