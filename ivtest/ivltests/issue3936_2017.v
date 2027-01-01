// IEEE 1800 §40.2.2, §40.3.2.1-3, §16.14.6: statement coverage for
// subroutine calls and returns, immediate and concurrent assertions, and
// automatic instrumentation when a Chapter 40 call selects statement coverage.
module cov_routines;
  int x, y;
  task automatic never_called(input int v);
    x = x + v;
  endtask
  task automatic add_twice(input int v);
    x = x + v;
  endtask
  task automatic delayed_add(input int v);
    #3 y = y + v;
  endtask
  function automatic int plus1(input int v);
    return v + 1;
  endfunction
endmodule

module cov_two_calls;
  cov_routines rr();
  initial begin
    rr.add_twice(2);
    rr.add_twice(3);
  end
endmodule

module cov_immediate;
  int a, b, c, d;
  bit p;
  initial begin
    p = 1;
    assert (p) a = 1; else b = 2;
    assert (!p) c = 3; else d = 4;
  end
endmodule

module cov_static(input bit clk, input bit p);
  int a, b;
  ap: assert property (@(posedge clk) p) a = a + 1; else b = b + 1;
endmodule

module cov_proc(input bit clk, input bit p);
  int x, y;
  initial begin
    assert property (@(posedge clk) p) x = 1; else x = 2;
    assert property (@(posedge clk) !p) y = 5; else y = 6;
  end
endmodule

`define MAXIMUM(target) $coverage_get_max(typ, `SV_COV_MODULE, target)
`define HITS(target) $coverage_get(typ, `SV_COV_MODULE, target)
`define ROOT_MAXIMUM $coverage_get_max(typ, `SV_COV_HIER, $root)
`define ROOT_HITS $coverage_get(typ, `SV_COV_HIER, $root)

module issue3936;
  bit clk, p;
  int typ;
  cov_routines r();
  cov_two_calls tc();
  cov_immediate ci();
  cov_static cs(clk, p);
  cov_proc cp(clk, p);

  task automatic check(input string label, input int got, expected);
    if (got !== expected)
      $fatal(1, "%s: expected %0d, got %0d", label, expected, got);
  endtask

  initial begin
    typ = 22;
    #1;
    check("root CHECK", $coverage_control(`SV_COV_CHECK, typ, `SV_COV_HIER, $root), `SV_COV_OK);
    if (`ROOT_MAXIMUM <= 0)
      $fatal(1, "root maximum: expected > 0, got %0d", `ROOT_MAXIMUM);
    if (`ROOT_HITS <= 0 || `ROOT_HITS > `ROOT_MAXIMUM)
      $fatal(1, "root hits: expected 0 < hits <= maximum, got %0d/%0d", `ROOT_HITS, `ROOT_MAXIMUM);

    check("routines maximum", `MAXIMUM(r), 5);
    check("routines initially uncovered", `HITS(r), 0);

    check("two-call caller maximum", `MAXIMUM(tc), 3);
    check("two-call caller hits", `HITS(tc), 3);
    check("two-call callee maximum", `MAXIMUM(tc.rr), 5);
    check("two-call callee hits", `HITS(tc.rr), 1);
    check("two automatic calls value", tc.rr.x, 5);

    check("immediate assertion maximum", `MAXIMUM(ci), 8);
    check("immediate assertion hits", `HITS(ci), 6);
    check("immediate pass action taken", ci.a, 1);
    check("immediate fail action untaken", ci.b, 0);
    check("immediate fail-case pass action untaken", ci.c, 0);
    check("immediate fail action taken", ci.d, 4);

    check("static assertion maximum", `MAXIMUM(cs), 3);
    check("static assertion before clock", `HITS(cs), 0);
    check("procedural assertion maximum", `MAXIMUM(cp), 7);
    check("procedural enqueue hits before clock", `HITS(cp), 3);
    check("procedural assertion initial x", cp.x, 0);
    check("procedural assertion initial y", cp.y, 0);

    r.add_twice(2);
    check("routines after first call maximum", `MAXIMUM(r), 5);
    check("routines after first call hits", `HITS(r), 1);
    r.add_twice(3);
    check("routines after second call maximum", `MAXIMUM(r), 5);
    check("routines after second call hits", `HITS(r), 1);
    r.x = r.plus1(r.x);
    check("routines after function return maximum", `MAXIMUM(r), 5);
    check("routines after function return hits", `HITS(r), 2);
    check("two calls and a function result", r.x, 6);

    fork
      r.delayed_add(4);
    join_none
    #1;
    check("delayed call before release maximum", `MAXIMUM(r), 5);
    check("delayed call before release hits", `HITS(r), 3);
    check("delayed call before release value", r.y, 0);
    #3;
    check("delayed call after release maximum", `MAXIMUM(r), 5);
    check("delayed call after release hits", `HITS(r), 4);
    check("delayed call after release value", r.y, 4);

    p = 1;
    #1;
    clk = 1;
    #1;
    check("static assertion after pass maximum", `MAXIMUM(cs), 3);
    check("static assertion after pass hits", `HITS(cs), 2);
    check("static pass action taken", cs.a, 1);
    check("static fail action untaken", cs.b, 0);
    check("procedural assertion after first clock maximum", `MAXIMUM(cp), 7);
    check("procedural assertion after first clock hits", `HITS(cp), 5);
    check("procedural pass action taken", cp.x, 1);
    check("procedural other fail action taken", cp.y, 6);

    p = 0;
    clk = 0;
    #1;
    clk = 1;
    #1;
    check("static assertion after fail maximum", `MAXIMUM(cs), 3);
    check("static assertion after fail hits", `HITS(cs), 3);
    check("static pass action value", cs.a, 1);
    check("static fail action taken", cs.b, 1);
    check("procedural assertion one-shot hits", `HITS(cp), 5);
    check("procedural assertion one-shot x", cp.x, 1);
    check("procedural assertion one-shot y", cp.y, 6);
    if (`ROOT_HITS <= 0 || `ROOT_HITS > `ROOT_MAXIMUM)
      $fatal(1, "final root hits: expected 0 < hits <= maximum, got %0d/%0d", `ROOT_HITS, `ROOT_MAXIMUM);

    $display("PASSED");
    $finish;
  end
endmodule

`undef MAXIMUM
`undef HITS
`undef ROOT_MAXIMUM
`undef ROOT_HITS
