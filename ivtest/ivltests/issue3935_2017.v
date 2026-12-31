// IEEE 1800 §40.2.2, §40.3.2.2-.3, §§9 and 12: statement coverage through
// case, constant conditionals, loops, forks and timing controls.
module stmt_cov_case(input int sel);
  int x;
  initial
    case (sel)
      0, 1: x = 1;
      default: x = 2;
    endcase
endmodule

module stmt_cov_const_if;
  int x;
  initial begin
    if (1) x = 1; else x = 2;
    if (0) x = 3; else x = 4;
  end
endmodule

module stmt_cov_loop(input int limit);
  int x;
  initial begin
    for (int i = 0; i < limit; i++) x = i;
    while (limit > 1) x = limit;
    repeat (limit) x = limit;
  end
endmodule

module stmt_cov_empty;
  initial begin
    begin end
  end
endmodule

module stmt_cov_delay;
  int x;
  initial begin
    #2 x = 1;
  end
endmodule

module stmt_cov_fork;
  int y, z;
  initial begin
    fork
      begin
        #2 y = 1;
        z = 2;
      end
    join_none
    #1;
  end
endmodule

module stmt_cov_clock(input bit clk, input int sel);
  int x;
  always @(posedge clk) begin
    case (sel)
      0: x <= 1;
      default: x <= 2;
    endcase
  end
endmodule

`define MAXIMUM(scope, target) $coverage_get_max(`SV_COV_STATEMENT, scope, target)
`define HITS(scope, target) $coverage_get(`SV_COV_STATEMENT, scope, target)

module issue3935;
  bit clk = 0;
  int sel = 0;
  stmt_cov_case case0(0), case1(1);
  stmt_cov_const_if c_if();
  stmt_cov_loop loop0(0);
  stmt_cov_empty empty0();
  stmt_cov_delay delay0();
  stmt_cov_fork fork0();
  stmt_cov_clock clock0(clk, sel);

  task automatic check(input string label, input int got, expected);
    if (got !== expected)
      $fatal(1, "%s: expected %0d, got %0d", label, expected, got);
  endtask

  initial begin
    #1;
    check("case label 0 maximum", `MAXIMUM(`SV_COV_MODULE, case0), 3);
    check("case label 0 hits", `HITS(`SV_COV_MODULE, case0), 2);
    check("case label 1 maximum", `MAXIMUM(`SV_COV_MODULE, case1), 3);
    check("case label 1 hits", `HITS(`SV_COV_MODULE, case1), 2);
    check("case definition maximum", `MAXIMUM(`SV_COV_HIER, "stmt_cov_case"), 6);
    check("case definition hits", `HITS(`SV_COV_HIER, "stmt_cov_case"), 4);
    check("case label 0 result", case0.x, 1);
    check("case label 1 result", case1.x, 1);

    check("constant if maximum", `MAXIMUM(`SV_COV_MODULE, c_if), 7);
    check("constant if hits", `HITS(`SV_COV_MODULE, c_if), 5);
    check("constant if dead arms", c_if.x, 4);

    check("zero-trip loops maximum", `MAXIMUM(`SV_COV_MODULE, loop0), 7);
    check("zero-trip loops hits", `HITS(`SV_COV_MODULE, loop0), 4);
    check("zero-trip loop bodies", loop0.x, 0);

    check("empty block maximum", `MAXIMUM(`SV_COV_MODULE, empty0), 2);
    check("empty block hits", `HITS(`SV_COV_MODULE, empty0), 2);

    check("delay before release maximum", `MAXIMUM(`SV_COV_MODULE, delay0), 3);
    check("delay before release hits", `HITS(`SV_COV_MODULE, delay0), 2);
    check("delay before release value", delay0.x, 0);

    check("fork before release maximum", `MAXIMUM(`SV_COV_MODULE, fork0), 7);
    check("fork before release hits", `HITS(`SV_COV_MODULE, fork0), 5);
    check("fork before release y", fork0.y, 0);
    check("fork before release z", fork0.z, 0);

    check("clock wait maximum", `MAXIMUM(`SV_COV_MODULE, clock0), 5);
    check("clock wait hits", `HITS(`SV_COV_MODULE, clock0), 1);

    sel = 0;
    clk = 1;
    #2;
    check("case between edges maximum", `MAXIMUM(`SV_COV_MODULE, clock0), 5);
    check("case between edges hits", `HITS(`SV_COV_MODULE, clock0), 4);
    check("case between edges value", clock0.x, 1);
    check("delay after release hits", `HITS(`SV_COV_MODULE, delay0), 3);
    check("delay after release value", delay0.x, 1);
    check("fork after release hits", `HITS(`SV_COV_MODULE, fork0), 7);
    check("fork after release y", fork0.y, 1);
    check("fork after release z", fork0.z, 2);

    sel = 1;
    clk = 0;
    #2;
    check("case still between edges", `HITS(`SV_COV_MODULE, clock0), 4);
    clk = 1;
    #2;
    check("case default maximum", `MAXIMUM(`SV_COV_MODULE, clock0), 5);
    check("case default hits", `HITS(`SV_COV_MODULE, clock0), 5);
    check("case default value", clock0.x, 2);

    $display("PASSED");
    $finish;
  end
endmodule

`undef MAXIMUM
`undef HITS
