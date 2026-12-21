// Issue #4535: wait_order with named-event array elements, including
// dynamic indices, nonzero declared low bounds, out-of-order failure,
// and independent automatic event arrays per activation.
module issue4535_wait_order_event_array;
  event e[2];
  event f[4:5];
  int i = 4, j = 5;
  int failures = 0;

  task automatic auto_worker(input int id, input int d1, input int d2,
                             input int reverse);
    event loc[2];
    fork
      begin
        wait_order(loc[0], loc[1])
          $display("auto ok %0d t=%0t", id, $time);
        else
          $display("auto fail %0d t=%0t", id, $time);
      end
      begin
        if (reverse) begin
          #(d1) -> loc[1];
          #(d2) -> loc[0];
        end else begin
          #(d1) -> loc[0];
          #(d2) -> loc[1];
        end
      end
    join
  endtask

  initial begin
    fork
      begin
        wait_order(e[0], e[1])
          $display("ok1 t=%0t", $time);
        else
          $display("fail1 t=%0t", $time);
      end
      begin #1 -> e[0]; #1 -> e[1]; end
    join
    if ($time != 2)
      failures++;

    #1;
    fork
      begin
        wait_order(e[0], e[1])
          $display("ok2 t=%0t", $time);
        else
          $display("fail2 t=%0t", $time);
      end
      begin #1 -> e[1]; #1 -> e[0]; end
    join
    if ($time != 5)
      failures++;

    #1;
    fork
      begin
        wait_order(f[i], f[j])
          $display("dyn ok t=%0t", $time);
        else
          $display("dyn fail t=%0t", $time);
      end
      begin #1 -> f[4]; #1 -> f[5]; end
    join
    if ($time != 8)
      failures++;

    #1;
    fork
      auto_worker(1, 1, 2, 0);
      auto_worker(2, 1, 4, 0);
      auto_worker(3, 1, 3, 1);
    join
    if ($time != 14)
      failures++;

    #1;
    if ($time != 15)
      failures++;
    if (failures != 0)
      $fatal(1, "failures=%0d", failures);
    $display("PASSED");
    $finish;
  end
endmodule
