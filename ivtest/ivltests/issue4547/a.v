// IEEE 1800-2017/2023 33.2.1: the 8-bit bus interface in library a.
interface bus;
  logic [7:0] d;
  modport mp(input d);
endinterface
