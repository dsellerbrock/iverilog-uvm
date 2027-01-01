interface bus;
  initial $display("A-IBUS");
endinterface
interface probe #(parameter int P = 0);
  initial $display("PROBE-A P=%0d", P);
endinterface
