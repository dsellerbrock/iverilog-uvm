// Issue #4531: a nonblocking event trigger through an event task formal
// must wait for its delay/event control and preserve automatic event context.
module issue4531_nb_trigger_event_formal;
  event e, f, g;
  logic clk = 0;
  int failures = 0;

  always #5 clk = ~clk;

  task automatic fire_delay(input event x);
    ->> #2 x;
  endtask

  task automatic fire_now(input event x);
    ->> x;
  endtask

  task automatic fire_repeat(input event x);
    ->> repeat (2) @(posedge clk) x;
  endtask

  task automatic auto_worker(input event x, input int id);
    ->> #2 x;
    $display("issued %0d t=%0t", id, $time);
  endtask

  task automatic auto_outer(input int id);
    event loc;
    fork
      begin
        @(loc);
        $display("got %0d t=%0t", id, $time);
        if ($time != id + 17)
          failures++;
      end
      begin
        #id auto_worker(loc, id);
      end
    join
  endtask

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
        if ($time != 0)
          failures++;
      end
      begin
        @(g);
        $display("g t=%0t", $time);
        if ($time != 15)
          failures++;
      end
      begin
        #3 fire_delay(e);
        $display("issued e t=%0t", $time);
      end
      begin
        fire_now(f);
        $display("issued f t=%0t", $time);
      end
      begin
        fire_repeat(g);
        $display("issued g t=%0t", $time);
      end
    join

    fork
      auto_outer(1);
      auto_outer(2);
    join

    if ($time != 19)
      failures++;
    if (failures != 0)
      $fatal(1, "unexpected failures: %0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
