// Issue #3583: clocking block default skews, edges, and event through VPI
// (IEEE 1800-2017 37.46, 1800-2023 37.48).
interface bus_if(input logic clk);
  logic data, ack;
  clocking cb @(posedge clk);
    default input #1 output #2;
    input data;
    output ack;
  endclocking
endinterface

module issue3583_clocking_props;
  logic clk = 0;
  bus_if bif(clk);
  initial begin
    $prop3583_check;
    $finish;
  end
endmodule
