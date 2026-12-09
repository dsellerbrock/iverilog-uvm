// Positive control for issue #4170: once the generate block is instantiated,
// the same hierarchical reference must bind and read the real value.
module issue4170_active_generate_ref;
  parameter ENABLE = 1;
  if (ENABLE) begin : g
    logic [3:0] sig = 4'h5;
    task t;
      $display("task");
    endtask
  end
  initial begin
    for (int i = g.sig; i < 6; i = i + 1) $display("i=%0d", i);
    $display("sig=%0h", g.sig);
    g.t();
    $finish;
  end
endmodule
