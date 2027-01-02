module t; logic [3:0] v = 0; initial begin force v[1] = 1; #1 $display("ok %b", v); release v[1]; end endmodule
