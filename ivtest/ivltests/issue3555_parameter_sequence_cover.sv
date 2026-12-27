// IEEE 1800-2017/2023 16.8.1/16.9.2: parameter-valued cycle delays and
// consecutive repetition bounds in a cover sequence, both through a named
// sequence declaration and directly from module parameters.
module issue3555_parameter_sequence_cover;
  bit clk = 0, x = 0, y = 0, z = 0;
  int named_covers = 0, finite_covers = 0, inline_covers = 0;
  always #5 clk = ~clk;

  sequence delay_arg_example (max, shortint delay1, delay2, min);
    x ##delay1 y[*min:max] ##delay2 z;
  endsequence

  sequence finite_arg_example (max, shortint delay1, delay2, min);
    x ##delay1 y[*min:max] ##delay2 z;
  endsequence

  parameter my_delay = 2;
  parameter L = 3;

  cover property (@(posedge clk)
                  delay_arg_example($, my_delay, my_delay - 1, 3))
    named_covers = named_covers + 1;

  cover property (@(posedge clk)
                  finite_arg_example(5, my_delay, my_delay - 1, 3))
    finite_covers = finite_covers + 1;

  cover property (@(posedge clk)
                  x ##my_delay y[*L:$] ##(my_delay - 1) z)
    inline_covers = inline_covers + 1;

  initial begin
    #1 x = 1;
    #12 x = 0;
    #7 y = 1;
    #30 y = 0;
    z = 1;
    #10 z = 0;
    #10;
    if (named_covers == 1 && finite_covers == 1 && inline_covers == 1)
      $display("PASSED\nnamed=1 finite=1 inline=1");
    else
      $display("FAILED named=%0d finite=%0d inline=%0d",
               named_covers, finite_covers, inline_covers);
    $finish;
  end
endmodule
