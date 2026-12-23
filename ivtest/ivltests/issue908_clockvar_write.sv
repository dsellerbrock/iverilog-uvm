// IEEE 1800-2017/2023 14.16: an output clockvar may only be written by a
// synchronous nonblocking clocking drive.
interface issue908_bus_if;
  logic clk = 0, data;
  always #5 clk = ~clk;
  clocking cb @(posedge clk);
    default input #1step output #0;
    output data;
  endclocking
endinterface

module issue908_clockvar_write;
  issue908_bus_if bus();
  virtual issue908_bus_if vif;
  logic dclk = 0, data;
  always #5 dclk = ~dclk;
  clocking lcb @(posedge dclk);
    output data;
  endclocking

  initial begin
    vif = bus;
    @(vif.cb);
    vif.cb.data = 8'h01;
    vif.cb.data <= #4 8'h01;
    bus.cb.data = 8'h03;
    lcb.data = 8'h02;
    lcb.data <= #4 8'h02;
  end
endmodule
