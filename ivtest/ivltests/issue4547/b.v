// IEEE 1800-2017/2023 33.2.1: the 16-bit bus interface in library b.
interface bus;
  logic [15:0] d;
  modport mp(input d);
endinterface
