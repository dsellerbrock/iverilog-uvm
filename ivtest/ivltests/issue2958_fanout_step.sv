// IEEE 1800-2023 39.4.2: per-attempt step callbacks for an endpoint
// fan-out implication report one step per attempt per tick across the
// antecedent slot and its consequence obligations. Consequence state ids
// start after the antecedent's states.
module issue2958_fanout_step;
  bit clk = 0, a = 0, b = 0, c = 0;
  always #5 clk = ~clk;
  p: assert property (@(posedge clk) a ##[1:2] b |=> c) else ;
  initial begin
    #1 $steps;
    a = 1;
    #10 a = 0; b = 1;
    #10 b = 0; c = 1;
    #10 c = 0;
    #10 $finish(0);
  end
endmodule
