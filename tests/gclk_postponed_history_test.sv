// IEEE 1800-2017/2023 §§4.4.2.9, 16.5.1, 16.9.3-16.9.4.
// The only trigger of late_evt is in Reactive on global tick 5.
checker gclk_postponed_free_checker(logic clk);
  rand bit [31:0] value = 32'h1ace_4512;
  bit [31:0] previous = 32'h1ace_4512;
  free_history: assert property (@(posedge clk) $past_gclk(value) === previous)
    gclk_postponed_history_test.free_pass++;
  else
    gclk_postponed_history_test.free_fail++;
  always_ff @(posedge clk) previous <= value;
endchecker

module gclk_postponed_history_test;
  logic clk = 0;
  logic mixed = 0;
  integer tick = 0;
  event late_evt;
  int free_pass = 0;
  int free_fail = 0;
  gclk_postponed_free_checker free_var(clk);

  always #5 clk = ~clk;
  always @(posedge clk) begin
    tick <= tick + 1;
    if (tick == 4) mixed <= 1'b1;
  end

  global clocking gclk @(posedge clk); endclocking

  sequence tick_five;
    @(posedge clk) tick == 4;
  endsequence

  task automatic check(input bit ok, input string operand, input int step);
    if (!ok) begin
      $display("FAIL: %s at global tick %0d", operand, step);
      $fatal(1);
    end
  endtask

  late_trigger: cover property (@(posedge clk) tick == 4) begin
    -> late_evt;
    check($past_gclk(late_evt.triggered) === 1'b0,
          "same-slot Reactive read included tick 5", tick);
  end

  initial begin
    check($past_gclk({late_evt.triggered, tick_five.triggered, mixed}) === 3'b000,
          "default history", 0);
    for (int step = 1; step <= 6; step++) begin
      @(posedge clk);
      #1;
      check($past_gclk(late_evt.triggered) === (step == 5),
            "named-event history", step);
      check($past_gclk(tick_five.triggered) === (step == 5),
            "sequence history", step);
      check(mixed === (step >= 5), "live NBA value", step);
      check($past_gclk({late_evt.triggered, mixed}) === {step == 5, step > 5},
            "mixed Postponed and Preponed history", step);
    end
    check(free_pass == 6 && free_fail == 0,
          "active free checker history", tick);
    $display("PASS: global past retains Postponed triggered operands");
    $finish(0);
  end
endmodule
