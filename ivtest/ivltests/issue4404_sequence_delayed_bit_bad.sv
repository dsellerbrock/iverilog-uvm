// IEEE 1800-2017/2023 16.8.1: a sequence actual cannot bind to a data formal.
module top;
  logic clk = 0, a = 0, b = 0;
  sequence sbit(logic x);
    x;
  endsequence
  ap: assert property (@(posedge clk) sbit(a ##1 b));
endmodule
