// A malformed pattern &&& chain at module-item level (no enclosing begin/end)
// used to leave both pattern scopes open until the module ended and abort.
// The syntax error must be reported and valid pattern syntax later in the
// file must still compile.
module issue4333_top_tand;
  int subject, other, result;

  initial if (subject matches .a &&& other matches .b &&&) result = 1;

  initial begin
    subject = 5;
    other = 6;
    if (subject matches .a &&& other matches .b &&& b == 6)
      result = 2;
    $display("result=%0d", result);
  end
endmodule
