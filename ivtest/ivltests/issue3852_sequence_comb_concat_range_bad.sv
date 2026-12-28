// IEEE 1800-2017/2023 16.7: ranged cycle-delay bounds are nonnegative and
// the upper bound is not less than the lower bound.
module top;
  bit clk = 0, a = 1, b = 1;
  assert property (@(posedge clk) (a and b) ##[3:2] b) else;
  assert property (@(posedge clk) (a and b) ##[-1:2] b) else;
  initial #10 $finish;
endmodule
