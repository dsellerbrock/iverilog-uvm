// IEEE 1800-2017/2023 10.6: a force RHS is a continuous assignment and
// reevaluates when any variable in its expression changes, including
// variables read through a function call.
module issue3493_force_rhs_function;
  int b, c, target;

  function automatic int f(input int x);
    return 2 * x;
  endfunction

  initial begin
    b = 2;
    c = 1;
    target = 0;
    force target = b + f(c);
    #1 $display("FORCE_INITIAL %0d", target);
    b = 4;
    #1 $display("FORCE_B_CHANGED %0d", target);
    c = 3;
    #1 $display("FORCE_C_CHANGED %0d", target);
    release target;
  end
endmodule
