// IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3903 part 3 of #3058):
// expect properties preserve their source cycle-delay operators and
// bounds, readable through $ivl_assert_source_graph (which serializes
// the very nodes a VPI consumer walks: vpiCycleDelayOp /
// vpiUnaryCycleDelayOp with the standard vpiOperand order (sequence,
// left bound, optional right bound), vpiUnboundedConst for `$' in
// vpiConstType, and the redundant right bound omitted when equal.
// Repetition and combinator forms are distinct
// operators and must not appear as plain cycle delays.
package issue3903_pkg;
  int errs = 0;
  int checks = 0;
endpackage

module t3903_chk #(parameter string want = "", parameter string tag = "")();
  import issue3903_pkg::*;
  initial begin
    string got;
    #1;
    got = $ivl_assert_source_graph("");
    checks++;
    if (got != want) begin
      errs++;
      $display("FAIL %s: got [%s] want [%s]", tag, got, want);
    end
  end
endmodule

// Fixed `a ##2 b' -- fixed-chain lowering; right bound == left bound
// is omitted.
module t3903_fix;
  import issue3903_pkg::*;
  logic clk = 0, a = 1, b = 0;
  int done = 0;
  always #5 clk = ~clk;
  t3903_chk #(.want("(B 2 (L \"a\") (L \"b\"))"), .tag("fix")) u_chk();
  initial begin @(posedge clk); #1 b = 1; end
  initial begin
    expect (@(posedge clk) a ##2 b) done++; else errs++;
    #40;
    if (done != 1) begin
      errs++;
      $display("FAIL fix: expect did not complete (done=%0d)", done);
    end
  end
endmodule

// Bounded window `a ##[1:3] b' -- automaton (NFA) lowering; both
// bounds preserved.
module t3903_rng;
  import issue3903_pkg::*;
  logic clk = 0, a = 1, b = 0;
  int done = 0;
  always #5 clk = ~clk;
  t3903_chk #(.want("(B 1 3 (L \"a\") (L \"b\"))"), .tag("rng")) u_chk();
  initial begin @(posedge clk); #1 b = 1; end
  initial begin
    expect (@(posedge clk) a ##[1:3] b) done++; else errs++;
    #40;
    if (done != 1) begin
      errs++;
      $display("FAIL rng: expect did not complete (done=%0d)", done);
    end
  end
endmodule

// Leading delay `##2 b' -- unary form vpiUnaryCycleDelayOp.
module t3903_lead;
  import issue3903_pkg::*;
  logic clk = 0, b = 0;
  int done = 0;
  always #5 clk = ~clk;
  t3903_chk #(.want("(U 2 (L \"b\"))"), .tag("lead")) u_chk();
  initial begin @(posedge clk); #1 b = 1; end
  initial begin
    expect (@(posedge clk) ##2 b) done++; else errs++;
    #40;
    if (done != 1) begin
      errs++;
      $display("FAIL lead: expect did not complete (done=%0d)", done);
    end
  end
endmodule

// Unbounded range `a ##[1:$] b' -- `$' upper bound reads back as
// vpiUnboundedConst, printed `$'.
module t3903_unb;
  import issue3903_pkg::*;
  logic clk = 0, a = 1, b = 0;
  int done = 0;
  always #5 clk = ~clk;
  t3903_chk #(.want("(B 1 $ (L \"a\") (L \"b\"))"), .tag("unb")) u_chk();
  initial begin @(posedge clk); #1 b = 1; end
  initial begin
    expect (@(posedge clk) a ##[1:$] b) done++; else errs++;
    #40;
    if (done != 1) begin
      errs++;
      $display("FAIL unb: expect did not complete (done=%0d)", done);
    end
  end
endmodule

// Structural check: a bare repetition `b[*2]' is not a cycle delay,
// so the source graph preserves the repetition operator itself rather
// than flattening it into two plain operands or reporting an empty graph.
module t3903_rep;
  import issue3903_pkg::*;
  logic clk = 0, b = 1;
  int done = 0;
  always #5 clk = ~clk;
  t3903_chk #(.want("(R 0 2 2 (Q (L \"b\")))"), .tag("rep")) u_chk();
  initial begin
    expect (@(posedge clk) b[*2]) done++; else errs++;
    #40;
    if (done != 1) begin
      errs++;
      $display("FAIL rep: expect did not complete (done=%0d)", done);
    end
  end
endmodule

module top;
  import issue3903_pkg::*;
  t3903_fix u1();
  t3903_rng u2();
  t3903_lead u3();
  t3903_unb u4();
  t3903_rep u5();
  initial begin
    #100;
    if (errs == 0)
      $display("PASS: issue3903 source cycle-delay graph preserved (%0d checks)", checks);
    else
      $display("FAIL: issue3903 %0d errors", errs);
    $finish;
  end
endmodule
