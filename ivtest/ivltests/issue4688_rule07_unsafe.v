module t; function automatic int f(input int x, output int y); y = x; return x + 1; endfunction
  task automatic go(output int y); int n = f(3, y); $display("ok %0d %0d", n, y); endtask
  int z; initial go(z); endmodule
