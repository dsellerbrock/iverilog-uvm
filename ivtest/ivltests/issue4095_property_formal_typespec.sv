// IEEE 1800-2017 37.49 detail 3 / 37.23, 1800-2023 37.51 detail 3 /
// 37.25: property formals expose their declared typespecs, with widths
// resolved per instance override and without collapsing typedef names.
module inst #(parameter int W = 8);
  typedef logic signed [W-1:0] data_t;
  typedef enum logic [1:0] { E0, E1 } e_t;
  property p(logic signed [W-1:0] z, a, data_t t, untyped u,
             local input logic [3:0] l,
             logic signed [1:0][W-1:0] md,
             int i, string str, chandle ch, e_t e,
             property pr, sequence sq, event ev);
    z |-> t;
  endproperty
endmodule

module issue4095_property_formal_typespec;
  inst #(.W(8)) u8();
  inst #(.W(16)) u16();
  initial #1 $finish;
endmodule
