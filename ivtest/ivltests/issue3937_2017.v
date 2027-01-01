// IEEE 1800-2017/2023 40.3.2.1 Table 40-2, 40.3.2.2-40.3.2.3: a qualified
// nested module definition selects every instance of the nested module
// across every copy of its enclosing definition. A bare nested leaf name is
// ambiguous and invalid, and invalid selectors do not change state.
module cov3937_outer_a;
  cov3937_leaf ua();
  module cov3937_leaf;
    int x;
    initial begin
      x = 1;
      if (x) x = 2;
    end
  endmodule
endmodule

module cov3937_outer_b;
  cov3937_leaf ub();
  module cov3937_leaf;
    int y;
    initial begin
      y = 1;
      y = 2;
      y = 3;
    end
  endmodule
endmodule

`define CTL(op, scope, target) $coverage_control(op, `SV_COV_STATEMENT, scope, target)
`define MAX(scope, target) $coverage_get_max(`SV_COV_STATEMENT, scope, target)
`define HITS(scope, target) $coverage_get(`SV_COV_STATEMENT, scope, target)
`define M `SV_COV_MODULE
`define H `SV_COV_HIER
`define CHECK(expr, wanted, label) \
  if ((expr) !== (wanted)) $fatal(1, "%s: expected %0d, got %0d", label, wanted, expr);

module issue3937;
  for (genvar i = 0; i < 2; ++i) begin : gen
    cov3937_outer_a oa();
  end
  cov3937_outer_b ob();

  initial begin
    #1;
    `CHECK(`MAX(`M, "cov3937_outer_a.cov3937_leaf"), 8, "qualified MODULE max")
    `CHECK(`HITS(`M, "cov3937_outer_a.cov3937_leaf"), 8, "qualified MODULE hits")
    `CHECK(`MAX(`H, "cov3937_outer_a.cov3937_leaf"), 8, "qualified HIER max")
    `CHECK(`HITS(`H, "cov3937_outer_a.cov3937_leaf"), 8, "qualified HIER hits")
    `CHECK(`MAX(`M, "cov3937_outer_b.cov3937_leaf"), 4, "other definition max")
    `CHECK(`HITS(`M, "cov3937_outer_b.cov3937_leaf"), 4, "other definition hits")
    `CHECK(`MAX(`M, gen[0].oa.ua), 4, "instance handle max")
    `CHECK(`HITS(`M, gen[0].oa.ua), 4, "instance handle hits")

    // A bare nested leaf name is ambiguous across the enclosing definitions.
    `CHECK(`CTL(`SV_COV_RESET, `M, "cov3937_leaf"), `SV_COV_ERROR, "ambiguous bare leaf")
    `CHECK(`HITS(`M, "cov3937_outer_a.cov3937_leaf"), 8, "ambiguous leaves outer_a untouched")
    `CHECK(`HITS(`M, "cov3937_outer_b.cov3937_leaf"), 4, "ambiguous leaves outer_b untouched")
    `CHECK(`MAX(`M, "cov3937_leaf"), `SV_COV_ERROR, "ambiguous bare leaf query")

    // Invalid definition names fail before changing state.
    `CHECK(`CTL(`SV_COV_RESET, `M, "no_such_definition"), `SV_COV_ERROR, "invalid reset")
    `CHECK(`HITS(`M, "cov3937_outer_a.cov3937_leaf"), 8, "invalid reset leaves outer_a untouched")
    `CHECK(`HITS(`M, "cov3937_outer_b.cov3937_leaf"), 4, "invalid reset leaves outer_b untouched")

    // Reset every copy of the outer_a nested definition only.
    `CHECK(`CTL(`SV_COV_RESET, `H, "cov3937_outer_a.cov3937_leaf"), `SV_COV_OK, "qualified reset")
    `CHECK(`HITS(`M, "cov3937_outer_a.cov3937_leaf"), 0, "outer_a reset")
    `CHECK(`MAX(`M, "cov3937_outer_a.cov3937_leaf"), 8, "outer_a max preserved")
    `CHECK(`HITS(`M, "cov3937_outer_b.cov3937_leaf"), 4, "outer_b isolated")
    `CHECK(`HITS(`M, gen[0].oa.ua), 0, "outer_a instance reset")
    `CHECK(`HITS(`M, gen[1].oa.ua), 0, "outer_a second copy reset")

    $display("PASSED");
    $finish;
  end
endmodule

`undef CTL
`undef MAX
`undef HITS
`undef M
`undef H
`undef CHECK
