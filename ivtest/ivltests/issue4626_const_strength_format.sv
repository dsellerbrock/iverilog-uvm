// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined
// for a constant value. A constant argument must take the normal
// incompatible-value warning path, with no vvp error on stderr.
module issue4626_const_strength_format;
  localparam [3:0] P = 4'h5;
  localparam integer Q = 5;

  initial begin
    $display("lit=[%v]", 1'b1);
    $display("xlit=[%v]", 1'bx);
    $display("param=[%v]", P);
    $display("intparam=[%v]", Q);
    $write("[%v]", 1'b1);
    $display;
  end
endmodule
