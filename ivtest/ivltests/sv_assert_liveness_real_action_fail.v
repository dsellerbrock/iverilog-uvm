`timescale 1ns/1ns
module sv_assert_liveness_real_action_fail;
  bit clk = 0;
  default clocking cb @(posedge clk); endclocking

  bit en_main = 0, p_main = 0;
  int main_passes = 0, main_fails = 0;
  ap_main: assert property (disable iff (!en_main) s_eventually p_main)
    main_passes++; else main_fails++;

  bit en_delay = 0, p_delay = 0;
  int delay_passes = 0, delay_fails = 0;
  ap_delay: assert property (disable iff (!en_delay)
                             s_eventually[2:$] p_delay)
    delay_passes++; else delay_fails++;

  bit en_ov = 0, en_nov = 0;
  bit a_ov = 0, b_ov = 0, a_nov = 0, b_nov = 0;
  int ov_passes = 0, ov_fails = 0, nov_passes = 0, nov_fails = 0;
  ap_ov: assert property (disable iff (!en_ov) a_ov |-> s_eventually b_ov)
    ov_passes++; else ov_fails++;
  ap_nov: assert property (disable iff (!en_nov) a_nov |=> s_eventually b_nov)
    nov_passes++; else nov_fails++;

  task automatic tick;
    #5 clk = 1;
    #1 clk = 0;
    #1;
  endtask

  initial begin
    #1;

    // A true sample before the lower bound does not discharge a start.
    en_delay = 1;
    p_delay = 0;
    tick();
    p_delay = 1;
    tick();
    if (delay_passes != 0 || delay_fails != 0)
      $fatal(1, "s_eventually[2:$] matched before the window: %0d/%0d",
             delay_passes, delay_fails);
    tick();
    if (delay_passes != 1 || delay_fails != 0)
      $fatal(1, "s_eventually[2:$] eligible true sample: %0d/%0d",
             delay_passes, delay_fails);
    p_delay = 0;
    en_delay = 0;
    #1;

    // Same-tick true consequent distinguishes |-> from |=>.
    en_ov = 1;
    en_nov = 1;
    a_ov = 1;
    b_ov = 1;
    a_nov = 1;
    b_nov = 1;
    tick();
    if (ov_passes != 1 || ov_fails != 0)
      $fatal(1, "overlapped same-tick hit: %0d/%0d", ov_passes, ov_fails);
    if (nov_passes != 0 || nov_fails != 0)
      $fatal(1, "nonoverlapped same-tick hit passed: %0d/%0d",
             nov_passes, nov_fails);
    a_ov = 0; b_ov = 0; en_ov = 0;
    #1;
    tick();
    if (nov_passes != 1 || nov_fails != 0)
      $fatal(1, "nonoverlapped later hit: %0d/%0d",
             nov_passes, nov_fails);
    a_nov = 0; b_nov = 0; en_nov = 0;
    #1;

    // Forty pending attempts drain on one tick with no new start while Off.
    en_main = 1;
    p_main = 0;
    repeat (40) tick();
    if (main_passes != 0 || main_fails != 0)
      $fatal(1, "s_eventually resolved early: %0d/%0d",
             main_passes, main_fails);
    $assertoff(0, sv_assert_liveness_real_action_fail.ap_main);
    p_main = 1;
    tick();
    if (main_passes != 40 || main_fails != 0)
      $fatal(1, "cohort drain while Off: %0d/%0d",
             main_passes, main_fails);
    $asserton(0, sv_assert_liveness_real_action_fail.ap_main);
    p_main = 0;
    tick();
    tick();
    p_main = 1;
    tick();
    if (main_passes != 43 || main_fails != 0)
      $fatal(1, "re-armed cohort drain: %0d/%0d", main_passes, main_fails);
    p_main = 0;
    repeat (4) tick();
    if (main_passes != 43 || main_fails != 0)
      $fatal(1, "unmatched starts resolved early: %0d/%0d",
             main_passes, main_fails);
    $finish(0);
  end

  final begin
    if (main_passes != 43 || main_fails != 4 ||
        delay_passes != 1 || delay_fails != 0 ||
        ov_passes != 1 || ov_fails != 0 ||
        nov_passes != 1 || nov_fails != 0)
      $fatal(1, "wrong final counts: main %0d/%0d delay %0d/%0d ov %0d/%0d nov %0d/%0d",
             main_passes, main_fails, delay_passes, delay_fails,
             ov_passes, ov_fails, nov_passes, nov_fails);
    $display("PASS");
  end
endmodule
