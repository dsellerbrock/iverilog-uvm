// IEEE 1800-2017/2023 11.11: every actual of a let form is constant, even
// when the body never reads that formal. A variable actual is an error.

module issue4362_let_cycle_delay_actual_fail;

  bit clk = 0, req, ack;
  int n = 1;
  let unused(int d = 1) = 3;

  default clocking cb @(posedge clk); endclocking
  a: assert property (req |-> ##(unused(n)) ack);

  initial #10 $finish;

endmodule
