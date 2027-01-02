module t; bit a[string]; string l[] = '{"x","y"}; initial begin foreach (l[i]) a[i] = 0; $display("ok"); end endmodule
