// IEEE 1800-2017/2023 11.4.11: a constant condition still requires both
// direct fixed-array arm types to be compatible with the destination.
module issue3832_procedural_array_conditional_dead_fail;
  int D[0:1];
  int A[0:1] = '{1, 5};
  int Bad[0:2] = '{2, 3, 4};

  initial begin
    D = 1'b1 ? A : Bad;
    D = 1'b0 ? Bad : A;
  end
endmodule
