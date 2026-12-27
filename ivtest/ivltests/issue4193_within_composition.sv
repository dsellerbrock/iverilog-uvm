// IEEE 1800-2017/2023 16.9.1, 16.9.6, 16.9.9, 16.12.7:
// `within` is left-associative and binds below `throughout`. A fixed
// standalone within keeps its fixed-window lowering; composed forms use
// the sequence tree and report the containing sequence's endpoint.
module issue4193_within_composition;
  bit clk = 0;
  bit w1 = 0, w2 = 0, w3 = 0, w4 = 0, w5 = 0, w6 = 0, w7 = 0, w8 = 0;
  bit g = 0, b = 0, c = 0, m1 = 0;
  bit q = 0, r = 0, trig = 0;
  always #5 clk = ~clk;

  int hits1 = 0, hits2 = 0, hits3 = 0, ranged_hits = 0;
  int named_a_hits = 0, named_b_hits = 0;
  int left_assoc_hits = 0, right_assoc_hits = 0;
  int overlap_cov = 0, overlap_fail = 0, nonoverlap_fail = 0;
  int conseq_fail = 0;

  sequence s_named;
    g throughout (b ##2 c) within (w5 ##4 w5);
  endsequence
  sequence s_mid;
    b ##2 c;
  endsequence
  sequence s_win8;
    w8 ##4 w8;
  endsequence

  // Both precedence and grouped spellings of the combined expression.
  assert property (@(posedge clk)
      g throughout (b ##2 c) within (w1 ##4 w1))
    hits1++; else ;
  assert property (@(posedge clk)
      (g throughout (b ##2 c)) within (w1 ##4 w1))
    hits2++; else ;

  // Replay with the guard false on the middle delay tick.
  assert property (@(posedge clk)
      g throughout (b ##2 c) within (w2 ##4 w2))
    hits3++; else ;

  // Ranged inner delay.
  assert property (@(posedge clk)
      g throughout (b ##[2:3] c) within (w4 ##4 w4))
    ranged_hits++; else ;

  // Two independent uses of a named sequence whose body is composed.
  assert property (@(posedge clk) s_named) named_a_hits++; else ;
  assert property (@(posedge clk) s_named) named_b_hits++; else ;

  // Within is left-associative; grouping the right operand changes meaning.
  assert property (@(posedge clk)
      m1 within s_mid within s_win8)
    left_assoc_hits++; else ;
  assert property (@(posedge clk)
      m1 within (s_mid within s_win8))
    right_assoc_hits++; else ;

  // Combined expression on both sides of an implication.
  cover property (@(posedge clk)
      g throughout (b ##2 c) within (w6 ##4 w6))
    overlap_cov++;
  assert property (@(posedge clk)
      (g throughout (b ##2 c) within (w6 ##4 w6)) |-> q)
    else overlap_fail++;
  assert property (@(posedge clk)
      (g throughout (b ##2 c) within (w6 ##4 w6)) |=> r)
    else nonoverlap_fail++;
  assert property (@(posedge clk)
      trig |-> (g throughout (b ##2 c) within (w7 ##4 w7)))
    else conseq_fail++;

  initial begin
    // Scenario 1: window ticks 0..4, inner match ticks 1..3.
    @(negedge clk); w1 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w1 = 0; g = 1; b = 1; c = 0;
    @(negedge clk); g = 1; b = 0; c = 0;
    @(negedge clk); g = 1; b = 0; c = 1;
    @(negedge clk); w1 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w1 = 0;
    if (hits1 != 1 || hits2 != 1)
      $fatal(1, "original spellings hits1=%0d hits2=%0d", hits1, hits2);

    repeat (5) @(negedge clk);

    // Scenario 2: guard false at delay tick 2 suppresses the inner match.
    w2 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w2 = 0; g = 1; b = 1; c = 0;
    @(negedge clk); g = 0; b = 0; c = 0;
    @(negedge clk); g = 1; b = 0; c = 1;
    @(negedge clk); w2 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w2 = 0;
    if (hits3 != 0)
      $fatal(1, "guard-false replay hits3=%0d", hits3);

    repeat (5) @(negedge clk);

    // Scenario 3: inner match ends at tick 5, after the tick-4 window.
    w3 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w3 = 0;
    @(negedge clk);
    @(negedge clk); g = 1; b = 1; c = 0;
    @(negedge clk); w3 = 1; g = 1; b = 0; c = 0;
    @(negedge clk); w3 = 0; g = 1; b = 0; c = 1;
    @(negedge clk); g = 0; b = 0; c = 0;
    if (hits3 != 0)
      $fatal(1, "late inner match hits3=%0d", hits3);

    repeat (5) @(negedge clk);

    // Scenario 4: ranged inner delay [2:3] completes inside the window.
    w4 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w4 = 0; g = 1; b = 1; c = 0;
    @(negedge clk); g = 1; b = 0; c = 0;
    @(negedge clk); g = 1; b = 0; c = 1;
    @(negedge clk); w4 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w4 = 0;
    if (ranged_hits != 1)
      $fatal(1, "ranged inner delay hits=%0d", ranged_hits);

    repeat (5) @(negedge clk);

    // Scenario 5: two uses of the named combined sequence.
    w5 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w5 = 0; g = 1; b = 1; c = 0;
    @(negedge clk); g = 1; b = 0; c = 0;
    @(negedge clk); g = 1; b = 0; c = 1;
    @(negedge clk); w5 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w5 = 0;
    if (named_a_hits != 1 || named_b_hits != 1)
      $fatal(1, "named uses a=%0d b=%0d", named_a_hits, named_b_hits);

    repeat (5) @(negedge clk);

    // Scenario 6: associativity with marker tick 0, middle ticks 1..3.
    w8 = 1; m1 = 1; b = 0; c = 0;
    @(negedge clk); w8 = 0; m1 = 0; b = 1; c = 0;
    @(negedge clk); b = 0; c = 0;
    @(negedge clk); b = 0; c = 1;
    @(negedge clk); w8 = 1; b = 0; c = 0;
    @(negedge clk); w8 = 0;
    if (left_assoc_hits != 0 || right_assoc_hits != 1)
      $fatal(1, "associativity left=%0d right=%0d",
             left_assoc_hits, right_assoc_hits);

    repeat (5) @(negedge clk);

    // Scenario 7: |-> completes at tick 4; |=> starts at tick 5.
    w6 = 1; g = 0; b = 0; c = 0; q = 0; r = 0;
    @(negedge clk); w6 = 0; g = 1; b = 1; c = 0;
    @(negedge clk); g = 1; b = 0; c = 0;
    @(negedge clk); g = 1; b = 0; c = 1;
    @(negedge clk); w6 = 1; g = 0; b = 0; c = 0; q = 1;
    @(negedge clk); w6 = 0; q = 0; r = 1;
    @(negedge clk); r = 0;
    if (overlap_cov != 1 || overlap_fail != 0 || nonoverlap_fail != 0)
      $fatal(1, "implication cov=%0d overlap_fail=%0d nonoverlap_fail=%0d",
             overlap_cov, overlap_fail, nonoverlap_fail);

    repeat (5) @(negedge clk);

    // Scenario 8: combined expression as an implication consequent.
    w7 = 1; trig = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w7 = 0; trig = 0; g = 1; b = 1; c = 0;
    @(negedge clk); g = 1; b = 0; c = 0;
    @(negedge clk); g = 1; b = 0; c = 1;
    @(negedge clk); w7 = 1; g = 0; b = 0; c = 0;
    @(negedge clk); w7 = 0;
    @(negedge clk);
    if (conseq_fail != 0)
      $fatal(1, "combined consequent fail=%0d", conseq_fail);

    $display("PASSED");
    $finish(0);
  end
endmodule
