// Issue #4532: read the named-event .triggered property through an event
// task formal, including wait (x.triggered) and automatic event context.
module issue4532_event_formal_triggered;
  event a;
  int failures = 0;

  task automatic read_static(input event x, input int expected, input int at);
    int got = x.triggered;
    $display("read_static %0d t=%0t", got, $time);
    if (got != expected || $time != at)
      failures++;
  endtask

  task automatic wait_static(input event x, input int id);
    wait (x.triggered);
    $display("wait_static %0d t=%0t", id, $time);
    if ($time != 5)
      failures++;
  endtask

  task automatic wait_auto(input event x, input int id, input int expected_at);
    wait (x.triggered);
    $display("wait_auto %0d t=%0t", id, $time);
    if ($time != expected_at)
      failures++;
  endtask

  task automatic auto_outer(input int id, input int wait_at, input int trig_at);
    event loc;
    fork
      begin
        #(wait_at) wait_auto(loc, id, 6 + trig_at);
      end
      begin
        #(trig_at) -> loc;
        $display("trig_auto %0d t=%0t", id, $time);
        if (loc.triggered !== 1'b1)
          failures++;
        wait_auto(loc, id, 6 + trig_at);
      end
    join
  endtask

  initial begin
    read_static(a, 0, 0);
    fork
      wait_static(a, 1);
      begin
        #5 -> a;
        $display("trig_static t=%0t", $time);
        read_static(a, 1, 5);
      end
    join
    #1 read_static(a, 0, 6);

    fork
      auto_outer(1, 2, 4);
      auto_outer(2, 1, 3);
    join

    if ($time != 10)
      failures++;
    if (failures != 0)
      $fatal(1, "failures=%0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
