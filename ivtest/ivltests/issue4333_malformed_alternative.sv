// A malformed false arm after a valid pattern predicate closes its scope
// before the alternative. Error recovery must report the syntax error and
// keep parsing later valid pattern syntax without aborting.
module issue4333_malformed_alternative;
  int subject, result;

  initial begin
    subject = 3;
    result = (subject matches .a) ? 1 : ;
    if (subject matches 3)
      result = 2;
    $display("result=%0d", result);
  end
endmodule
