module main;
  logic clk = 0;
  logic a = 0, b = 0, c = 0, d = 0;
  logic ra = 0, rb = 0;
  logic fa = 0, fb = 0, fc = 0, fd = 0;
  int tree_hits = 0, rep_hits = 0, fail_hits = 0;

  always #5 clk = ~clk;

  sequence w(sequence q);
    q ##1 d;
  endsequence

  sequence wd(sequence q);
    q ##1 fd;
  endsequence

  sequence q2(sequence q);
    q[*2];
  endsequence

  cp_tree: cover sequence (@(posedge clk)
    w((a ##1 b) or (a ##2 c))) begin
      tree_hits = tree_hits + 1;
      $display("TREE_HIT %0t", $time);
    end

  cp_rep: cover sequence (@(posedge clk)
    q2(ra ##1 rb)) begin
      rep_hits = rep_hits + 1;
      $display("REP_HIT %0t", $time);
    end

  cp_fail: cover sequence (@(posedge clk)
    wd((fa ##1 fb) or (fa ##2 fc))) begin
      fail_hits = fail_hits + 1;
      $display("FAIL_CTRL_HIT %0t", $time);
    end

  initial begin
    a = 1;
    ra = 1;
    fa = 1;
    @(negedge clk);
    a = 0; b = 1;
    ra = 0; rb = 1;
    fa = 0;
    @(negedge clk);
    b = 0; c = 1; d = 1;
    rb = 0; ra = 1;
    fc = 1;
    @(negedge clk);
    c = 0; d = 1;
    ra = 0; rb = 1;
    fc = 0;
    @(negedge clk);
    d = 0; rb = 0;
    repeat (3) @(negedge clk);
    if (tree_hits == 2 && rep_hits == 1 && fail_hits == 0)
      $display("PASSED");
    else begin
      $display("FAILED tree=%0d rep=%0d fail=%0d",
               tree_hits, rep_hits, fail_hits);
      $fatal(1);
    end
    $finish;
  end
endmodule
