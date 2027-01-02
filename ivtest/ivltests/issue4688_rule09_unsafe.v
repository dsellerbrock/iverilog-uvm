module t; task automatic w(ref int s); fork begin #1 $display("ok %0d", s); end join_any endtask
  int k = 4; initial w(k); endmodule
