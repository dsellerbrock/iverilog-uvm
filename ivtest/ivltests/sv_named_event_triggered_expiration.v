`timescale 1ns/1ps
/* IEEE 1800-2017/2023 15.5.3: end-of-slot expiration is not a reevaluation
   point for @(e.triggered), so a waiter armed inside the trigger slot must
   stay blocked until the next trigger, which does release it. */
module sv_named_event_triggered_expiration;
  event e;
  int low_wakes = 0;
  int fresh_wakes = 0;
  int high_wakes = 0;
  int parked_wakes = 0;
  bit cancelled_woke = 0;

  // Armed while the property is 0: the t=1 trigger wakes it.
  initial begin
    @(e.triggered);
    low_wakes++;
    if ($time != 1 || !e.triggered)
      $fatal(1, "low waiter: t=%0t value=%0b", $time, e.triggered);
  end

  // Armed inside the t=1 trigger slot: expiration at t=1 must not wake it;
  // the next trigger at t=3 must.
  initial begin
    #1;
    -> e;
    #0;
    @(e.triggered);
    high_wakes++;
    if ($time != 3 || !e.triggered)
      $fatal(1, "high waiter: t=%0t value=%0b", $time, e.triggered);
  end

  // A fresh waiter armed at t=2, after the reset, catches the t=3 NBA pulse.
  initial begin
    #2;
    if (e.triggered)
      $fatal(1, "property did not reset at t=2");
    @(e.triggered);
    fresh_wakes++;
    if ($time != 3 || !e.triggered)
      $fatal(1, "fresh waiter: t=%0t value=%0b", $time, e.triggered);
  end

  // Cancelling a parked waiter must not wake it or corrupt its list.
  initial begin
    #1;
    #0;
    fork : parked_cancel
      begin
        @(e.triggered);
        parked_wakes++;
      end
    join_none
    #0 disable parked_cancel;
  end

  // Cancelling a waiter armed at 0 must keep it from waking.
  initial begin
    fork : low_cancel
      begin
        @(e.triggered);
        cancelled_woke = 1;
      end
    join_none
    #0 disable low_cancel;
  end

  initial begin
    #1;
    #2 ->> e;
  end

  initial begin
    #4;
    if (low_wakes != 1 || fresh_wakes != 1 || high_wakes != 1
        || parked_wakes != 0 || cancelled_woke)
      $fatal(1, "watchdog low=%0d fresh=%0d high=%0d parked=%0d cancelled=%0b",
             low_wakes, fresh_wakes, high_wakes, parked_wakes, cancelled_woke);
    $display("PASS expiration wake suppressed until next trigger: low=1 fresh=1 high=1 cancelled=0");
    $finish(0);
  end
endmodule
