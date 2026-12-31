// IEEE 1800-2017/2023 40.3.2.1 Table 40-2 and 40.5: built-in toggle
// calls request their own inventory, nested definitions use qualified
// lexical keys, and the live state is shared with VPI.
module issue3947_toggle_dut;
  logic [3:0] data;
endmodule

module issue3947_toggle_outer_a;
  module leaf;
    logic [3:0] data;
  endmodule
  leaf direct();
  for (genvar i = 0; i < 2; i++) begin : g
    leaf u();
  end
endmodule

module issue3947_toggle_outer_b;
  module leaf;
    logic [3:0] data;
  endmodule
  leaf direct();
  for (genvar i = 0; i < 2; i++) begin : g
    leaf u();
  end
endmodule

`define CTL(op, scope, target) $coverage_control(op, `SV_COV_TOGGLE, scope, target)
`define MAX(scope, target) $coverage_get_max(`SV_COV_TOGGLE, scope, target)
`define HITS(scope, target) $coverage_get(`SV_COV_TOGGLE, scope, target)
`define M `SV_COV_MODULE
`define H `SV_COV_HIER
`define EXPECT(expr, wanted, label) \
  if ((expr) !== (wanted)) $fatal(1, "%s: expected %0d", label, wanted);

module issue3947_toggle;
  issue3947_toggle_dut d();
  issue3947_toggle_outer_a a();
  issue3947_toggle_outer_b b();

  initial begin
    if ($test$plusargs("expect-disabled")) begin
      $check_toggle;
      $display("PASSED");
    end else begin
      `EXPECT(`CTL(`SV_COV_CHECK, `M, d), `SV_COV_OK, "plain CHECK")
      `EXPECT(`MAX(`M, d), 4, "plain max")
      `EXPECT(`HITS(`M, d), 0, "plain initial hits")
      `EXPECT(`MAX(`M, "issue3947_toggle_outer_a.leaf"), 12, "outer_a leaf max")
      `EXPECT(`MAX(`H, "issue3947_toggle_outer_a.leaf"), 12, "outer_a leaf hier max")
      `EXPECT(`MAX(`M, "issue3947_toggle_outer_b.leaf"), 12, "outer_b leaf max")
      `EXPECT(`MAX(`H, "issue3947_toggle_outer_b.leaf"), 12, "outer_b leaf hier max")
      `EXPECT(`MAX(`H, $root), 28, "root max")
      `EXPECT(`HITS(`H, $root), 0, "root initial hits")

      d.data = 4'b0000;
      d.data = 4'b1111;
      a.direct.data = 4'b0000;
      a.direct.data = 4'b1111;
      a.g[0].u.data = 4'b0000;
      a.g[0].u.data = 4'b1111;
      a.g[1].u.data = 4'b0000;
      a.g[1].u.data = 4'b1111;
      b.direct.data = 4'b0000;
      b.direct.data = 4'b1111;
      b.g[0].u.data = 4'b0000;
      b.g[0].u.data = 4'b1111;
      b.g[1].u.data = 4'b0000;
      b.g[1].u.data = 4'b1111;
      #1;

      `EXPECT(`HITS(`M, d), 4, "dut hits")
      `EXPECT(`HITS(`H, "issue3947_toggle_outer_a.leaf"), 12, "outer_a leaf hier hits")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_a.leaf"), 12, "outer_a leaf module hits")
      `EXPECT(`HITS(`H, "issue3947_toggle_outer_b.leaf"), 12, "outer_b leaf hier hits")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_b.leaf"), 12, "outer_b leaf module hits")
      `EXPECT(`HITS(`H, $root), 28, "root hits")

      // A bare nested leaf name is ambiguous across the two enclosing
      // definitions and must not reset either one.
      `EXPECT(`CTL(`SV_COV_RESET, `M, "leaf"), `SV_COV_ERROR, "ambiguous bare leaf")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_a.leaf"), 12, "ambiguous leaves outer_a untouched")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_b.leaf"), 12, "ambiguous leaves outer_b untouched")

      // Reset only the qualified outer_a definition.
      `EXPECT(`CTL(`SV_COV_RESET, `M, "issue3947_toggle_outer_a.leaf"), `SV_COV_OK, "qualified reset")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_a.leaf"), 0, "outer_a reset")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_b.leaf"), 12, "outer_b isolated")
      `EXPECT(`HITS(`M, d), 4, "dut isolated")
      `EXPECT(`MAX(`H, $root), 28, "max unchanged by reset")

      // The VPI probe reads the same live state and resets d.
      $check_toggle;
      `EXPECT(`HITS(`M, d), 0, "VPI reset agrees with HDL")
      `EXPECT(`MAX(`M, d), 4, "VPI reset preserves max")
      `EXPECT(`HITS(`M, "issue3947_toggle_outer_b.leaf"), 12, "sibling state preserved after VPI reset")
      $display("PASSED");
    end
  end
endmodule
