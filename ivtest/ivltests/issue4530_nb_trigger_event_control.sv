// Issue #4530: a nonblocking event trigger with an event control must wait
// for that event control before scheduling the nonblocking trigger.
module issue4530_nb_trigger_event_control;
  int failures = 0;
  event e, f;
  logic clk = 0;

  always #5 clk = ~clk;

  initial begin
    fork
      begin
        @(e);
        $display("e t=%0t", $time);
        if ($time != 5)
          failures++;
      end
      begin
        @(f);
        $display("f t=%0t", $time);
        if ($time != 15)
          failures++;
      end
      begin
        ->> @(posedge clk) e;
        $display("issued e t=%0t", $time);
      end
      begin
        ->> repeat (2) @(posedge clk) f;
        $display("issued f t=%0t", $time);
      end
    join

    if ($time != 15)
      failures++;
    if (failures != 0)
      $fatal(1, "unexpected failures: %0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
