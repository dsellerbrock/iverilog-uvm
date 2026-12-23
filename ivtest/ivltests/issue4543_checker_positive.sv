`timescale 1ns/1ns
// IEEE 1800-2017/2023 16.9.6, 16.13.3, 17.2, 17.3:
// checker temporal actuals keep the checker clock, nested clocks normalize,
// legal sequence forms stay sequences, and '$' actuals form unbounded ranges.
module issue4543_checker_positive;
  bit clk = 0, c0 = 0, c1 = 0, c2 = 0;
  logic a = 1, b = 1, d = 1, e = 1;
  always #5 clk = ~clk;
  always #3 c0 = ~c0;
  always #5 c1 = ~c1;
  always #7 c2 = ~c2;
  checker c_mc(sequence s);
    cover property (@(posedge c1) s) $display("hit %0t", $time);
  endchecker
  checker c_nest(sequence s);
    cover property (@(posedge c1) s) $display("nest %0t", $time);
  endchecker
  checker c_within(sequence s);
    assert property (@(posedge clk) s);
  endchecker
  checker c_range(max);
    default clocking @(posedge clk); endclocking
    cover property (a ##[1:max] b);
  endchecker
  c_mc u_mc(a ##1 @(posedge c2) b);
  cover property (@(posedge c1) a ##1 @(posedge c2) b)
    $display("ref %0t", $time);
  c_nest u_nest(@(posedge c0) (@(posedge c1) a ##1 @(posedge c2) b));
  cover property (@(posedge c1) a ##1 @(posedge c2) b)
    $display("nref %0t", $time);
  c_within u_within(.s(@(posedge clk) (a within (b ##1 d)) and e));
  c_range u_range_named(.max($));
  c_range u_range_pos($);
  initial begin
    #70;
    $display("issue4543 done");
    $finish(0);
  end
endmodule
