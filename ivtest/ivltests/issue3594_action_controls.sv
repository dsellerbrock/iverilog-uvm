// IEEE 1800-2017/2023 39.5.2: vpi_control() pass/fail action controls.
// 633 disables both pass actions and 635 disables the fail action while
// callbacks still count every result. 634 and 636 re-enable them.
module issue3594_action_controls;
  reg clk = 0, a = 0;
  int passes = 0, fails = 0;
  always #5 clk = ~clk;

  ap: assert property (@(posedge clk) a)
        begin passes = passes + 1; $display("PASS_ACTION t=%0t", $time); end
      else begin fails = fails + 1; $display("FAIL_ACTION t=%0t", $time); end

  initial begin
    $ctl_init;
    #1 $ctl633;
    #18 a = 1;
    #17 $ctl634;
    $ctl635;
    #20 a = 0;
    #10 $ctl636;
    #11 $ctl_bad_handle;
    $ctl_report;
    $display("passes=%0d fails=%0d", passes, fails);
    if (passes == 2 && fails == 3)
      $display("PASSED");
    else
      $display("FAILED");
    $finish;
  end
endmodule
