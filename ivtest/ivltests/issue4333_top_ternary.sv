// A malformed pattern ternary at module-item level (no enclosing begin/end)
// used to leave the pattern scope open until the module ended and abort.
// The syntax error must be reported and valid pattern syntax later in the
// file must still compile.
module issue4333_top_ternary;
  int subject, result;

  initial result = 1 ? (subject matches .a ? : 0) : 0;

  initial begin
    subject = 3;
    if (subject matches .b &&& b == 3)
      result = 2;
    $display("result=%0d", result);
  end
endmodule
