module bus;
  initial $display("B-BUS");
endmodule
module probe;
  initial $display("PROBE-B");
endmodule
module top;
  bus ub();
  bind bus probe p();
endmodule
