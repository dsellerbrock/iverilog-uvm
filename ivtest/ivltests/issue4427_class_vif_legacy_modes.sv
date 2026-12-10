// IEEE 1800-2017/2023 36.12.1-36.12.2, Table 36-10 rows 8-9: a class
// definition and a concrete class typespec describe their declared
// virtual-interface members as reference objects in the 1800-2005 and
// 1800-2009 compatibility modes.
interface vif_t;
  logic a;
  modport master(input a);
endinterface

class C;
  virtual vif_t vif;
  static virtual vif_t svif;
  int x;
  virtual vif_t arr[2:3];
  function new(); endfunction
endclass

class Empty;
endclass

module top;
  C c;
  Empty e;
  vif_t i();
  initial c = new;
  initial begin
    #1 $finish(0);
  end
endmodule
