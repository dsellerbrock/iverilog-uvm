module bus;
  logic [15:0] data;
  initial $display("B-BUS");
endmodule
module probe #(parameter int P = 0);
  initial $display("PROBE-B P=%0d", P);
endmodule
