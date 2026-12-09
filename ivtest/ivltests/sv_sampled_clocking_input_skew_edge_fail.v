// IEEE 1800-2017/2023 14.3-14.4 and 16.5.1: a clocking variable used in a
// concurrent assertion must have an effective input skew that is an
// implicit or explicit unqualified #1step. Error cases: an edge-only item
// skew, an input and an inout inheriting an edge-only block default, and a
// mapped #2 input reached through a static interface instance.
interface skew_map_if(input logic clk);
  logic m_raw = 1;
  clocking cb @(posedge clk);
    input #2 m = m_raw;
  endclocking
endinterface

module main;
  logic clk = 0;
  logic a, b;
  wire w;
  always #5 clk = ~clk;
  clocking cb_edge @(posedge clk);
    input edge a;
  endclocking
  clocking cb_default @(posedge clk);
    default input edge;
    input b;
    inout w;
  endclocking
  skew_map_if map_if(clk);
  assert property (@(posedge clk) cb_edge.a);
  assert property (@(posedge clk) cb_default.b);
  assert property (@(posedge clk) cb_default.w);
  assert property (@(posedge clk) map_if.cb.m);
endmodule
