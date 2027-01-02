// Parameterized sequence bodies with a declared local variable must keep
// the local binding and initializer across instantiation (IEEE 1800 16.8).
module issue4674_sequence_local_decl;
  bit clk = 0;
  int ready_hits = 0;
  int single_hits = 0;
  always #5 clk = ~clk;

  sequence ready_seq(bit sig);
    int ready = 2;
    @(posedge sig) (ready == 2) ##1 (ready == 2);
  endsequence

  sequence single_seq(bit sig);
    int ready = 2;
    @(posedge sig) (ready == 2);
  endsequence

  sequence plain_seq;
    int ready = 2;
    @(posedge clk) (ready == 2);
  endsequence

  cover property (ready_seq(clk)) ready_hits++;
  cover property (single_seq(clk)) single_hits++;
  cover property (plain_seq) single_hits++;

  initial begin
    #35;
    if (ready_hits != 2) $fatal(1, "ready hits %0d", ready_hits);
    if (single_hits != 6) $fatal(1, "single hits %0d", single_hits);
    $display("PASSED");
    $finish(0);
  end
endmodule
