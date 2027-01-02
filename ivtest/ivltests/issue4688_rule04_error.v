module t; logic clk = 0; always #1 clk = ~clk;
  A: assert property (@(posedge clk) st == 1 |-> 1'b1);
  typedef enum logic {I, M} st_e; st_e st = M;
  initial #5 begin $display("ok"); $finish; end endmodule
