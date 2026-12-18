`timescale 1ns/1ns
module issue3591_assertion_reset;
  logic clk = 0, a = 1, b = 0;
  int fail_action = 0;
  always #5 clk = ~clk;

  pk: assert property (@(posedge clk) a ##2 b)
        else begin
          fail_action += 1;
          $display("FAIL_ACTION t=%0t", $time);
        end

  initial begin
    $reset_init;
    #7 $reset_assert;
    #33 $reset_report;
    $display("fail_action=%0d", fail_action);
    if (fail_action == 1)
      $display("PASSED");
    else
      $display("FAILED");
    $finish;
  end
endmodule
