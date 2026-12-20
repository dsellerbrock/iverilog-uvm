// Issue #4529: an explicit `automatic event` in an automatic scope must
// have a fresh synchronization identity for every activation.
module issue4529_explicit_automatic_event;
  int failures = 0;

  task automatic wait_event(input int id, input int delay);
    automatic event e;
    fork
      begin
        #(delay);
        -> e;
      end
      begin
        @(e);
        $display("wake %0d at %0t", id, $time);
      end
    join
  endtask

  task automatic wait_nested(input int id, input int delay);
    begin
      automatic event e;
      fork
        begin
          #(delay);
          -> e;
        end
        begin
          @(e);
          $display("nested %0d at %0t", id, $time);
        end
      join
    end
  endtask

  initial begin
    fork
      wait_event(1, 20);
      wait_event(2, 10);
    join
    if ($time != 20)
      failures++;

    fork
      wait_nested(3, 60);
      wait_nested(4, 50);
    join
    if ($time != 80)
      failures++;

    if (failures != 0)
      $fatal(1, "unexpected failures: %0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
