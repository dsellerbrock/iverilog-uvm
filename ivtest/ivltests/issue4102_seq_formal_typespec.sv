// IEEE 1800-2017/2023 16.8, 37.51/37.53: sequence formal handles expose
// their declared typespecs, with widths resolved per instance override.
module inst #(parameter int W = 8);
  sequence sq(logic signed [W-1:0] z, a, untyped x, int i,
              sequence s, event e);
    z && a;
  endsequence
endmodule

module top;
  inst #(.W(8)) u8();
  inst #(.W(16)) u16();
  initial #1 $finish;
endmodule
