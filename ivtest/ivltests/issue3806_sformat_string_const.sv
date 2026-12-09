// IEEE 1800-2017 and 1800-2023 21.2.1.7: "leading zeros are never printed"
// for %s, and 11.4.12: an empty string literal is one NUL byte. A string
// constant therefore prints without field padding when no width is given,
// because its VPI string value already omits the leading zero bytes.
module issue3806_sformat_string_const;
  localparam P = "";
  string s;
  reg [31:0] f = 0;
  initial begin
    $display("g1 [%s]", "");
    $display("g7 [%s]", P);
    $display("ga [%s%s]", "", "x");
    $display("gc [%s]", {"", "ab"});
    $display("gd [%s]", "\0ab");
    s = $sformatf("[%s]", "");
    $display("gs %s len=%0d", s, s.len());
    $display("v1 [%s]", f);
    $display("z1 [%0s]", "");
    /* An explicit width still pads; only the default width changed. */
    $display("w1 [%5s]", "");
    $display("w2 [%3s]", "ab");
    $display("w3 [%-3s]", "ab");
    $display("s1 [%s]", "abc");
  end
endmodule
