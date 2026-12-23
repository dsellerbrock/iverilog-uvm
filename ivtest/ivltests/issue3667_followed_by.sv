// IEEE 1800-2017/2023 16.12.9: followed-by with a variable-length
// sequence antecedent and a temporal-property consequent is legal.
// Exercise both #-# and #=# plus cover property followed-by.
module issue3667_followed_by;
  logic clk = 0;
  logic a = 1, b = 1, c = 1;
  int pass_overlap = 0, fail_overlap = 0;
  int pass_nonoverlap = 0, fail_nonoverlap = 0;
  int cover_overlap = 0, cover_fixed = 0, cover_tree = 0;

  always #5 clk = ~clk;

  ap_overlap: assert property (@(posedge clk)
      (a ##[1:2] b) #-# (b |-> c))
    pass_overlap++; else fail_overlap++;

  ap_nonoverlap: assert property (@(posedge clk)
      (a ##[1:2] b) #=# (1'b1 |=> b))
    pass_nonoverlap++; else fail_nonoverlap++;

  cv_overlap: cover property (@(posedge clk)
      (a ##[1:2] b) #-# (b |=> c))
    cover_overlap++;

  cv_fixed: cover property (@(posedge clk)
      a #-# (b |-> c))
    cover_fixed++;

  cv_tree: cover property (@(posedge clk)
      ((a ##[1:2] b) or c) #=# (1'b1 |=> b))
    cover_tree++;

  initial begin
    repeat (4) @(posedge clk);
    #1;
    if (fail_overlap != 0 || fail_nonoverlap != 0)
      $fatal(1, "unexpected failures: overlap=%0d nonoverlap=%0d",
             fail_overlap, fail_nonoverlap);
    if (pass_overlap == 0 || pass_nonoverlap == 0)
      $fatal(1, "missing passes: overlap=%0d nonoverlap=%0d",
             pass_overlap, pass_nonoverlap);
    if (cover_overlap == 0 || cover_fixed == 0 || cover_tree == 0)
      $fatal(1, "missing covers: overlap=%0d fixed=%0d tree=%0d",
             cover_overlap, cover_fixed, cover_tree);
    $display("PASSED");
    $finish(0);
  end
endmodule
