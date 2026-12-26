// IEEE 1800-2017/2023 21.2.1.2: %u and %z are unformatted data formats
// for integral values and are not defined for a real value. Each real
// case must take the normal incompatible-value warning path.
module issue4632_real_vector_format;
  real r = 1.5;
  localparam real R = 2.5;
  real ra[2] = '{3.5, 4.5};

  initial begin
    $display("var=[%u]", r);
    $display("lit=[%u]", 1.5);
    $display("param=[%u]", R);
    $display("elem=[%u]", ra[0]);
    $display("varz=[%z]", r);
    $display("litz=[%z]", 1.5);
    $display("paramz=[%z]", R);
    $display("elemz=[%z]", ra[0]);
    $write("[%u]", r);
    $display;
  end
endmodule
