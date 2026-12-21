// Issue #4119: expose the declared event control of each VPI clocking block
// (IEEE 1800-2017 14.3/37.46, 1800-2023 37.48).
interface clock_if #(parameter int ID = 0)
  (input logic clk, input logic en, input logic d);
  event ev;
  logic g;
  clocking cb_pos @(posedge clk iff en);
    input d;
  endclocking
  clocking cb_named @(ev iff g);
    input d;
  endclocking
  clocking cb_val @(d);
    input d;
  endclocking
  clocking cb_or @(negedge clk or edge g or d iff en);
    input d;
  endclocking
endinterface

module issue4119_clocking_event;
  logic clk = 0, en = 1, d = 0, g = 0;
  clock_if #(.ID(1)) i0(clk, en, d);
  clock_if #(.ID(2)) i1(clk, en, d);
  generate
    if (1) begin : gen
      clocking gcb @(posedge clk);
        input d;
      endclocking
    end
  endgenerate
  initial begin
    #0;
    $prop4119_check;
    $finish;
  end
endmodule
