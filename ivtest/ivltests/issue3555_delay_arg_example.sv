module t;
  bit clk = 0, x = 1, y = 1, z = 1;
  always #5 clk = ~clk;
  sequence delay_arg_example (max, shortint delay1, delay2, min); x ##delay1 y[*min:max] ##delay2 z; endsequence
  parameter my_delay=2;
  cover property (@(posedge clk) delay_arg_example($, my_delay, my_delay-1, 3)) $display("COVER %0t", $time);
  initial #60 $finish;
endmodule
