// IEEE 1800-2017/2023 4.9.2 and 10.6: an active procedural force reevaluates
// a call-bearing RHS once per operand change and publishes one result to all
// currently linked destination slices.
module issue3898_proc_cont_rhs_call;
  int b, c, calls;
  logic [7:0] x;
  logic [7:0] y, z;
  logic [7:0] a;

  function automatic int f(input int v);
    calls = calls + 1;
    return 2 * v;
  endfunction

  initial begin
    b = 2;
    c = 5;
    c = 1;
    #1;
    calls = 0;
    x = 0;
    force x = b + f(c);
    #1 $display("singleton init x=%0d calls=%0d", x, calls);

    b = 4;
    #1 $display("singleton b x=%0d calls=%0d", x, calls);

    c = 3;
    #1 $display("singleton c x=%0d calls=%0d", x, calls);

    release x;
    b = 5;
    #1 $display("singleton released x=%0d calls=%0d", x, calls);

    b = 2;
    c = 1;
    #1;
    calls = 0;
    y = 0;
    z = 0;
    force {y, z} = b + f(c);
    #1 $display("concat init yz=%0d %0d calls=%0d", y, z, calls);

    b = 4;
    #1 $display("concat b yz=%0d %0d calls=%0d", y, z, calls);

    c = 3;
    #1 $display("concat c yz=%0d %0d calls=%0d", y, z, calls);

    release {y, z};
    b = 5;
    #1 $display("concat released yz=%0d %0d calls=%0d", y, z, calls);

    b = 2;
    c = 1;
    #1;
    calls = 0;
    a = 0;
    assign a = b + f(c);
    #1 $display("assign init a=%0d calls=%0d", a, calls);

    b = 4;
    #1 $display("assign b a=%0d calls=%0d", a, calls);

    c = 3;
    #1 $display("assign c a=%0d calls=%0d", a, calls);

    deassign a;
    b = 5;
    #1 $display("assign deassigned a=%0d calls=%0d", a, calls);

    $display("PASSED");
  end
endmodule
