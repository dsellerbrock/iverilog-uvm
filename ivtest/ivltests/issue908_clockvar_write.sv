// IEEE 1800-2017/2023 14.16: an output clockvar may only be written by a
// synchronous nonblocking clocking drive. The rule also applies through a
// modport, force/assign, task outputs, assignment expressions, and increments.
interface issue908_bus_if;
  logic clk = 0;
  logic [7:0] data, io;
  always #5 clk = ~clk;
  clocking cb @(posedge clk);
    default input #1step output #0;
    output data;
    inout io;
  endclocking
  modport mp(clocking cb);
endinterface

module issue908_clockvar_write;
  issue908_bus_if bus();
  virtual issue908_bus_if vif;
  logic dclk = 0;
  logic [7:0] data, x;
  always #5 dclk = ~dclk;
  clocking lcb @(posedge dclk);
    output data;
  endclocking
  task drive(output logic [7:0] d);
    d = 8'h07;
  endtask

  initial begin
    vif = bus;
    @(vif.cb);
    vif.cb.data = 8'h01;
    vif.cb.data <= #4 8'h01;
    bus.cb.data = 8'h03;
    lcb.data = 8'h02;
    lcb.data <= #4 8'h02;
    vif.mp.cb.data = 8'h04;
    vif.mp.cb.data <= #4 8'h04;
    force vif.cb.data = 8'h05;
    assign vif.cb.data = 8'h06;
    drive(vif.cb.data);
    x = (vif.cb.io = 8'h09);
    x = vif.cb.io++;
  end
endmodule
