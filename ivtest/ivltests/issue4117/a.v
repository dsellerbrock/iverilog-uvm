module bus;
  initial $display("A-BUS");
endmodule
module probe #(parameter int P = 0);
  initial $display("PROBE-A P=%0d", P);
endmodule
