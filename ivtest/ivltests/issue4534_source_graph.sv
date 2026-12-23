// #4534: source property expression graphs preserve repetition, first_match,
// combinators and implication antecedents instead of losing nodes or
// reporting them as plain cycle delays.
package issue4534_pkg;
  int errs = 0;
  task automatic check(input string tag, input string got, input string want);
    if (got != want) begin
      errs++;
      $display("FAIL %s: got [%s] want [%s]", tag, got, want);
    end
  endtask
endpackage

module issue4534_expect_rep;
  import issue4534_pkg::*;
  logic clk = 0, a = 1, b = 0;
  always #5 clk = ~clk;
  initial expect (@(posedge clk) a[*2] ##2 b);
  initial begin
    #1;
    check("expect_rep", $ivl_assert_source_graph(""),
          "(B 2 (R 0 2 2 (Q (L \"a\"))) (L \"b\"))");
  end
endmodule

module issue4534_main;
  import issue4534_pkg::*;
  logic clk = 0, a = 1, b = 0, c = 0, d = 0;
  always #5 clk = ~clk;
  ap_rep_chain: assert property (@(posedge clk) a[*2] ##2 b);
  ap_rep_group: assert property (@(posedge clk) (a ##1 b)[*2]);
  ap_fm: assert property (@(posedge clk) first_match(a ##2 b));
  ap_or: assert property (@(posedge clk) (a ##2 b) or (c ##3 d));
  ap_or_concat: assert property (@(posedge clk) (a or b) ##2 c);
  ap_impl: assert property (@(posedge clk) (a ##2 b) |-> (c ##3 d));
  ap_bare: assert property (@(posedge clk) b[*2]);
  initial begin
    #1;
    check("rep_chain", $ivl_assert_source_graph("ap_rep_chain"),
          "(B 2 (R 0 2 2 (Q (L \"a\"))) (L \"b\"))");
    check("rep_group", $ivl_assert_source_graph("ap_rep_group"),
          "(R 0 2 2 (Q (B 1 (L \"a\") (L \"b\"))))");
    check("first_match", $ivl_assert_source_graph("ap_fm"),
          "(M (Q (B 2 (L \"a\") (L \"b\"))))");
    check("or_tree", $ivl_assert_source_graph("ap_or"),
          "(O (B 2 (L \"a\") (L \"b\")) (B 3 (L \"c\") (L \"d\")))");
    check("or_concat", $ivl_assert_source_graph("ap_or_concat"),
          "(B 2 (O (L \"a\") (L \"b\")) (L \"c\"))");
    check("implication", $ivl_assert_source_graph("ap_impl"),
          "(P 52 (B 2 (L \"a\") (L \"b\")) (B 3 (L \"c\") (L \"d\")))");
    check("bare_rep", $ivl_assert_source_graph("ap_bare"),
          "(R 0 2 2 (Q (L \"b\")))");
  end
endmodule

module issue4534_source_graph;
  import issue4534_pkg::*;
  issue4534_expect_rep u_expect();
  issue4534_main u_main();
  initial begin
    #2;
    if (errs == 0)
      $display("PASSED");
    else
      $display("FAILED %0d", errs);
    $finish(0);
  end
endmodule
