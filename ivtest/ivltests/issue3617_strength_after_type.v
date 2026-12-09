// IEEE 1800-2017/2023 6.6 (Syntax 6-2): a net drive strength must
// precede the data type; the historical post-type placement is rejected
// in the 2017/2023 editions (issue #3617).
module test;
  logic d = 1;
  wire logic (strong1, pull0) #5 q = d;
endmodule
