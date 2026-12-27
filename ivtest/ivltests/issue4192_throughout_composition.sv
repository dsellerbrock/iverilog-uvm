module issue4192_throughout_composition;
  bit clk = 0;
  bit g = 0, b = 0, c = 0, d = 0, e = 0;
  bit h1 = 0, h2 = 0;
  bit r1 = 0, r2 = 0, f = 0;
  int hits = 0, h1_hits = 0, h2_hits = 0, nested_hits = 0, fixed_hits = 0;
  int fixed_imp_fail = 0, grouped_imp_fail = 0;
  always #5 clk = ~clk;

  cover property (@(posedge clk)
      g throughout (b ##[2:3] c or d ##3 e)) hits++;

  sequence s_tree;
    b ##[2:3] c or d ##3 e;
  endsequence
  cover property (@(posedge clk) h1 throughout s_tree) h1_hits++;
  cover property (@(posedge clk) h2 throughout s_tree) h2_hits++;

  cover property (@(posedge clk) r1 throughout r2 throughout b) nested_hits++;
  cover property (@(posedge clk) f throughout b) fixed_hits++;
  assert property (@(posedge clk) f throughout b |-> f)
    else fixed_imp_fail++;
  assert property (@(posedge clk) (f throughout b) |-> f)
    else grouped_imp_fail++;

  initial begin
    /* First branch matches at tick 35: b at 15, c at 35 (##2). */
    @(negedge clk); g = 1; b = 1;
    @(negedge clk); b = 0;
    @(negedge clk); c = 1;
    @(negedge clk); c = 0;
    if (hits != 1) $fatal(1, "composite throughout hits=%0d", hits);

    /* Guard false only on the middle delay tick suppresses the match. */
    @(negedge clk); g = 1; b = 1;
    @(negedge clk); g = 0; b = 0;
    @(negedge clk); c = 1;
    @(negedge clk); c = 0;
    if (hits != 1) $fatal(1, "guard-false delay tick hits=%0d", hits);

    /* Named tree body used twice, with independent guards. */
    @(negedge clk); h1 = 1; h2 = 0; b = 1;
    @(negedge clk); b = 0;
    @(negedge clk); c = 1;
    @(negedge clk); c = 0;
    if (h1_hits != 1 || h2_hits != 0)
      $fatal(1, "named first use h1=%0d h2=%0d", h1_hits, h2_hits);
    @(negedge clk); h1 = 0; h2 = 1; b = 1;
    @(negedge clk); b = 0;
    @(negedge clk); c = 1;
    @(negedge clk); c = 0;
    if (h1_hits != 1 || h2_hits != 1)
      $fatal(1, "named second use h1=%0d h2=%0d", h1_hits, h2_hits);

    /* Right-nested guards: r1 throughout (r2 throughout b). */
    @(negedge clk); r1 = 1; r2 = 1; b = 1;
    @(negedge clk); r2 = 0; b = 1;
    @(negedge clk); r1 = 1; r2 = 0; b = 1;
    @(negedge clk); r1 = 0; r2 = 0; b = 0;
    if (nested_hits != 1) $fatal(1, "nested throughout hits=%0d", nested_hits);

    /* Fixed standalone control. */
    @(negedge clk); f = 1; b = 1;
    @(negedge clk); f = 0; b = 1;
    @(negedge clk); f = 0; b = 0;
    if (fixed_hits != 1) $fatal(1, "fixed throughout hits=%0d", fixed_hits);
    if (fixed_imp_fail != 0 || grouped_imp_fail != 0)
      $fatal(1, "fixed implication fails=%0d grouped=%0d",
             fixed_imp_fail, grouped_imp_fail);

    $display("PASSED");
    $finish(0);
  end
endmodule
