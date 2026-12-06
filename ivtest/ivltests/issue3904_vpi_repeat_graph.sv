// #3904: every form below must survive as a VPI property expression
// graph. The C probe ($probe_repeat_graph) checks the operators, bounds
// and operand order; c_seq is the negative control separating a[*2] from
// a ##1 a. Inputs are held true so all assertions also run and pass.
module top;
  logic clk = 0;
  logic a = 1;
  logic b = 1;
  always #5 clk = ~clk;

  c_rep: assert property (@(posedge clk) a[*2]);
  c_rng: assert property (@(posedge clk) a[*2:3]);
  c_grp: assert property (@(posedge clk) (a ##1 b)[*2]);
  c_nc:  assert property (@(posedge clk) a[=2]);
  c_fm:  assert property (@(posedge clk) first_match(a ##1 b) ##0 b);
  c_got: assert property (@(posedge clk) a[->2] ##1 b);
  c_seq: assert property (@(posedge clk) a ##1 a);

  bit expect_done = 0;
  initial begin
    expect (@(posedge clk) a[*2]) expect_done = 1;
    else $fatal(1, "expect failed");
  end

  initial begin
    $probe_repeat_graph;
    repeat (6) @(posedge clk);
    if (!expect_done) $fatal(1, "expect did not complete");
    $display("ISSUE3904 PASSED");
    $finish;
  end
endmodule
