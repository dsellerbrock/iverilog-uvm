// IEEE 1800-2017/2023 21.2.1.2 and 21.2.1.8: %s takes a string or an
// integral/byte-array value. A real argument is incompatible and must follow
// the normal warning path, not print raw bytes or abort vvp.
module issue4624_real_string_format;
  real r = 1.5;
  localparam real R = 2.5;
  real ra[2] = '{3.5, 4.5};

  initial begin
    $display("var=[%s]", r);
    $display("lit=[%s]", 1.5);
    $display("param=[%s]", R);
    $display("elem=[%s]", ra[0]);
    $write("[%s]", r);
    $display;
  end
endmodule
