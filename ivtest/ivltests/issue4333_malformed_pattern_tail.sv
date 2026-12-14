// IEEE 1800-2017/2023 12.4 and 12.6.3: an &&& clause chain that stops right
// after &&& is malformed. The &&& form itself is supported, so the compiler
// must report a syntax error, not an "unsupported feature" message, and keep
// parsing the rest of the file.
module issue4333_malformed_pattern_tail;
  int subject, result;

  initial begin
    subject = 4;
    result = (subject matches .a &&&) ? 1 : 0;

    if (subject matches 4)
      result = 2;
    $display("result=%0d", result);
  end
endmodule
