`timescale 1ns/1ps
/* IEEE 1800-2017/2023 9.4.2, 15.5.3: an always process or loop that re-arms
   @(e.triggered) while the property is true must wake on the next trigger. */
module issue3688_event_triggered_always;
  event e;
  int ordinary = 0;
  int transitions = 0;

  always @(e) ordinary++;
  always @(e.triggered) transitions++;

  class automatic_worker;
    int changes = 0;
    task run(input int first);
      event local_event;
      fork
        begin
          repeat (2) begin
            @(local_event.triggered);
            changes++;
          end
        end
        begin
          #first -> local_event;
          #2 -> local_event;
        end
        begin
          #(first + 3);
          if (changes != 2)
            $fatal(1, "automatic @(e.triggered) watchdog changes=%0d", changes);
        end
      join
      if (changes != 2)
        $fatal(1, "automatic @(e.triggered) changes=%0d", changes);
    endtask
  endclass

  automatic_worker worker;
  initial begin
    worker = new;
    fork
      worker.run(1);
      begin
        #1 -> e;
        #2 -> e;
      end
    join
    #1;
    if (ordinary != 2 || transitions != 2 || worker.changes != 2)
      $fatal(1, "ordinary=%0d transitions=%0d automatic=%0d",
             ordinary, transitions, worker.changes);
    $display("PASS @(e.triggered) rearm: ordinary=%0d transitions=%0d automatic=%0d",
             ordinary, transitions, worker.changes);
    $finish(0);
  end
endmodule
