// IEEE 1800-2017/2023 37.25/37.27: vpiElemTypespec on a multidimensional
// packed array typespec returns the typespec with the leftmost range removed.
module top;
  logic [3:0][7:0] pv;
  logic signed [1:0][3:0] spv;
  bit [2:0][1:0] bpv;
  typedef logic [3:0][7:0] mat_t;
  mat_t mt;
  initial begin pv = 0; spv = 0; bpv = 0; mt = 0; end
endmodule
