// IEEE 1800-2017/2023 16.8.1(b): an event formal has no Boolean value.
module t;
  logic clk = 0, a = 1;

  sequence s(event e, logic x);
    @(e) x && e;
  endsequence

  ap: assert property (s(posedge clk, a));
endmodule
