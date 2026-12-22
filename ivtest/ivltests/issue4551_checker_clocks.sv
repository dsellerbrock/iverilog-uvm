`timescale 1ns/1ns
// IEEE 1800-2017/2023 16.13.3, 16.14.6, 16.16, 17.3: checker default clocking
// resolves in the checker instance, and each segment of a multiclocked
// checker assertion adopts an actual clock that matches that segment.
module issue4551_checker_clocks;
  bit clk1 = 0, clk2 = 0, sel = 1, a = 1, b = 1, c = 1, ok = 1, en = 1;
  always #5 clk1 = ~clk1;
  always #7 clk2 = ~clk2;
  default clocking top_cb @(posedge clk1); endclocking
  sequence named_ab; @(posedge clk2) b ##1 c; endsequence
  checker default_scope_chk(sequence s, input logic ok, input logic cclk);
    default clocking cb @(posedge cclk); endclocking
    a1: assert property (s |-> ok)
      else $fatal(1, "checker default clocking did not resolve");
  endchecker
  checker multi_chk(event clk1, event clk2, sequence s, input logic a);
    p: assert property (@clk1 a |-> @clk2 s)
      else $fatal(1, "multiclocked event clock actual failed");
  endchecker
  checker multi_data_chk(input logic clk1, input logic clk2, sequence s,
                         input logic a);
    p: assert property (@(posedge clk1) a |-> @(posedge clk2) s)
      else $fatal(1, "multiclocked data clock actual failed");
  endchecker
  checker iff_chk(event clk, sequence s, input logic ok);
    p: assert property (@clk s |-> ok)
      else $fatal(1, "iff event actual failed");
  endchecker
  checker complex_chk(input logic sel, input logic clk1, input logic clk2,
                      sequence s, input logic a);
    p: assert property (@(sel ? clk1 : clk2) a |-> s)
      else $fatal(1, "complex clock actual failed");
  endchecker
  checker inferred_chk(sequence s, input logic ok, event clk = $inferred_clock);
    p: assert property (@clk s |-> ok)
      else $fatal(1, "inferred clock event actual failed");
  endchecker
  default_scope_chk u1(a ##1 b, ok, clk1);
  multi_chk u2(posedge clk1, posedge clk2, @(posedge clk2) a ##1 b, a);
  multi_chk u3(posedge clk1, posedge clk2, named_ab, a);
  multi_data_chk u4(clk1, clk2, @(posedge clk2) a ##1 b, a);
  iff_chk u5(posedge clk1 iff en, @(posedge clk1 iff en) a ##1 b, ok);
  complex_chk u6(sel, clk1, clk2, @(sel ? clk1 : clk2) b ##1 c, a);
  inferred_chk u7(a ##1 b, ok, );
  initial begin
    #120;
    $display("PASSED");
    $finish(0);
  end
endmodule
