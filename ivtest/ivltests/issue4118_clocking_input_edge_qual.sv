`timescale 1ns/1ps
// Issue #4118 (part 1/2 of #3583): IEEE 1800-2017/2023 14.4 input-skew
// edge qualifiers. A clocking input with an edge qualifier is sampled at
// the qualified edge of the clock signal; the block clocking event arms
// the sample. Covers item overrides (negedge/posedge/edge), edge+delay
// (#2 from the qualified edge), and a qualifier equal to the clocking
// edge, which stays the plain block-event sample.
// Posedge clk at t=5,15,25,...; negedge at t=10,20,30,...
module issue4118_clocking_input_edge_qual_test;
  logic clk = 0;
  logic a = 0, g = 0, h = 0, e1 = 0, e2 = 0, q = 0;
  always #5 clk = ~clk;

  clocking cb1 @(posedge clk);
    input a;
    input negedge g;
  endclocking

  clocking cb2 @(negedge clk);
    input posedge h;
  endclocking

  clocking cb3 @(posedge clk);
    input edge e1;
    input negedge #2 e2;
  endclocking

  clocking cb4 @(posedge clk);
    input posedge q;
  endclocking

  initial begin
    #6;                       // t=6
    g = 1; e1 = 1; e2 = 1; // land before negedge@10
    #6;                       // t=12: negedge@10 sampled g/e1/e2
    h = 1;                    // land before posedge@15
    #1;                       // t=13
    if (cb1.g !== 1'b1 || cb3.e1 !== 1'b1 || cb3.e2 !== 1'b1 ||
	cb1.a !== 1'b0 || cb4.q !== 1'b0) begin
      $display("FAIL t=13 g=%b e1=%b e2=%b a=%b q=%b",
	       cb1.g, cb3.e1, cb3.e2, cb1.a, cb4.q);
      $finish;
    end
    #1;                       // t=14
    g = 0; e1 = 0; e2 = 0; q = 1;  // land before posedge@15
    #8;                       // t=22: posedge@15 sampled h/q; negedge@20 sampled g/e1/e2
    #1;                       // t=23
    if (cb1.g !== 1'b0 || cb3.e1 !== 1'b0 || cb3.e2 !== 1'b0 ||
	cb2.h !== 1'b1 || cb4.q !== 1'b1 || cb1.a !== 1'b0) begin
      $display("FAIL t=23 g=%b e1=%b e2=%b h=%b q=%b a=%b",
	       cb1.g, cb3.e1, cb3.e2, cb2.h, cb4.q, cb1.a);
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
