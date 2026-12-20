// Issue #4533: wait_order through event task formals, mixed static and
// formal operands, ordered failure, and overlapping automatic activations.
module issue4533_wait_order_event_formal;
  event a, b, c;
  int failures = 0;

  task automatic wait_pair(input event x, input event y, input int id,
                           input int expected);
    int ok = 0;
    wait_order(x, y) begin
      ok = 1;
      $display("ok %0d t=%0t", id, $time);
    end else begin
      $display("fail %0d t=%0t", id, $time);
    end
    if ($time != expected)
      failures++;
    if (id == 1 && !ok)
      failures++;
    if (id == 2 && ok)
      failures++;
  endtask

  task automatic wait_mixed(input event x, input event y);
    wait_order(c, x, y) $display("mixed ok t=%0t", $time);
    else $display("mixed fail t=%0t", $time);
    if ($time != 12)
      failures++;
  endtask

  task automatic wait_single(input event x);
    wait_order(x) $display("single ok t=%0t", $time);
    else $display("single fail t=%0t", $time);
    if ($time != 18)
      failures++;
  endtask

  task automatic auto_waiter(input event x, input event y, input int id,
                             input int expected);
    wait_order(x, y) $display("auto ok %0d t=%0t", id, $time);
    else $display("auto fail %0d t=%0t", id, $time);
    if ($time != expected)
      failures++;
  endtask

  task automatic auto_outer(input int id, input int trigger_x,
                            input int trigger_y);
    event x, y;
    fork
      begin
        #(trigger_x) -> x;
      end
      begin
        #(trigger_y) -> y;
      end
      begin
        if (id == 3)
          #(trigger_y - 1) auto_waiter(x, y, id, 12 + trigger_y);
        else
          auto_waiter(x, y, id, 12 + trigger_y);
      end
    join
  endtask

  initial begin
    fork
      wait_pair(a, b, 1, 4);
      begin #2 -> a; #2 -> b; end
    join
    #1;

    fork
      wait_pair(a, b, 2, 7);
      begin #2 -> b; end
    join
    #1;

    fork
      wait_mixed(a, b);
      begin #2 -> c; #1 -> a; #1 -> b; end
    join

    fork
      auto_outer(1, 2, 4);
      auto_outer(2, 1, 6);
      auto_outer(3, 5, 3);
    join

    -> a;
    wait_single(a);
    #1;
    if ($time != 19)
      failures++;
    if (failures != 0)
      $fatal(1, "failures=%0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
