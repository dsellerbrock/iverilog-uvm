// IEEE 1800-2017/2023 16.8.1(b): an event formal without a default needs an
// actual; an empty slot does not satisfy it.
module t;
  logic clk = 0, a = 1;
  sequence s(event ev, logic x);
    @(ev) x;
  endsequence

  ap: assert property (s(, a));
endmodule
