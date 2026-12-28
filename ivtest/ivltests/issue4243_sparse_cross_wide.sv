// Issue #4243: a sparse cross over more than 2^64 tuples must stay
// enabled, its hit identities must not alias in a 64-bit key, and its
// automatic total and named-bin subtraction must stay exact.
module issue4243_sparse_cross_wide;
  int failures = 0;
  longint a, b;
  longint c, d;

  covergroup cg64;
    option.per_instance = 1;
    ca: coverpoint a { bins x[] = {[64'd0:64'd4294967295]}; }
    cb: coverpoint b { bins y[] = {[64'd0:64'd4294967295]}; }
    x: cross ca, cb;
  endgroup

  covergroup cg80;
    option.per_instance = 1;
    type_option.merge_instances = 1;
    ca: coverpoint a { bins x[] = {[64'd0:64'd1099511627775]}; }
    cb: coverpoint b { bins y[] = {[64'd0:64'd1099511627775]}; }
    x: cross ca, cb;
  endgroup

  covergroup cg160;
    option.per_instance = 1;
    cp0: coverpoint a { bins a0[] = {[64'd0:64'd1099511627775]}; }
    cp1: coverpoint b { bins a1[] = {[64'd0:64'd1099511627775]}; }
    cp2: coverpoint c { bins a2[] = {[64'd0:64'd1099511627775]}; }
    cp3: coverpoint d { bins a3[] = {[64'd0:64'd1099511627775]}; }
    x: cross cp0, cp1, cp2, cp3;
  endgroup

  covergroup cgnamed;
    option.per_instance = 1;
    ca: coverpoint a { bins x[] = {[64'd0:64'd1099511627775]}; }
    cb: coverpoint b { bins y[] = {[64'd0:64'd1099511627775]}; }
    x: cross ca, cb { bins z = binsof(ca) intersect {0}; }
  endgroup

  task automatic check(string what, real got, real want);
    real tol = want * 1.0e-9;
    if (got <= 0.0 || got < want - tol || got > want + tol) begin
      $display("FAILED %s = %.17g want %.17g", what, got, want);
      failures++;
    end
  endtask

  cg64 g64;
  cg80 g80;
  cg160 g160;
  cgnamed gn;
  initial begin
    g64 = new;
    g80 = new;
    g160 = new;
    gn = new;

    // Exactly 2^64 tuples.
    a = 1; b = 2; g64.sample();
    check("2^64", g64.x.get_inst_coverage(), 100.0 / (2.0 ** 64));

    // 2^80 tuples. The two hits alias under a 64-bit mixed-radix key.
    a = 0; b = 0; g80.sample();
    b = 64'd16777216; g80.sample();
    check("2^80 alias", g80.x.get_inst_coverage(), 200.0 / (2.0 ** 80));
    check("2^80 type", g80.x.get_coverage(), 200.0 / (2.0 ** 80));

    // Product above 2^128.
    a = 5; b = 6; c = 7; d = 8; g160.sample();
    check("2^160", g160.x.get_inst_coverage(), 100.0 / (2.0 ** 160));

    // A named bin claims 2^40 tuples from the 2^80 automatic universe.
    a = 0; b = 0; gn.sample();
    check("named subtraction", gn.x.get_inst_coverage(),
          100.0 / ((2.0 ** 80) - (2.0 ** 40) + 1.0));

    if (failures == 0) $display("PASSED");
    else $display("FAILED %0d", failures);
  end
endmodule
