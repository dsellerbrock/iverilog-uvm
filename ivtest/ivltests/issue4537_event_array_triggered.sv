// Issue #4537: wait on a named-event array element .triggered property.
// Covers constant-element wait, already-triggered immediate completion,
// dynamic index re-arm, nonzero declared low bound, mixed scalar/array
// condition, and overlapping automatic event-array activations.
module issue4537_event_array_triggered;
  event e[2];
  event s;
  event low_e[4:5];
  int failures = 0;

  task automatic auto_wait(input int id);
    event local_e[2];
    fork
      begin
        wait (local_e[id].triggered);
        $display("auto id=%0d t=%0t", id, $time);
      end
      begin
        #(id + 1) -> local_e[id];
      end
    join
  endtask

  initial begin
    // Constant element: wake only when e[1] triggers at t=2.
    fork
      begin
        wait (e[1].triggered);
        $display("w1 t=%0t", $time);
      end
      begin
        #1 -> e[0];
        #1 -> e[1];
      end
    join
    if ($time != 2)
      failures++;

    // Trigger then wait in the same time step completes immediately.
    #1;
    -> e[0];
    wait (e[0].triggered);
    $display("imm t=%0t", $time);
    if ($time != 3)
      failures++;

    // Dynamic index changes re-arm the wait on the new element.
    #1;
    fork
      begin
        int i;
        i = 0;
        fork
          begin
            wait (e[i].triggered);
            $display("dyn i=%0d t=%0t", i, $time);
          end
          begin
            #1 i = 1;
            #1 -> e[1];
          end
        join
      end
    join
    if ($time != 6)
      failures++;

    // Declared range [4:5] maps e[5] to array offset 1 and e[4] to 0.
    #1;
    fork
      begin
        wait (low_e[5].triggered);
        if (low_e[5].triggered !== 1'b1 || low_e[4].triggered !== 1'b0)
          failures++;
        $display("low t=%0t", $time);
      end
      begin
        #1 -> low_e[5];
      end
    join
    if ($time != 8)
      failures++;

    // Mixed scalar/array boolean condition.
    #1;
    fork
      begin
        wait (s.triggered || e[1].triggered);
        $display("mix t=%0t", $time);
      end
      begin
        #1 -> e[1];
      end
    join
    if ($time != 10)
      failures++;

    // Overlapping automatic event-array activations stay independent.
    #1;
    fork
      auto_wait(0);
      auto_wait(1);
    join
    if ($time != 13)
      failures++;

    #1;
    if (failures != 0)
      $fatal(1, "failures=%0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
