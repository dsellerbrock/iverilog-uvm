// Regression (issue #4283): $finish reached from a function called inside an
// event-expression function call must not abort vvp on the trampoline
// call-stack assert, and final must run. The recipe re-evaluates f() when
// a changes; the second evaluation fires $finish.
module finish_in_event_expr_test;
  logic [3:0] a = 0;
  int n = 0;
  function automatic int f();
    n++;
    if (n == 2) $finish;
    return 0;
  endfunction
  initial begin
    @(posedge a[f()]);
    $display("FAIL: woke after $finish");
  end
  initial begin
    #1 a[0] = 1;
    #1 $display("FAIL: end after $finish");
  end
  final begin
    if (n == 2) $display("PASS: $finish in event-expression function ran final (n=%0d)", n);
    else $display("FAIL: final ran with n=%0d", n);
  end
endmodule
