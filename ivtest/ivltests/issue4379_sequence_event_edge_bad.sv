// IEEE 1800-2017/2023 16.8.1(b): the event actual already names the whole
// event expression, so a clocking event shall not add another edge qualifier.
module t;
  logic clk = 0, a = 1;

  sequence s(event e, logic x);
    @(posedge e) x;
  endsequence

  ap: assert property (s(clk, a));
endmodule
