`timescale 1ns/1ns
// IEEE 1800-2017/2023 14.16 and 4.4: a clocking drive is performed in the
// Re-NBA region, so it becomes visible before later program observations
// and never before earlier observations in the same time step.
interface bus_if(input logic clk);
  logic [7:0] plain = 0, cyc = 0;
  clocking cb @(posedge clk);
    output plain, cyc;
  endclocking
endinterface
// Defer the t25 report so its display order with the design checks is fixed.
module watch(input logic clk, bus_if bus);
  logic [7:0] sampled_plain, sampled_cyc;
  initial forever begin
    @(posedge clk);
    if ($time == 25) begin
      sampled_plain = bus.plain;
      sampled_cyc = bus.cyc;
      #3 $display("%0t program at 25: plain=%h cyc=%h", $time,
                  sampled_plain, sampled_cyc);
    end else begin
      $display("%0t program: plain=%h cyc=%h", $time, bus.plain, bus.cyc);
    end
  end
endmodule
module issue3475_clocking_drive_re_nba;
  logic clk = 0;
  bus_if bus(clk);
  always #5 clk = ~clk;
  watch w(clk, bus);
  initial begin
    @(bus.cb);
    bus.cb.plain <= 8'h11;
    bus.cb.cyc <= ##2 8'h22;
    @(bus.cb);
    @(bus.cb);
    $display("%0t design @(cb): cyc=%h", $time, bus.cyc);
    #1 $display("%0t design later: cyc=%h", $time, bus.cyc);
    #4 $finish;
  end
endmodule
