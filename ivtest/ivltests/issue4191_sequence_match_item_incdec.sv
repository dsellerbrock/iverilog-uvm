module issue4191_sequence_match_item_incdec;
  bit clk = 0;
  int passes = 0, failures = 0;
  initial begin
    repeat (6) #5 clk = ~clk;
  end

  sequence updates(local input int value, trace);
    (value == 1, value++, trace = value, value *= 3, --value,
     trace = 10*trace + value, ++value, trace = 10*trace + value,
     value--, trace = 10*trace + value)
    ##1 (value == 5 && trace == 2565);
  endsequence

  assert property (@(posedge clk) updates(1, 0))
    passes++;
  else
    failures++;

  initial begin
    #16;
    $display("UPDATES %0d %0d", passes, failures);
    $display("DONE");
  end
endmodule
