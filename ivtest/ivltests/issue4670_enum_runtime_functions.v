module issue4670_enum_runtime_functions;
  typedef enum logic [1:0] {A, B} st_e;
  st_e s = A;
  wire st_e n = A;
  initial begin
    if ($isunknown(s) || $countones(s) != 0 || $onehot(s) != 0
        || $onehot0(s) != 1 || $countbits(s, 1'b1) != 0)
      $fatal(1, "bad enum s");
    if ($isunknown(n) || $countones(n) != 0 || $onehot(n) != 0
        || $onehot0(n) != 1 || $countbits(n, 1'b1) != 0)
      $fatal(1, "bad enum n");
    $display("ok");
    $display("PASSED");
  end
endmodule
