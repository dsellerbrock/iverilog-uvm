// Issue #4536: wait_order with per-instance class event handles.
// Covers ordered success, out-of-order failure, object independence,
// and a mixed class/static operand list.
class issue4536_event_holder;
  event a, b;
endclass

module issue4536_wait_order_class_event;
  issue4536_event_holder c, d;
  event s;
  int failures = 0;
  initial begin
    c = new;
    d = new;
    fork
      begin
        wait_order(c.a, c.b)
          $display("ok1 t=%0t", $time);
        else
          $display("fail1 t=%0t", $time);
      end
      begin #1 -> c.a; #1 -> c.b; end
    join
    if ($time != 2)
      failures++;

    #1;
    fork
      begin
        wait_order(c.a, c.b)
          $display("ok2 t=%0t", $time);
        else
          $display("fail2 t=%0t", $time);
      end
      begin #1 -> c.b; #1 -> c.a; end
    join
    if ($time != 5)
      failures++;

    #1;
    fork
      begin
        wait_order(c.a)
          $display("ok3 t=%0t", $time);
        else
          $display("fail3 t=%0t", $time);
      end
      begin #1 -> d.a; #1 -> c.a; end
    join
    if ($time != 8)
      failures++;

    #1;
    fork
      begin
        wait_order(c.a, s)
          $display("ok4 t=%0t", $time);
        else
          $display("fail4 t=%0t", $time);
      end
      begin #1 -> c.a; #1 -> s; end
    join
    if ($time != 11)
      failures++;

    #1;
    if ($time != 12)
      failures++;
    if (failures != 0)
      $fatal(1, "failures=%0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
