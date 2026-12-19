// IEEE 1800-2017/2023 37.51/37.53: sequence declaration formals are
// exposed through the vpiSeqFormalDecl iterator in declaration order.
module top;
  logic clk = 0; logic a = 0;
  sequence sq(x, y = 1'b1); x && y; endsequence
  assert property (@(posedge clk) sq(a));
  initial #1 $finish;
endmodule
