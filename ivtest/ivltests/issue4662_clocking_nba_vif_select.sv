// IEEE 1800-2017/2023 14.15, 9.4.5, and 4.9.4: an event-controlled
// nonblocking assignment captures its destination and event selectors,
// including through a virtual interface modport clocking input.
`timescale 1ns/1ps
interface issue4662_if;
  logic clk;
  logic [3:0] d;
  clocking cb @(posedge clk);
    input d;
  endclocking
  modport mp(clocking cb, inout clk, inout d);
endinterface

module issue4662_clocking_nba_vif_select;
  bit clk = 0;
  int i = 0;
  bit [3:0] q = 0;
  int errors = 0;
  issue4662_if bus();
  virtual issue4662_if.mp vif;

  always #5 clk = ~clk;
  always @(clk) bus.clk = clk;

  task automatic check(input bit ok, input string what);
    if (!ok) begin
      $display("FAILED %s at %0t", what, $time);
      errors += 1;
    end
  endtask

  initial begin
    vif = bus;
    vif.d = 0;
    i = 0;
    q = 0;
    fork
      q <= @(posedge vif.cb.d[i]) 4'hA;
      begin
        #1 i = 3;
        @(negedge clk); vif.d = 4'b1000;
        @(posedge clk); #1;
        check(q == 0, "retargeted");
        @(negedge clk); vif.d = 4'b1001;
        @(posedge clk); #1;
        check(q == 4'hA, "missed selected edge");
      end
    join
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end

  initial #200 $fatal(1, "timeout");
endmodule
