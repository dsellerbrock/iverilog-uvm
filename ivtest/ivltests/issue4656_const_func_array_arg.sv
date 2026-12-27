module issue4656_const_func_array_arg;
  function automatic int sum(input int a[3]);
    return a[0] + a[1] + a[2];
  endfunction
  function automatic int sum2(input int a[2][2]);
    return a[0][0] + a[0][1] + a[1][0] + a[1][1];
  endfunction
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  function automatic int sump(input pair_t p[2]);
    return p[0].hi + p[0].lo + p[1].hi + p[1].lo;
  endfunction
  function automatic int mutate(input int a[3]);
    a[0] = 99;
    return a[0];
  endfunction
  function automatic int w1(input int n);
    int b[3];
    b[0] = n; b[1] = 2; b[2] = 3;
    return sum(b);
  endfunction
  function automatic int w4(input int n);
    int c[2][2];
    c[0][0] = n; c[0][1] = 2; c[1][0] = 3; c[1][1] = 4;
    return sum2(c);
  endfunction
  function automatic int w5(input int n);
    pair_t p[2];
    p[0].hi = n; p[0].lo = 2; p[1].hi = 3; p[1].lo = 4;
    return sump(p);
  endfunction
  function automatic int w6(input int n);
    int b[3];
    int r;
    b[0] = n; b[1] = 2; b[2] = 3;
    r = mutate(b);
    if (r != 99) return 0;
    return sum(b);
  endfunction
  localparam int P1 = w1(1);
  localparam int P4 = w4(1);
  localparam int P5 = w5(1);
  localparam int P6 = w6(1);
  initial begin
    $display("%0d %0d %0d %0d", P1, P4, P5, P6);
    if (P1 == 6 && P4 == 10 && P5 == 10 && P6 == 6)
      $display("PASSED");
    else
      $fatal(1, "FAIL");
    $finish(0);
  end
endmodule
