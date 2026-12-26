// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined for
// a real value. A real argument must take the normal incompatible-value
// warning path, not abort vvp or print an unsupported-format error.
module issue4625_real_strength_format;
  real r = 1.5;
  localparam real R = 2.5;
  real ra[2] = '{3.5, 4.5};

  initial begin
    $display("var=[%v]", r);
    $display("lit=[%v]", 1.5);
    $display("param=[%v]", R);
    $display("elem=[%v]", ra[0]);
    $write("[%v]", r);
    $display;
  end
endmodule
