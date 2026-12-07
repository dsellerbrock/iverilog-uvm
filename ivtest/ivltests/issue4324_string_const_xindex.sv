// IEEE 1800-2017/2023 6.16: Str[index] is semantically Str.getc(index),
// whose formal is a signed 32-bit 2-state int. A constant index must
// therefore convert X/Z bits to zero exactly like a run-time index does.
module issue4324_string_const_xindex;
  string s;
  string a[1];

  task automatic expect_a(input string label, input logic [7:0] got);
    if (got !== 8'h61)
      $fatal(1, "%s: expected 8'h61, got 8'h%02h", label, got);
  endtask

  initial begin
    s = "abc";
    a[0] = "abc";

    expect_a("constant X index", s[1'bx]);
    expect_a("constant Z index", s[1'bz]);
    expect_a("array constant X index", a[0][1'bx]);

    // An X nibble converts to zero: 32'h0000_002x is the 32-bit int 32,
    // which is out of range for "abc" and reads 0, exactly like getc.
    if (s[32'h0000_002x] !== s.getc(32'h0000_002x))
      $fatal(1, "mixed X index disagrees with getc: 8'h%02h vs 8'h%02h",
             s[32'h0000_002x], s.getc(32'h0000_002x));

    // Conversion to the 32-bit int formal keeps the low bits.
    if (s[66'h2_0000_0002] !== 8'h63)
      $fatal(1, "wide index: expected 8'h63, got 8'h%02h",
             s[66'h2_0000_0002]);

    // Constant, run-time and getc reads agree with each other.
    if (s[1'bx] !== s.getc(1'bx) || s[1'bx] !== s.getc(32'h0))
      $fatal(1, "constant X index disagrees with getc");

    $display("PASS constant X/Z string index matches getc");
  end
endmodule
