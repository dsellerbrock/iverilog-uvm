// IEEE 1800-2017/2023 12.4, 12.6.2 and 12.6.3: a pattern-matching
// conditional expression opens a pattern scope while its predicate is
// parsed. A malformed true arm must report a syntax error. It must not
// abort the compiler, and the scope must be closed so later valid pattern
// syntax in the same file still parses.
module issue4333_malformed_pattern_ternary;
  int subject, result;

  initial begin
    subject = 3;
    result = 1 ? (subject matches .a ? : 0) : 0;

    if (subject matches .b)
      result = 2;
    $display("result=%0d", result);
  end
endmodule
