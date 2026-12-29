// IEEE 1800-2017/2023 16.8.1/16.9.2: named sequence formal delays resolve in
// every instance, after formal shortint conversion and overridable parameter
// substitution.
module issue4002_named_sequence_delay;
  bit clk = 0, x = 0, y = 0, z = 0;
  int cover_time = 0;
  always #5 clk = ~clk;

  sequence delay_only(shortint d1, d2);
    x ##d1 y ##d2 z;
  endsequence

  parameter int raw = 65538;

  // The raw int actual is converted to the shortint formal (65538 -> 2).
  // This chain has no repetition token; the named delays must still resolve
  // after substitution instead of being dropped as a window.
  cover property (@(posedge clk) delay_only(raw, 1))
    cover_time = $time;

  initial begin
    #4 x = 1;
    #10 x = 0; y = 1;
    #20 y = 0; z = 1;
    #30;
    if (cover_time != 35)
      $fatal(1, "named delay cover at %0t, expected 35", cover_time);
    $display("PASSED");
    $finish;
  end
endmodule
