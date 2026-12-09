// Regression for issue #4283: $finish reached from a function called inside
// an event expression must not abort vvp on the trampoline call-stack
// assertion, and the final procedure must still run.
module issue4283_event_expr_finish;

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
    $display("final ran (n=%0d)", n);
  end

endmodule
