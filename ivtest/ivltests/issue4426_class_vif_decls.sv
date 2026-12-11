// IEEE 1800-2017/2023 37.30 detail 11 and 37.32 detail 11: a concrete class
// typespec exposes its declared virtual-interface member slots before any
// object exists. The probe checks membership, names, fixed-array indices,
// interface/modport typespec identity, stable handles, and that a lexical
// class definition has no dedicated virtual-interface iterator.
interface vif_t;
  logic a;
  modport master(input a);
endinterface

class C;
  virtual vif_t vif;       // nonstatic scalar
  static virtual vif_t svif;
  int x;                   // ordinary property
  virtual vif_t arr[2:3];  // fixed array with nonzero indices
  function new(); endfunction
endclass

class M;
  virtual vif_t.master mp_vif;
  function new(); endfunction
endclass

class P #(int N);
  virtual vif_t arr[N:N+1];
  function new(); endfunction
endclass

class Empty;
endclass

module top;
  C c;
  M m;
  P#(2) p2;
  P#(5) p5;
  Empty e;
  vif_t i();
  initial begin
    c = new;
    m = new;
    c.vif = i;
    #1 c.vif = null;
    #1 $finish(0);
  end
endmodule
