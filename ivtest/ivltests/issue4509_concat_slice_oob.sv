// IEEE 1800-2017/2023 10.10: a fixed-array slice used as an item of an
// unpacked array concatenation contributes only elements inside the source
// array's declared index range. An out-of-range constant slice is rejected.
module top;
  int src[0:3];
  int fa[0:1];
  initial fa = {src[5:6]};
endmodule
