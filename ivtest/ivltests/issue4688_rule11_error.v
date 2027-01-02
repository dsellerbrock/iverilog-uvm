module t; logic a; always_comb a = 1'b0; always_comb a = 1'b1; initial #1 $display("ok"); endmodule
