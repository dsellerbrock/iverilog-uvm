`timescale 1ns/1ns
// IEEE 1800-2017/2023 11.4.3, 11.5.3, 17.3: repeat event controls on
// blocking and nonblocking assignments use live array-word and indexed
// part-select counts without a VPI module.
module issue4548_repeat_runtime;
  bit clk = 0;
  always #5 clk = ~clk;
  logic [3:0] words [0:3];
  logic [7:0] v_part, v_sys;
  int i = 1;
  logic q_nba_words, q_blk_words, q_nba_part, q_blk_part;
  logic q_cast, q_sys, q_zero, q_one;

  initial begin
    words[1] = 4'd2;
    v_part = 8'b0000_0100;
    v_sys = 8'b0000_0010;
    fork
      begin q_nba_words <= repeat (words[i]) @(posedge clk) 1'b1; end
      begin q_blk_words = repeat (words[i]) @(posedge clk) 1'b1; end
      begin q_nba_part <= repeat (v_part[i +: 2]) @(posedge clk) 1'b1; end
      begin q_blk_part = repeat (v_part[i +: 2]) @(posedge clk) 1'b1; end
      begin q_cast <= repeat (int'(words[i])) @(posedge clk) 1'b1; end
      begin q_sys <= repeat (v_sys[$clog2(i + 1)]) @(posedge clk) 1'b1; end
      begin q_zero = repeat (0) @(posedge clk) 1'b1; end
      begin q_one = repeat (1) @(posedge clk) 1'b1; end
    join
    #1;
    if ({q_nba_words, q_blk_words, q_nba_part, q_blk_part,
         q_cast, q_sys, q_zero, q_one} !== 8'hff)
      $fatal(1, "repeat counts gave %b", {q_nba_words, q_blk_words,
        q_nba_part, q_blk_part, q_cast, q_sys, q_zero, q_one});
    $display("PASSED");
    $finish(0);
  end
endmodule
