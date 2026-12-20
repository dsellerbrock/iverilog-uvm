`timescale 1ns/1ps
// Issue #3837 (part 3/3 of #472): IEEE 1800-2017/2023 6.5 and 11.5.3.
// A procedural packed select into one word of a fixed unpacked array may
// mix with continuous drivers on disjoint bits, including a run-time
// selector, a different word at the same packed offset, and reversed
// elaboration order. Only overlapping bits of the same word conflict.
module issue3837_array_word_driver_prefix_test;
  logic a = 0, b = 0, c = 0;
  int pos = 2;

  logic [3:0] m1 [0:1];
  assign m1[0][0] = a;
  always_comb m1[0][1 +: 1] = b;
  always_comb m1[1] = c;

  logic [3:0] m2 [0:1][0:1];
  assign m2[0][1] = a;
  always_comb m2[0][0][pos +: 1] = b;
  always_comb m2[1][0] = c;

  logic [3:0] m3 [0:1];
  always_comb m3[1][3:0] = {2'b00, b, a};
  assign m3[0][0] = c;

  logic [3:0] m4 [0:1];
  always_comb m4[0][1 +: 1] = b;
  assign m4[0][0] = a;

  initial begin
    #1;
    if (m1[0][0] !== 1'b0 || m1[0][1] !== 1'b0 || m1[1] !== 4'b0000 ||
        m2[0][1] !== 4'b0000 || m2[0][0][pos] !== 1'b0 ||
        m2[1][0] !== 4'b0000 || m3[1] !== 4'b0000 ||
        m3[0][0] !== 1'b0 || m4[0][0] !== 1'b0 || m4[0][1] !== 1'b0) begin
      $display("FAIL init m1=%b m1_1=%b m2b=%b m2a=%b m3=%b m4=%b",
               m1[0][1:0], m1[1], m2[0][1], m2[0][0], m3[1], m4[0][1:0]);
      $finish;
    end
    a = 1; b = 1; c = 1;
    #1;
    if (m1[0][0] !== 1'b1 || m1[0][1] !== 1'b1 || m1[1] !== 4'b0001 ||
        m2[0][1] !== 4'b0001 || m2[0][0][pos] !== 1'b1 ||
        m2[1][0] !== 4'b0001 || m3[1] !== 4'b0011 ||
        m3[0][0] !== 1'b1 || m4[0][0] !== 1'b1 || m4[0][1] !== 1'b1) begin
      $display("FAIL hi m1=%b m1_1=%b m2b=%b m2a=%b m2_10=%b m3=%b m4=%b",
               m1[0][1:0], m1[1], m2[0][1], m2[0][0], m2[1][0],
               m3[1], m4[0][1:0]);
      $finish;
    end
    pos = 1;
    #1;
    if (m2[0][0][1] !== 1'b1 || m2[0][1] !== 4'b0001) begin
      $display("FAIL mov m2a=%b m2b=%b", m2[0][0], m2[0][1]);
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
