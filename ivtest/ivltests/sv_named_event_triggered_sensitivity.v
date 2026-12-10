`timescale 1ns/1ps
/* IEEE 1800-2017/2023 15.5.3: @(e.triggered) resumes on the next trigger
   observed while the property is 0. End-of-slot expiration is not a
   reevaluation point, so arming a waiter inside a trigger slot parks it. */
module sv_named_event_triggered_sensitivity;
  event e;
  int wakes = 0;
  bit finished = 0;
  int ordinary_wakes = 0;
  bit wait_saw_trigger = 0;
  bit cancelled_woke = 0;

  initial forever begin
    @(e);
    ordinary_wakes++;
  end

  initial begin
    wait (e.triggered);
    if ($time != 1 || !e.triggered)
      $fatal(1, "wait(e.triggered) changed behavior");
    wait_saw_trigger = 1;
  end

  initial begin
    fork : cancelled_property_wait
      begin
        @(e.triggered);
        cancelled_woke = 1;
      end
    join_none
    #0 disable cancelled_property_wait;
  end

  initial begin
    // Armed while e.triggered is 0: the t=1 trigger wakes this waiter.
    @(e.triggered);
    wakes++;
    if ($time != 1 || wakes != 1 || !e.triggered)
      $fatal(1, "first rise: t=%0t wakes=%0d value=%0b", $time, wakes, e.triggered);

    // A fresh waiter armed at t=2, after the slot expired, catches the
    // t=3 trigger.
    #1;
    @(e.triggered);
    wakes++;
    if ($time != 3 || wakes != 2 || !e.triggered)
      $fatal(1, "next-slot rise: t=%0t wakes=%0d value=%0b", $time, wakes, e.triggered);

    // A waiter armed at t=4 catches the t=5 NBA trigger.
    #1;
    fork
      begin
        @(e.triggered);
        wakes++;
        if ($time != 5 || wakes != 3 || !e.triggered)
          $fatal(1, "NBA rise: t=%0t wakes=%0d value=%0b", $time, wakes, e.triggered);
      end
      begin
        #1 ->> e;
      end
    join

    finished = 1;
    $display("PASS @(e.triggered): next trigger, later rise, NBA rise");
  end

  initial begin
    #1 -> e;
    #2 -> e;
  end


  initial begin
    #6;
    if (!finished || wakes != 3 || ordinary_wakes != 3
        || !wait_saw_trigger || cancelled_woke)
      $fatal(1, "watchdog: finished=%0b wakes=%0d ordinary=%0d wait=%0b cancelled=%0b",
             finished, wakes, ordinary_wakes, wait_saw_trigger, cancelled_woke);
  end
endmodule
