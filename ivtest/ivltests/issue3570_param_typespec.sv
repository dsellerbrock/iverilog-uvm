// IEEE 1800-2017/2023 37.51/37.53: value parameters expose vpiTypespec.
module top;
  parameter integer A = 1;
  parameter byte B = 2;
  localparam logic [3:0] L = 4'h5;
  parameter real R = 1.5;
  parameter string S = "x";
  initial #1 $finish;
endmodule
