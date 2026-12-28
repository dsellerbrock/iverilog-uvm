// IEEE 1800-2023 16.12.13: eventually takes a bounded range, and range bounds
// are non-negative with min <= max; `$' is only a legal upper bound for the
// strong s_eventually form as [0:$].
module issue3005_property_range_fail;
  bit clk, a;
  a1: assert property (@(posedge clk) eventually [2:$] (a));
  a2: assert property (@(posedge clk) eventually [-1:2] (a));
  a3: assert property (@(posedge clk) eventually [3:2] (a));
  a4: assert property (@(posedge clk) eventually [$:2] (a));
  localparam logic [63:0] FAR = 64'h8000_0000_0000_0000;
  a5: assert property (@(posedge clk) always [64'h9000_0000_0000_0000:FAR] (a));
endmodule
