// IEEE 1800-2017/2023 16.8.1(b): a named sequence event formal takes an
// explicit event expression actual. Each edge, guard and or-list term of the
// actual becomes the sequence's clocking event; a bare signal or named event
// actual is a value-change event.
module t;
  logic clk = 0, en = 0, a = 0, b = 0;
  logic rst = 0;
  event ev;
  always #5 clk = ~clk;
  always @(posedge clk) rst <= ~rst;

  sequence s_one(event e, logic x);
    @(e) x;
  endsequence
  sequence s_two(event e, logic x, logic y);
    @(e) x ##1 y;
  endsequence

  int pos_hits = 0, neg_hits = 0, bare_hits = 0, ev_hits = 0;
  int or_hits = 0, two_hits = 0;

  a_pos: cover property (s_one(posedge clk, a)) pos_hits++;
  a_neg: cover property (s_one(negedge clk iff en, a)) neg_hits++;
  a_bare: cover property (s_one(clk, a)) bare_hits++;
  a_ev: cover property (s_one(ev, a)) ev_hits++;
  a_or: cover property (s_one(posedge clk or negedge rst, a)) or_hits++;
  a_two: cover property (s_two(posedge clk, a, b)) two_hits++;

  initial begin
    a = 1;
    b = 1;
    #7 ->ev;
    #10 en = 1;
    #10 ->ev;
    #10 ->ev;
    #9 ->ev;
    #10;
    $display("pos=%0d neg=%0d bare=%0d ev=%0d or=%0d two=%0d",
             pos_hits, neg_hits, bare_hits, ev_hits, or_hits, two_hits);
    if (pos_hits == 6 && neg_hits == 4 && bare_hits == 11 && ev_hits == 4
        && or_hits == 6 && two_hits == 5)
      $display("PASSED");
    else
      $display("FAILED");
    $finish(0);
  end
endmodule
