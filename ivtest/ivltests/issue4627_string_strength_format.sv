// IEEE 1800-2017/2023 21.2.1.2: %v displays strength and is not defined
// for a string value. A string argument must take the normal
// incompatible-value warning path instead of aborting vvp.
module issue4627_string_strength_format;
  localparam string S = "abc";
  parameter string P = "xyz";
  string v = "qrs";

  initial begin
    $display("lit=[%v]", "abc");
    $display("param=[%v]", S);
    $display("pparam=[%v]", P);
    $display("var=[%v]", v);
    $write("[%v]", "abc");
    $display;
  end
endmodule
