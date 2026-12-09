`timescale 1ns/1ps
/* IEEE 1800-2017/2023 15.5.3: each automatic activation owns its own event,
   so its @(e.triggered) waiters see only that activation's triggers and are
   not woken by end-of-slot expiration. */
class named_event_triggered_worker;
  virtual task run(input int id, input int first_at);
    event e;
    bit cancelled_woke = 0;
    int changes = 0;

    fork : cancelled_wait
      begin
        @(e.triggered);
        cancelled_woke = 1;
      end
    join_none
    #0 disable cancelled_wait;

    fork
      begin
        #first_at -> e;
        #2 -> e;
      end
    join_none

    // Armed while the property is 0, so the first trigger releases it.
    @(e.triggered);
    changes++;
    if ($time != first_at || !e.triggered)
      $fatal(1, "activation %0d first rise t=%0t", id, $time);

    // A fresh waiter armed after the reset catches the second trigger.
    #1;
    @(e.triggered);
    changes++;
    if ($time != first_at + 2 || !e.triggered)
      $fatal(1, "activation %0d second rise t=%0t", id, $time);

    if (changes != 2 || cancelled_woke)
      $fatal(1, "activation %0d changes=%0d cancelled=%0b",
             id, changes, cancelled_woke);
  endtask
endclass

module sv_named_event_triggered_automatic;
  named_event_triggered_worker worker;
  initial begin
    worker = new;
    fork
      worker.run(1, 1);
      worker.run(2, 2);
    join
    $display("PASS automatic @(e.triggered): isolated activations, next trigger, cancellation");
    $finish(0);
  end
  initial begin
    #9 $fatal(1, "automatic triggered-property watchdog");
  end
endmodule
