// Issue #4285: IEEE 1800-2017/2023 25.7 requires the formal argument
// names in a modport import/export prototype to be the same as the
// formal argument names in the subprogram declaration it refers to.
// Here the import prototype names its formal "a" while the exported
// task bus.Read declares it "r", so elaboration must report an error.

interface eb;
  logic [7:0] data;
  modport slave(ref data, export Read);
  modport master(ref data, import task Read(input logic [7:0] a));
endinterface

module mem(eb.slave bus);
  task bus.Read(input logic [7:0] r);
    bus.data = r;
  endtask
endmodule

module cpu(eb.master bus);
  initial #1 bus.Read(8'd4);
endmodule

module top;
  eb i();
  mem m(i.slave);
  cpu c(i.master);
endmodule
