// A null pass action followed by else is not in the assertion grammar
// (IEEE 1800-2017/2023 16.3 Syntax 16-1, Annex A.6.3). With no pass
// statement, `if (c) assert (x); else ...' binds the else to the if.

module issue3687_if_else_binding;
  bit outer_else = 0;
  bit failed = 0;

  initial begin
    if (1'b0) assert (1'b1); else outer_else = 1;
    if (!outer_else) $fatal(1, "else did not bind to the outer if");

    assert (1'b0) else failed = 1;
    if (!failed) $fatal(1, "the assertion fail action did not run");

    $display("PASS outer else and fail action");
    $finish(0);
  end
endmodule
