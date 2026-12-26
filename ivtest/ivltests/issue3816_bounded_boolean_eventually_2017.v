`timescale 1ns/1ns
module issue3816_bounded_boolean_eventually;
  localparam int PLO = 1, PHI = 3;
  bit clk = 0, end_clk = 0;
  bit en_zero_pass, en_zero_fail, en_13, en_param, en_last, en_miss, en_wide;
  bit finish_disable = 0;
  logic [7:0] p_zero = '0, p_13 = '0, p_param = '0;
  logic [7:0] p_last = '0, p_miss = '0, wide = '0;

  int zero_pass_ok, zero_pass_fail;
  int zero_fail_ok, zero_fail_fail;
  int p13_passes, p13_fails;
  int param_passes, param_fails;
  int last_passes, last_fails;
  int miss_passes, miss_fails;
  int wide_passes, wide_fails;
  int weak_end_passes, weak_end_fails;
  int weak_masked_passes, weak_masked_fails;
  int strong_end_passes, strong_end_fails;
  int kill_passes, kill_fails;
  int disabled_passes, disabled_fails;

  a_zero_pass: assert property (@(posedge clk) disable iff (!en_zero_pass)
                                s_eventually[0:0] p_zero)
    zero_pass_ok++; else zero_pass_fail++;
  a_zero_fail: assert property (@(posedge clk) disable iff (!en_zero_fail)
                                s_eventually[0:0] p_zero)
    zero_fail_ok++; else zero_fail_fail++;
  a_13: assert property (@(posedge clk) disable iff (!en_13)
                         s_eventually[1:3] p_13)
    p13_passes++; else p13_fails++;
  a_param: assert property (@(posedge clk) disable iff (!en_param)
                            eventually[PLO:PHI] p_param)
    param_passes++; else param_fails++;
  a_last: assert property (@(posedge clk) disable iff (!en_last)
                           s_eventually[2:2] p_last)
    last_passes++; else last_fails++;
  a_miss: assert property (@(posedge clk) disable iff (!en_miss)
                           s_eventually[1:3] p_miss)
    miss_passes++; else miss_fails++;
  a_wide: assert property (@(posedge clk) disable iff (!en_wide)
                           s_eventually[0:0] wide)
    wide_passes++; else wide_fails++;

  a_weak_end: assert property (@(posedge end_clk) eventually[1:3] 1'b0)
    weak_end_passes++; else weak_end_fails++;
  a_weak_masked: assert property (@(posedge end_clk) eventually[1:3] 1'b0)
    weak_masked_passes++; else weak_masked_fails++;
  a_strong_end: assert property (@(posedge end_clk) s_eventually[1:3] 1'b0)
    strong_end_passes++; else strong_end_fails++;
  a_kill: assert property (@(posedge end_clk) s_eventually[1:3] 1'b0)
    kill_passes++; else kill_fails++;
  a_disabled: assert property (@(posedge end_clk) disable iff (finish_disable)
                               s_eventually[1:3] 1'b0)
    disabled_passes++; else disabled_fails++;

  task automatic tick;
    #5 clk = 1;
    #1 clk = 0;
    #1;
  endtask

  task automatic end_tick;
    #5 end_clk = 1;
    #1 end_clk = 0;
    #1;
  endtask

  initial begin
    #1;
    $assertvacuousoff(0, issue3816_bounded_boolean_eventually.a_weak_masked);

    p_zero = '0;
    en_zero_fail = 1;
    tick();
    en_zero_fail = 0;
    #1;
    if (zero_fail_ok != 0 || zero_fail_fail != 1)
      $fatal(1, "s_eventually[0:0] false sample: %0d/%0d",
             zero_fail_ok, zero_fail_fail);

    p_zero = '1;
    en_zero_pass = 1;
    tick();
    en_zero_pass = 0;
    #1;
    if (zero_pass_ok != 1 || zero_pass_fail != 0)
      $fatal(1, "s_eventually[0:0] pass arm: %0d/%0d",
             zero_pass_ok, zero_pass_fail);

    p_13 = '0;
    en_13 = 1;
    tick();
    tick();
    if (p13_passes != 0 || p13_fails != 0)
      $fatal(1, "bounded eventually resolved early: %0d/%0d",
             p13_passes, p13_fails);
    p_13 = '1;
    tick();
    if (p13_passes != 2 || p13_fails != 0)
      $fatal(1, "two aged starts must pass together: %0d/%0d",
             p13_passes, p13_fails);
    tick();
    if (p13_passes != 3 || p13_fails != 0)
      $fatal(1, "later true sample duplicated retired attempts: %0d/%0d",
             p13_passes, p13_fails);
    en_13 = 0;
    #1;

    p_param = '0;
    en_param = 1;
    tick();
    tick();
    if (param_passes != 0 || param_fails != 0)
      $fatal(1, "parameter range resolved early: %0d/%0d",
             param_passes, param_fails);
    p_param = '1;
    tick();
    if (param_passes != 2 || param_fails != 0)
      $fatal(1, "parameter range aged starts: %0d/%0d",
             param_passes, param_fails);
    tick();
    if (param_passes != 3 || param_fails != 0)
      $fatal(1, "parameter range later true sample: %0d/%0d",
             param_passes, param_fails);
    en_param = 0;
    #1;

    p_last = '0;
    en_last = 1;
    tick();
    tick();
    if (last_passes != 0 || last_fails != 0)
      $fatal(1, "single-tick window resolved early: %0d/%0d",
             last_passes, last_fails);
    p_last = '1;
    tick();
    if (last_passes != 1 || last_fails != 0)
      $fatal(1, "last-tick hit failed: %0d/%0d", last_passes, last_fails);
    en_last = 0;
    #1;

    p_miss = '0;
    en_miss = 1;
    tick();
    tick();
    tick();
    if (miss_passes != 0 || miss_fails != 0)
      $fatal(1, "elapsed window failed early: %0d/%0d",
             miss_passes, miss_fails);
    tick();
    if (miss_passes != 0 || miss_fails != 1)
      $fatal(1, "fully elapsed miss: %0d/%0d", miss_passes, miss_fails);
    en_miss = 0;
    #1;

    en_wide = 1;
    wide = 8'h80;
    tick();
    if (wide_passes != 1 || wide_fails != 0)
      $fatal(1, "wide nonzero sample: %0d/%0d", wide_passes, wide_fails);
    wide = 8'h00;
    tick();
    if (wide_passes != 1 || wide_fails != 1)
      $fatal(1, "wide zero sample: %0d/%0d", wide_passes, wide_fails);
    wide = 8'hxx;
    tick();
    if (wide_passes != 1 || wide_fails != 2)
      $fatal(1, "wide X sample: %0d/%0d", wide_passes, wide_fails);
    wide = 'z;
    tick();
    if (wide_passes != 1 || wide_fails != 3)
      $fatal(1, "wide Z sample: %0d/%0d", wide_passes, wide_fails);
    en_wide = 0;
    #1;

    end_tick();
    end_tick();
    if (weak_end_passes != 0 || weak_end_fails != 0 ||
        strong_end_passes != 0 || strong_end_fails != 0 ||
        kill_passes != 0 || kill_fails != 0 ||
        disabled_passes != 0 || disabled_fails != 0)
      $fatal(1, "unfinished attempts resolved before finish");
    $assertkill(0, issue3816_bounded_boolean_eventually.a_kill);
    $asserton(0, issue3816_bounded_boolean_eventually.a_kill);
    finish_disable = 1;
    #1;
    $finish(0);
  end

  final begin
    if (weak_end_passes != 2 || weak_end_fails != 0 ||
        weak_masked_passes != 0 || weak_masked_fails != 0 ||
        strong_end_passes != 0 || strong_end_fails != 2 ||
        kill_passes != 0 || kill_fails != 0 ||
        disabled_passes != 0 || disabled_fails != 0)
      $fatal(1, "wrong finish verdicts: weak %0d/%0d masked %0d/%0d strong %0d/%0d kill %0d/%0d disabled %0d/%0d",
             weak_end_passes, weak_end_fails,
             weak_masked_passes, weak_masked_fails,
             strong_end_passes, strong_end_fails,
             kill_passes, kill_fails,
             disabled_passes, disabled_fails);
    $display("PASS");
  end
endmodule
