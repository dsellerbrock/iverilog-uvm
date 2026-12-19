// IEEE 1800-2017/2023 16.13.3: a grouped multiclock antecedent suffix is
// supported only with a fixed ##1 clock-flow boundary.
module issue4203_multiclock_suffix_unsupported;
  reg c = 0, d = 0, w = 1, x = 1, y = 0, z = 0, q = 0;
  assert property (@(posedge c) w ##1 (x ##1 @(posedge d) y) ##2 z |=> q);
endmodule
