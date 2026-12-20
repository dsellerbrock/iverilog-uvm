// Issue #3552: a sequence formal of type `sequence' (IEEE 1800-2017/2023
// 16.8.1) accepts a sequence_expr actual or default, and endpoint methods
// on that formal lower to the actual sequence.
module issue3552_sequence_formal_type;
  bit clk = 0, a = 1, b = 1;
  int typed_pass, default_pass, matched_pass, triggered_pass;
  int typed_fail, default_fail, matched_fail, triggered_fail;
  always #5 clk = ~clk;

  sequence s_typed(sequence q); q ##1 b; endsequence
  sequence s_default(sequence q = a ##1 b); q ##1 b; endsequence
  sequence s_matched(sequence q = a ##1 b); q.matched ##1 b; endsequence
  sequence s_triggered(sequence q = a ##1 b); q.triggered ##1 b; endsequence

  p_typed: assert property (@(posedge clk) s_typed(a ##1 b))
    typed_pass++; else typed_fail++;
  p_default: assert property (@(posedge clk) s_default())
    default_pass++; else default_fail++;
  p_matched: assert property (@(posedge clk) s_matched())
    matched_pass++; else matched_fail++;
  p_triggered: assert property (@(posedge clk) s_triggered())
    triggered_pass++; else triggered_fail++;

  initial begin
    #50;
    if (typed_pass != 3 || default_pass != 3
        || matched_pass != 3 || triggered_pass != 3
        || typed_fail != 0 || default_fail != 0
        || matched_fail != 1 || triggered_fail != 1)
      $fatal(1, "counts typed=%0d/%0d default=%0d/%0d matched=%0d/%0d triggered=%0d/%0d",
             typed_pass, typed_fail, default_pass, default_fail,
             matched_pass, matched_fail, triggered_pass, triggered_fail);
    $display("PASSED");
    $finish;
  end
endmodule
