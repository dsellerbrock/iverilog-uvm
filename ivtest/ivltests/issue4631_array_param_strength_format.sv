// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined
// for an array parameter. Each array parameter must take the normal
// incompatible-value warning path, with no vvp error on stderr.
module issue4631_array_param_strength_format;
  localparam int A[2] = '{1, 2};
  parameter int P[2] = '{3, 4};
  localparam byte B[2] = '{5, 6};
  localparam real R[2] = '{1.5, 2.5};
  localparam string S[2] = '{"aa", "bb"};

  initial begin
    $display("int=[%v]", A);
    $display("param=[%v]", P);
    $display("byte=[%v]", B);
    $display("real=[%v]", R);
    $display("string=[%v]", S);
    $write("[%v]", A);
    $display;
  end
endmodule
