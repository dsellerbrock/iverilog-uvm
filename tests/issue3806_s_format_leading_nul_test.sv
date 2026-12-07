// IEEE 1800-2017 §21.2.1.8 and 1800-2023 §21.2.1.7 omit leading NULs in %s.
// In both editions §11.10.3 equates an empty string literal with ASCII NUL.

module issue3806_s_format_leading_nul_test;

  localparam P = "";
  localparam string FOLDED = $sformatf("[%s][%4s][%s]", "", "\0ab", "\0\0xy");
  localparam string FOLDED_ESCAPED = $sformatf("[%4s][%-4s]", "\0\\a", "\0\\a");

  integer fails = 0;

  task check(input string got, input string exp, input string what);
    if (got != exp) begin
      $display("FAIL(%0s): expected '%0s', got '%0s'", what, exp, got);
      fails = fails + 1;
    end
  endtask

  string s;
  reg [31:0] f = 0;
  byte bytes[2:0];

  initial begin
    check($sformatf("[%s]", ""), "[]", "empty literal");
    check($sformatf("[%s]", P), "[]", "empty localparam");
    check($sformatf("[%s%s]", "", "x"), "[x]", "empty then x");
    check($sformatf("[%s]", {"", "ab"}), "[ab]", "concat empty+ab");
    check($sformatf("[%s]", "\0ab"), "[ab]", "leading NUL literal");
    check($sformatf("[%s]", "\0\0xy"), "[xy]", "two leading NUL literals");
    check($sformatf("[%s]", "\0\0"), "[]", "all-NUL literal");
    check($sformatf("[%s]", "\0 ab"), "[ ab]", "preserve a leading space");
    check($sformatf("[%S]", "\0ab"), "[ab]", "uppercase conversion");
    check(FOLDED, "[][  ab][xy]", "constant $sformatf");
    check(FOLDED_ESCAPED, "[  \\a][\\a  ]", "constant width counts rendered bytes");
    s = $sformatf("[%s]", "");
    check(s, "[]", "sformatf result");
    check($sformatf("len=%0d", s.len()), "len=2", "sformatf length");
    check($sformatf("[%s]", f), "[]", "zero vector variable");
    check($sformatf("[%0s]", ""), "[]", "empty with %0s");
    check($sformatf("[%s]", "abc"), "[abc]", "nonempty literal");
    s = "ab";
    check($sformatf("[%s]", s), "[ab]", "string variable");
    s = "\0ab";
    check($sformatf("[%s]", s), "[ab]", "string variable leading NUL");
    check($sformatf("[%5s]", ""), "[     ]", "explicit width pads");
    check($sformatf("[%-5s]", "\0ab"), "[ab   ]", "explicit width left justifies");
    check($sformatf("[%5s]", "abc"), "[  abc]", "nonempty explicit width");
    bytes[2] = " ";
    bytes[1] = "a";
    bytes[0] = "b";
    check($sformatf("[%s]", bytes), "[ ab]", "byte array in declared order");
    check($sformatf("[%-5s]", bytes), "[ ab  ]", "byte array explicit width");
    if (fails == 0)
      $display("PASS");
    else
      $display("FAIL: %0d checks failed", fails);
  end

endmodule
