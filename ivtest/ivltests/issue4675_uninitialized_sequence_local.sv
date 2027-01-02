// An uninitialized assertion local declaration must stay an assertion local
// and be diagnosed when read before assignment (IEEE 1800 16.10).
module issue4675_uninitialized_sequence_local;
  bit clk = 0;
  always #5 clk = ~clk;

  sequence uninit_param(bit sig);
    int ready;
    @(posedge sig) (ready == 2);
  endsequence

  sequence uninit_plain;
    int ready;
    @(posedge clk) (ready == 2);
  endsequence

  a: assert property (uninit_param(clk));
  b: assert property (uninit_plain);
endmodule
