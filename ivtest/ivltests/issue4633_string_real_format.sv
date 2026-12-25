// IEEE 1800-2017/2023 21.2.1.2: %e, %f and %g are formats for real
// values and are not defined for a string. Variable, literal and
// parameter cases must take the normal incompatible-value warning path.
module issue4633_string_real_format;
  string s = "abc";
  localparam string S = "def";
  parameter string P = "ghi";

  initial begin
    $display("var=[%e]", s);
    $display("lit=[%e]", "abc");
    $display("param=[%e]", S);
    $display("varf=[%f]", s);
    $display("litf=[%f]", "abc");
    $display("paramf=[%f]", P);
    $display("varg=[%g]", s);
    $display("litg=[%g]", "abc");
    $display("paramg=[%g]", P);
    $write("[%f]", "abc");
    $display;
  end
endmodule
