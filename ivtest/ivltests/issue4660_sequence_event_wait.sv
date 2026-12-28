module issue4660_sequence_event_wait;
  bit clk = 0;
  bit a = 0, b = 0, c = 0;
  integer first_wait = -1;
  integer late_wait = -1;
  integer late2_wait = -1;
  integer again_wait = -1;

  always #5 clk = ~clk;

  sequence abc;
    @(posedge clk) a ##1 b ##1 c;
  endsequence

  initial begin
    fork
      begin
        @abc;
        first_wait = $time;
        @(abc);
        again_wait = $time;
      end
      begin
        #20;
        @abc;
        late_wait = $time;
      end
      begin
        #21;
        @abc;
        late2_wait = $time;
      end
      begin
        #10 a = 1;
        #10 b = 1;
        #10 c = 1;
      end
    join

    if (first_wait != 35 || late_wait != 35 || late2_wait != 35
        || again_wait != 45)
      $fatal(1, "sequence event times: %0d %0d %0d %0d", first_wait,
             late_wait, late2_wait, again_wait);

    $display("PASS: %0d %0d %0d %0d", first_wait, late_wait, late2_wait,
             again_wait);
    $finish;
  end
endmodule
