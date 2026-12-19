// IEEE 1800-2017/2023 16.8, 37.51/37.53: sequence formal handles keep
// declaration order, local input directions, and per-instance identity.
module inst;
  sequence sq(logic [3:0] zeta, local input logic [3:0] alpha, beta,
              untyped gamma, sequence delta, event epsilon);
    zeta && alpha;
  endsequence
  sequence empty_sq;
    1'b1;
  endsequence
endmodule

module top;
  inst u0();
  inst u1();
  generate
    if (1) begin : g
      sequence sq(x);
        x;
      endsequence
    end
  endgenerate
  initial #1 $finish;
endmodule
