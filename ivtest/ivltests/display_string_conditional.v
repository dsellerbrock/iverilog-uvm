// IEEE 1800-2017/2023 6.16 and 11.4.11: a string literal is of string
// type, and a conditional with a string operand is a string. A display
// task must print the chosen text, not the packed bytes of the literal
// as a decimal number.
module display_string_conditional;

  reg c;
  reg [15:0] packed_value;
  string s;

  initial begin
    c = 1'b0;
    packed_value = c ? "AB" : "CD";
    s = c ? "AB" : "CD";

    $display("[1] ", c ? "PASSED" : "FAILED");
    $write("[2] ", c ? "PASSED" : "FAILED");
    $display("");

    c = 1'b1;
    $display("[3] ", c ? "PASSED" : "FAILED");
    // Unequal literal lengths: the chosen text is printed on its own.
    $display("[4] ", ~c ? "LONG-ALT" : "S");
    // An explicit string conversion is unchanged.
    $display("[5] %s", c ? "PASSED" : "FAILED");
    // A conditional of packed values keeps its numeric formatting.
    $display("[6] ", c ? 8'h41 : 8'h42);
    // Assignment of a literal conditional to a packed and a string
    // variable keeps the literal bytes and the text.
    $display("[7] %h %s", packed_value, s);
    // Numeric-looking literal text still prints as text.
    $display("[8] ", c ? "12" : "34");

    // The legacy runner accepts a plain PASSED line as the pass marker.
    $display("PASSED");
  end

endmodule
