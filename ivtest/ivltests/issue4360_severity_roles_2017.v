// IEEE 1800-2017/2023 20.10: the message arguments of $info and $warning
// follow the display rules of 21.2.1. Only a string literal is a format
// string; a string value is data. Deferred immediate assertion reports
// capture their source action actuals and apply the same roles (16.4.2).
module issue4360_severity_roles;
  string msg = "info %0d|%h";
  string typed = "typed %0d";
  string cap = "capture %0d";
  integer x = 7;

  initial begin
    // A string value is printed verbatim; the number is ordinary data.
    $info(msg, x);
    // The identical text as a literal remains a format string.
    $info("info %0d|%h", x, x);
    // A string-typed variable has the same value role for $warning.
    $warning(typed, 9);

    // Observed-deferred (#0): the captured string stays verbatim and the
    // following number is still consumed as one ordinary value.
    assert #0 (0) else $display(cap, 3);
    cap = "changed %0d";

    // Final-deferred: the captured string is the one from evaluation.
    assert final (0) else $display(cap, 4);
    cap = "final %0d";

    #1 $display("DONE");
    $finish(0);
  end
endmodule
