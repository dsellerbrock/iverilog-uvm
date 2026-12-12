// IEEE 1800-2017/2023 10.10: the same declared-range rule applies to an
// array declared with a descending index range.
module top;
  int dsc[3:0];
  int fa[0:1];
  initial fa = {dsc[5:4]};
endmodule
