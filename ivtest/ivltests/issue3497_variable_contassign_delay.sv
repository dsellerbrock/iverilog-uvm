`timescale 1ns/1ns
module tb;
  logic a = 0;
  int dv = 3;
  wire z, k;
  assign #dv z = a;
  assign #3 k = a;
  initial begin
    #1 $display("1: z=%b k=%b", z, k);
    #3 $display("4: z=%b k=%b", z, k);
  end
endmodule
