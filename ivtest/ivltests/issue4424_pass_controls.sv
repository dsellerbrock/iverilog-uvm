// IEEE 1800-2017/2023 39.5.2: the exact-statement pass controls act on one
// assertion statement. `a |-> b' with a false antecedent is a vacuous
// success, so its user pass action runs only while the vacuous pass action
// is enabled. 637 turns that off and 638 turns the nonvacuous pass action
// back on, leaving the vacuous one off.
module issue4424_pass_controls;
  reg clk = 0, a = 0, b = 0;
  int passes = 0;
  always #1 clk = ~clk;

  ap: assert property (@(posedge clk) a |-> b)
        passes = passes + 1;
      else $display("FAIL at %0t", $time);

  initial begin
    $ctl_disable_vacuous;
    $ctl_bad_handle;
    #4 a = 1; b = 1;
    #2 $ctl_enable_nonvacuous;
    #2 a = 0;
    #2 $display("passes=%0d", passes);
    if (passes == 2)
      $display("PASSED");
    else
      $display("FAILED");
    $finish;
  end
endmodule
