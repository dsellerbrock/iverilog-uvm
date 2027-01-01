// IEEE 1800-2017/2023 16.8.1(a), 16.13.5-16.13.6: .matched on a bound
// sequence formal across clock domains. The source match at 15 must be
// visible only at the first strictly later destination tick.
module issue3993_sequence_formal_matched_cross_clock;
  logic src_clk = 0, dst_clk = 0, dst2_clk = 1;
  logic a = 0, b = 0, c = 0;
  always #3 src_clk = ~src_clk;
  always #5 dst_clk = ~dst_clk;
  always #5 dst2_clk = ~dst2_clk;

  sequence src;
    @(posedge src_clk) a ##1 b;
  endsequence
  sequence w(sequence q);
    @(posedge dst_clk) q.matched;
  endsequence
  sequence w2(sequence q);
    @(posedge dst2_clk) q.matched;
  endsequence

  int named_pass = 0, named_fail = 0;
  int direct_pass = 0, direct_fail = 0;
  int inline_pass = 0, inline_fail = 0;
  int never_pass = 0, never_fail = 0;
  int alt_pass = 0, alt_fail = 0;
  int errors = 0;

  a_named: assert property (w(src)) named_pass++; else named_fail++;
  a_direct: assert property (@(posedge dst_clk) src.matched)
    direct_pass++; else direct_fail++;
  a_inline: assert property (w(@(posedge src_clk) a ##1 b))
    inline_pass++; else inline_fail++;
  a_never: assert property (w(@(posedge src_clk) a ##1 c))
    never_pass++; else never_fail++;
  a_alt: assert property (w2(@(posedge src_clk) a ##1 b))
    alt_pass++; else alt_fail++;

  initial begin
    #8 a = 1;
    #6 a = 0; b = 1;
    #6 b = 0;
    #22;
    if (named_pass != 1 || named_fail != 3) errors++;
    if (direct_pass != 1 || direct_fail != 3) errors++;
    if (inline_pass != 1 || inline_fail != 3) errors++;
    if (never_pass != 0 || never_fail != 4) errors++;
    if (alt_pass != 1 || alt_fail != 3) errors++;
    if (errors) begin
      $display("FAILED named=%0d/%0d direct=%0d/%0d inline=%0d/%0d never=%0d/%0d alt=%0d/%0d",
               named_pass, named_fail, direct_pass, direct_fail,
               inline_pass, inline_fail, never_pass, never_fail,
               alt_pass, alt_fail);
      $fatal(1);
    end
    $display("PASSED");
    $finish(0);
  end
endmodule
