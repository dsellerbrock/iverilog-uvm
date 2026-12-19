`timescale 1ns/1ns
module top;
  logic clk = 0, a = 0;
  always #5 clk = ~clk;
  pa: assert property (@(posedge clk) a)
    else $display("FAIL_ACTION t=%0t", $time);
  initial begin
    $ctl(645); // lock
    $ctl(620); // disable while locked: must not change status
    #20;       // failures at 5 and 15
    $ctl(646); // unlock
    $ctl(620); // disable applies now
    #20;       // no reports at 25 and 35
    a = 1;
    $ctl(621); // enable applies after unlock
    #20;       // successes at 45 and 55
    $rep;
    $finish;
  end
endmodule
