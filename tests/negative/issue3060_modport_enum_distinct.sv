// IEEE 1800-2017/2023 6.19.3/25.10 companion to issue3060_test.sv:
// unifying the interface layout and instance-scope enums must NOT make
// two DISTINCT enum declarations assignment-compatible, even when they
// carry identical names and values. The negative suite runs -g2012.
// NEG-DIAG: Enumeration type mismatch in assignment.
interface bus;
  typedef enum {NO,YES} choice;
  choice q;
  modport rx(input q);
endinterface

interface alt_bus;
  typedef enum {NO,YES} choice;   // distinct declaration, same shape
  choice q;
  modport rx(input q);
endinterface

module reader(bus.rx p, alt_bus.rx r);
  typedef p.choice choice_t;
  choice_t tmp;
  initial begin
    #1;
    tmp = r.q;                 // error: enum from a different interface
  end
endmodule

module top;
  bus a();
  alt_bus b();
  reader r(a.rx, b.rx);
endmodule
