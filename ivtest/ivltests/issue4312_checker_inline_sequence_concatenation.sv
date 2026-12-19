`timescale 1ns/1ns
// IEEE 1800-2017/2023 17.2, 17.3, 16.8.1, 16.9: a sequence actual in a
// concatenation keeps the incoming delay of its inline sequence and the
// checker assertion's outgoing delay, so the cover endpoint is exact.
checker concatenation_chk(event clk, sequence s, input logic c,
                          output int hits = 0, output time hit_time);
  c_cat: cover property (@clk s ##2 c)
    begin hits += 1; hit_time = $time; end
endchecker

module issue4312_checker_inline_sequence_concatenation;
  bit clk = 0, a = 1, b = 1, c = 0;
  sequence named_ab;
    @(posedge clk) a ##1 b;
  endsequence

  initial begin
    #5 clk = 1; #5 clk = 0;
    #5 clk = 1; #5 clk = 0;
    #5 clk = 1; #5 clk = 0;
    #5 clk = 1; #5 clk = 0;
    #5 clk = 1; #5 clk = 0;
  end

  int hits_i, hits_n;
  time hit_time_i, hit_time_n;
  concatenation_chk u_inline(posedge clk, a ##1 b, c,
                             hits_i, hit_time_i);
  concatenation_chk u_named(posedge clk, named_ab, c,
                            hits_n, hit_time_n);

  initial begin
    #19 b = 0;
    #1 c = 1;
    #21 c = 0;
    #9;
    if (hits_i !== 1 || hit_time_i !== 35)
      $fatal(1, "inline concatenation hits=%0d at %0t",
             hits_i, hit_time_i);
    if (hits_n !== 1 || hit_time_n !== 35)
      $fatal(1, "named concatenation hits=%0d at %0t",
             hits_n, hit_time_n);
    $display("concatenation ok inline=%0d/%0t named=%0d/%0t",
             hits_i, hit_time_i, hits_n, hit_time_n);
    $finish(0);
  end
endmodule
