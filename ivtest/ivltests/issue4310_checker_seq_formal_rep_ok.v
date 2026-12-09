// Legal controls for the #4310 checker sequence-formal check
// (IEEE 1800-2017/2023 17.2, 17.3, 16.8.1): a whole-sequence reference to
// the sequence-typed formal and goto repetition on a Boolean logic formal
// must keep compiling.
checker issue4310_ok_whole(sequence s, event tick, output int passes = 0);
  whole: assert property (@tick s)
	   passes += 1;
	 else ;
endchecker

checker issue4310_ok_bool(logic clk, bit b);
  goto1: assert property (@(posedge clk) b[->1]);
endchecker

module issue4310_checker_seq_formal_rep_ok;
  bit clk = 0;
  bit b = 1;
  event tick;
  int passes;
  always #5 clk = ~clk;
  issue4310_ok_whole u_whole(b, tick, passes);
  issue4310_ok_bool u_bool(clk, b);
  initial begin
    #1 ->tick;
    repeat (10) @(posedge clk);
    if (passes > 0) $display("PASSED"); else $display("FAILED");
    $finish(0);
  end
endmodule
