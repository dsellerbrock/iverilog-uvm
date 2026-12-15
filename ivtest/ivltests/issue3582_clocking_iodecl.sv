// Issue #3582: clocking input/output declarations are VPI objects
// (vpiClockingIODecl, IEEE 1800-2017 37.46, 1800-2023 37.48) with a name,
// owning scope, direction, and referenced expression/net.
interface bus_if(input logic clk);
  logic data, ack, bidir;
  clocking cb @(posedge clk);
    default input #1 output #2;
    input data;
    output ack;
    inout bidir;
  endclocking
endinterface

module issue3582_clocking_iodecl;
  logic clk = 0;
  bus_if bif(clk);
  initial begin
    $prop3582_check;
    $finish;
  end
endmodule
