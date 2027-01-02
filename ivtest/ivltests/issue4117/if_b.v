interface bus;
  logic [15:0] data;
  initial $display("B-IBUS");
endinterface
interface probe #(parameter int P = 0);
  initial $display("PROBE-B P=%0d", P);
endinterface
