// Issue #4074: automatic named-event array elements must have per-activation
// state (part 3/4 of #3579). Two overlapping calls of one automatic task each
// wait on and trigger the same declared array index in its own invocation at
// different times; a shared per-element store wakes call 2's waiter early.
// Also exercises indexed .triggered, a nonblocking trigger, and a static
// array control.
module issue4074_auto_event_array;

  event go1, go2;
  int failed = 0;

  task automatic check(input event go, int id, int trig_at);
    event ev[2];
    @(go);
    fork
      begin
        @(ev[0]);
        if ($time !== trig_at) begin
          failed++;
          $display("FAIL: call%0d woke at %0t, expected %0t", id, $time, trig_at);
        end
        if (!ev[0].triggered) begin
          failed++;
          $display("FAIL: ev[0].triggered false in call%0d", id);
        end
      end
      begin
        @(ev[1]);
        if ($time !== trig_at) begin
          failed++;
          $display("FAIL: call%0d nb woke at %0t, expected %0t", id, $time, trig_at);
        end
      end
      begin
        #(trig_at - $time);
        -> ev[0];
        ->> ev[1];
      end
    join
  endtask

  event sarr[2];
  int static_ok = 0;

  initial begin
    #5 -> go1;
    #15 -> go2;
  end

  initial begin
    check(go1, 1, 30);
  end

  initial begin
    check(go2, 2, 35);
    @(sarr[1]);
    if (sarr[1].triggered) static_ok = 1;
    else $display("FAIL: static sarr[1].triggered false");
  end

  initial #40 -> sarr[1];

  initial begin
    #50;
    if (failed == 0 && static_ok == 1) $display("PASS");
    else $display("FAIL: failed=%0d static_ok=%0d", failed, static_ok);
  end

endmodule
