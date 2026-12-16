// IEEE 1800-2009/2017/2023 Table 11-1 allows the case equality operators
// on any type except real and shortreal. A string never holds x or z, so
// === and !== compare like == and != and always produce a known result.
module issue4520_string_case_equality;
  string s;
  string t;

  task check(input string what, input bit got, input bit want);
    if (got !== want)
      $fatal(1, "%s: got %0d want %0d", what, got, want);
  endtask

  initial begin
    s = "abc";
    t = "abc";

    check("variable equal", s === t, 1'b1);
    check("variable differ", s === "abd", 1'b0);
    check("variable length", s === "abcd", 1'b0);
    check("literal equal", "abc" === "abc", 1'b1);
    check("literal differ", "abc" === "abd", 1'b0);
    check("inequality equal", s !== t, 1'b0);
    check("inequality differ", s !== "abd", 1'b1);
    check("empty equal", "" === "", 1'b1);
    check("empty differ", "" !== s, 1'b1);
    check("case sensitive", "abc" === "ABC", 1'b0);

    $display("PASSED");
  end
endmodule
