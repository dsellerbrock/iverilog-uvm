// #3904 (IEEE 1800-2017 37.52 / 1800-2023 37.54): repetition and
// first_match must stay queryable through the VPI property expression
// graph, distinguished from plain step expansion. $ivl_assert_property_graph
// is a built-in VPI-backed query (added with the fix): it reads the
// preserved graph via vpiPropertyGraph/vpiOperand/vpiOpType/
// vpiRepeatLo/vpiRepeatHi/vpiDecompile. On an unpatched build the
// unknown system function fails compilation, which pins the bug; with
// the fix, each form must serialize to its preserved structure, and
// a[*2] must differ from a ##1 a (no operator, two plain steps).
// The assertions still run at least once with inputs held true so a
// regression in fast-path acceptance or repetition expansion also fails.
module test;
  logic clk = 0;
  logic a = 1;
  logic b = 1;
  always #5 clk = ~clk;

  int n_rep = 0, n_rng = 0, n_grp = 0, n_nc = 0, n_fm = 0, n_got = 0;

  c_rep: assert property (@(posedge clk) a[*2])
    n_rep += 1;
  c_rng: assert property (@(posedge clk) a[*2:3])
    n_rng += 1;
  c_grp: assert property (@(posedge clk) (a ##1 b)[*2])
    n_grp += 1;
  c_nc:  assert property (@(posedge clk) a[=2])
    n_nc += 1;
  c_fm:  assert property (@(posedge clk) first_match(a ##1 b) ##0 b)
    n_fm += 1;
  c_got: assert property (@(posedge clk) a[->2] ##1 b)
    n_got += 1;
  c_seq: assert property (@(posedge clk) a ##1 a);

  int bad = 0;
  bit expect_done = 0;
  initial begin
    expect (@(posedge clk) a[*2]) expect_done = 1;
    else $fatal(1, "expect failed");
  end

  task check(input string what, input string label,
             input string want);
    string got;
    got = $ivl_assert_property_graph(label);
    if (got != want) begin
      $display("FAIL %s: graph '%s', expected '%s'", what, got, want);
      bad += 1;
    end
  endtask

  initial begin
    repeat (6) @(posedge clk);

    // a[*2]: one consecutive-repeat operator, bounds 2..2, one operand.
    check("a[*2]",       "c_rep", "(Seq (RepC 2 2 (Q (Step 0 0 \"a\"))))");
    // a[*2:3]: bounded range keeps both bounds.
    check("a[*2:3]",     "c_rng", "(Seq (RepC 2 3 (Q (Step 0 0 \"a\"))))");
    // (a ##1 b)[*2]: the repeated group stays grouped, operands in order.
    check("(a ##1 b)[*2]", "c_grp",
          "(Seq (RepC 2 2 (Q (Step 0 0 \"a\") (Step 1 1 \"b\"))))");
    // a[=2]: nonconsecutive repetition is the generic repeat operator.
    check("a[=2]",       "c_nc",  "(Seq (Rep 2 2 (Q (Step 0 0 \"a\"))))");
    // first_match(a ##1 b) ##0 b: FM node over both operands, then tail.
    check("first_match", "c_fm",
          "(Seq (FM (Q (Step 0 0 \"a\") (Step 1 1 \"b\"))) (Step 0 0 \"b\"))");
    // a[->2] ##1 b: goto operator, then the trailing plain step.
    check("a[->2] ##1 b", "c_got",
          "(Seq (RepG 2 2 (Q (Step 0 0 \"a\"))) (Step 1 1 \"b\"))");
    // a ##1 a: negative control -- plain steps carry NO operator, so the
    // graph differs from a[*2] even though expansion produces the same
    // step chain.
    check("a ##1 a",     "c_seq",
          "(Seq (Step 0 0 \"a\") (Step 1 1 \"a\"))");

    if (bad || !n_rep || !n_rng || !n_grp || !n_nc || !n_fm || !n_got || !expect_done) begin
      $display("FAIL: graph mismatches=%0d success counts rep=%0d rng=%0d grp=%0d nc=%0d fm=%0d got=%0d",
               bad, n_rep, n_rng, n_grp, n_nc, n_fm, n_got);
      $fatal(1, "#3904 acceptance regression");
    end
    $display("PASS: repetition and first_match preserved in VPI property graph");
    $finish;
  end
endmodule
