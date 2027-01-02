// IEEE 1800-2017/2023 16.8.1(a), 16.9.11, 16.13.5-16.13.6:
// .triggered on a bound sequence formal. The bound source may be a
// Boolean, a literal temporal sequence, a named instance with actuals,
// or a legal explicitly clocked same-clock sequence. A declaration
// formal shadows a same-named module sequence.
module issue3992_sequence_formal_triggered;
  logic clk = 0, a = 0, b = 0, unk = 1'bx;
  always #5 clk = ~clk;

  sequence w(sequence q);
    q.triggered;
  endsequence

  sequence nw(sequence q);
    !q.triggered;
  endsequence

  sequence pair(x, y);
    x ##1 y;
  endsequence

  // Never matches the driven stimulus; the formal `q' must shadow it.
  sequence q;
    @(posedge clk) b ##1 a;
  endsequence

  int bool_hits = 0, named_hits = 0, inline_hits = 0, shadow_hits = 0;
  int bool_bad = 0, named_bad = 0, inline_bad = 0, shadow_bad = 0;
  int unknown_pass = 0, unknown_fail = 0;

  c_bool: cover property (@(posedge clk) w(a ##1 b))
    begin
      bool_hits++;
      if ($time != 15) bool_bad++;
    end
  c_named: cover property (@(posedge clk) w(pair(a, b)))
    begin
      named_hits++;
      if ($time != 15) named_bad++;
    end
  c_inline: cover property (@(posedge clk) w(@(posedge clk) a ##1 b))
    begin
      inline_hits++;
      if ($time != 15) inline_bad++;
    end
  c_shadow: cover property (@(posedge clk) w(a ##1 b))
    begin
      shadow_hits++;
      if ($time != 15) shadow_bad++;
    end

  // Unknown current data must produce a two-state false, so !triggered
  // succeeds on every tick.
  p_unknown: assert property (@(posedge clk) nw(a ##1 unk))
    unknown_pass++; else unknown_fail++;

  initial begin
    a = 1;
    #11 a = 0; b = 1;
    #10 b = 0;
    #15;
    if (bool_hits != 1 || bool_bad != 0
        || named_hits != 1 || named_bad != 0
        || inline_hits != 1 || inline_bad != 0
        || shadow_hits != 1 || shadow_bad != 0
        || unknown_fail != 0 || unknown_pass < 3)
      $fatal(1, "FAILED bool=%0d/%0d named=%0d/%0d inline=%0d/%0d shadow=%0d/%0d unknown=%0d/%0d",
             bool_hits, bool_bad, named_hits, named_bad,
             inline_hits, inline_bad, shadow_hits, shadow_bad,
             unknown_pass, unknown_fail);
    $display("PASSED");
    $finish(0);
  end
endmodule
