`timescale 1ns/1ns
// IEEE 1800-2017/2023 16.12.2, 16.12.8, 16.12.15, 16.14.8:
// An explicitly strong multi-tick operand of iff/implies settles at the end
// of simulation; an explicit weak operand pending there does not fail.  A
// weak(a ##1 b) iff strong(a ##1 b) attempt with a true at the first tick
// therefore fails once, without advancing the clock, at finish.
module issue4062_strong_composite;
  bit clk = 0;
  bit a = 1;
  bit b = 0;
  integer fail_action = 0;
  integer pass_action = 0;

  always #5 clk = ~clk;

  mismatch: assert property (@(posedge clk) weak(a ##1 b) iff strong(a ##1 b))
    begin
      pass_action++;
      $display("PASS_ACTION_MISMATCH t=%0t", $time);
    end
    else begin
      fail_action++;
      $display("FAIL_ACTION_MISMATCH t=%0t", $time);
    end

  // A false antecedent with a pending strong consequent must not fail.
  vacuous: assert property (@(posedge clk) (a == 0) implies strong(b ##1 b))
    begin
      pass_action++;
      $display("PASS_ACTION_VACUOUS t=%0t", $time);
    end
    else begin
      fail_action++;
      $display("FAIL_ACTION_VACUOUS t=%0t", $time);
    end

  initial begin
    #10;	// after posedge 5, before the next clock tick
    $display("BEFORE_FINISH fail_action=%0d pass_action=%0d",
             fail_action, pass_action);
    $finish;
  end

  final begin
    if (fail_action == 1 && pass_action == 1) begin
      $display("ACTIONS fail_action=%0d pass_action=%0d",
               fail_action, pass_action);
      $display("PASSED");
    end
    else
      $display("FAILED fail_action=%0d pass_action=%0d",
               fail_action, pass_action);
  end
endmodule
