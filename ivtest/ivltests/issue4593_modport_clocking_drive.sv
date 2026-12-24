// IEEE 1800-2017/2023 14.16: legal synchronous clocking drives capture their
// RHS and land at the selected clocking event, directly and through a modport.
interface issue4593_bus_if(input logic clk);
  logic data = 0;
  clocking cb @(posedge clk);
    output data;
  endclocking
  modport mp(clocking cb);
endinterface

module issue4593_modport_clocking_drive;
  logic clk = 0;
  issue4593_bus_if bus(clk);
  virtual issue4593_bus_if vif;
  always #5 clk = ~clk;
  int errors = 0;

  task automatic check(input bit ok, input string what);
    if (!ok) begin
      $display("FAIL %s data=%b", what, bus.data);
      errors++;
    end
  endtask

  initial begin
    vif = bus;
    @(posedge clk); #2;
    vif.cb.data <= 1'b1;
    #1; check(bus.data === 1'b0, "direct plain immediate");
    @(posedge clk); #1; check(bus.data === 1'b1, "direct plain next edge");

    @(posedge clk); #2;
    vif.mp.cb.data <= 1'b0;
    #1; check(bus.data === 1'b1, "modport plain immediate");
    @(posedge clk); #1; check(bus.data === 1'b0, "modport plain next edge");

    @(vif.cb);
    vif.cb.data <= ##2 1'b1;
    #1; check(bus.data === 1'b0, "direct ##2 immediate");
    @(posedge clk); #1; check(bus.data === 1'b0, "direct ##2 one edge");
    @(posedge clk); #0; check(bus.data === 1'b0, "direct ##2 edge two pre");
    #1; check(bus.data === 1'b1, "direct ##2 landed");

    @(vif.cb);
    vif.mp.cb.data <= ##2 1'b0;
    #1; check(bus.data === 1'b1, "modport ##2 immediate");
    @(posedge clk); #1; check(bus.data === 1'b1, "modport ##2 one edge");
    @(posedge clk); #0; check(bus.data === 1'b1, "modport ##2 edge two pre");
    #1; check(bus.data === 1'b0, "modport ##2 landed");

    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
