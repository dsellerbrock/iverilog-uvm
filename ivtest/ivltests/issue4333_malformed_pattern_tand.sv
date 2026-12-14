// IEEE 1800-2017/2023 12.4 and 12.6.3: an &&& clause chain that ends after
// the final &&& is malformed. The pattern scopes opened by the clauses must
// be closed by error recovery so the compiler reports a syntax error and
// keeps parsing the rest of the file.
module issue4333_malformed_pattern_tand;
  int subject, other, result;

  initial begin
    subject = 5;
    other = 6;
    if (subject matches .a &&& other matches .b &&&)
      result = 1;

    if (subject matches 5)
      result = 2;
    $display("result=%0d", result);
  end
endmodule
