// IEEE 1800-2017/2023 6.16.2: "Str" is any string expression, so the
// built-in string methods apply to a string literal receiver. Before this
// test the receiver was elaborated through the width overload, which built
// a padded vector and dropped the string type, so every method call on a
// literal was rejected with "No method named ..." (issue #4518).
module t;
  string s;
  int errors;
  initial begin
    s = "42";
    errors = 0;
    if ("43".len() !== 2) errors++;
    if ("43".getc(0) !== 8'd52) errors++;
    if ("ab".toupper() != "AB") errors++;
    if ("AB".tolower() != "ab") errors++;
    if ("42".atoi() !== 42) errors++;
    if ("ff".atohex() !== 255) errors++;
    if ("10".atobin() !== 2) errors++;
    if ("17".atooct() !== 15) errors++;
    if ("2.5".atoreal() != 2.5) errors++;
    if ("abc".substr(1,2) != "bc") errors++;
    if (!("abc".compare("abd") < 0)) errors++;
    if ("abc".icompare("ABC") != 0) errors++;
    if (("4" + "2").atoi() !== 42) errors++;
    if (s.atoi() !== 42) errors++;
    if (s.substr(0,1) != "42") errors++;
    if (errors) begin
      $display("FAILED errors=%0d", errors);
      $fatal(1);
    end
    $display("PASSED");
  end
endmodule
