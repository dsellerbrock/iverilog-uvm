// Issue #4074 (part 3/4 of #3579): an AUTOMATIC named-event array must keep
// one element state per activation (IEEE 1800-2017 6.20/6.21, 1800-2023
// 6.20; vpiAutomatic 37.41/37.43). Two overlapping calls of one automatic
// task wait on and trigger the same declared array index at different
// times; with shared element storage the second wait is satisfied by the
// first call's trigger and wakes early.
module issue4074_auto_event_array;

  event go1, go2, go_reuse_a, go_reuse_b;
  int failed = 0;

  // Each activation owns `ev', whose element queues must be private.
  task automatic wait_pair(input event go, input int id, input int trig_at);
    event ev[2];
    @(go);
    fork
      begin
        @(ev[0]);
        if ($time !== trig_at) begin
          failed++;
          $display("FAIL: call%0d ev[0] woke at %0t, expected %0t", id, $time, trig_at);
        end
        if (!ev[0].triggered) begin
          failed++;
          $display("FAIL: call%0d ev[0].triggered false", id);
        end
      end
      begin
        @(ev[1]);                       // nonblocking trigger below
        if ($time !== trig_at) begin
          failed++;
          $display("FAIL: call%0d ev[1] woke at %0t, expected %0t", id, $time, trig_at);
        end
        if (!ev[1].triggered) begin
          failed++;
          $display("FAIL: call%0d ev[1].triggered false", id);
        end
      end
      begin
        #(trig_at - $time);
        -> ev[0];                       // blocking trigger
        ->> ev[1];                      // nonblocking trigger
      end
    join
  endtask

  // Mode 0 queues a delayed nonblocking trigger on its own element and
  // exits; mode 1 waits on the same declared element in another activation.
  // The delivery queued by mode 0 must not wake mode 1, even if the exited
  // activation's storage is reused.
  task automatic reuse(input event go, input int mode, input int when);
    event ev[2];
    @(go);
    if (mode == 0)
      ->> #20 ev[0];
    else begin
      fork
        begin
          @(ev[0]);
          if ($time !== when) begin
            failed++;
            $display("FAIL: reused activation woke at %0t, expected %0t", $time, when);
          end
        end
        begin
          #(when - $time) -> ev[0];
        end
      join
    end
  endtask

  event sarr[2];                        // static array control
  int static_ok = 0;

  initial begin
    #5  -> go1;
    #10 -> go2;
    #25 -> go_reuse_a;                  // t=40
    #10 -> go_reuse_b;                  // t=50
  end

  initial wait_pair(go1, 1, 30);
  initial wait_pair(go2, 2, 35);

  initial reuse(go_reuse_a, 0, 0);      // queues for t=60, then exits
  initial reuse(go_reuse_b, 1, 75);     // must wake only at 75

  initial begin
    @(sarr[1]);
    if (sarr[1].triggered) static_ok = 1;
    else begin
      failed++;
      $display("FAIL: static sarr[1].triggered false");
    end
  end

  initial #90 -> sarr[1];

  initial begin
    #100;
    if (failed == 0 && static_ok == 1) $display("PASS");
    else $display("FAIL: failed=%0d static_ok=%0d", failed, static_ok);
    $finish;
  end

endmodule
