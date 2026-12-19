// IEEE 1800-2017/2023 7.6 and 11.4.11: per-dimension extents must match even
// when the total number of words is the same.
module issue3832_procedural_array_conditional_shape_fail;
  int D[0:3];
  int A[0:1][0:1] = '{'{1, 2}, '{3, 4}};
  int B[0:3] = '{1, 2, 3, 4};
  logic sel;

  initial begin
    sel = 1'bx;
    D = sel ? A : B;
  end
endmodule
