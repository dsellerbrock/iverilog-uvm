// IEEE 1800-2017/2023 21.2.1.2: %o prints the unsigned octal value.
// A string constant is a packed sequence of bytes, so its %o output
// must match the octal value of an equivalent integral of the same width.
module issue4634_string_octal_format;
  localparam string S = "abc";
  parameter string P = "ab";

  initial begin
    $display("lit=[%o]", "abc");
    $display("param=[%o]", S);
    $display("param2=[%o]", P);
    $write("[%o]", "a");
    $display;
  end
endmodule
