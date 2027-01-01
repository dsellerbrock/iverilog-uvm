module bus;
  initial $display("A-BUS");
endmodule
module probe;
  initial $display("PROBE-A");
endmodule
module top;
  bus ub();
  bind bus probe p();
endmodule
