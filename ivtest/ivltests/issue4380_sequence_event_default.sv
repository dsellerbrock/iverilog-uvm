// IEEE 1800-2017/2023 16.7, 16.8 and 16.8.1(b): an event formal may carry an
// event-expression default. An omitted, empty positional or empty named actual
// selects the declaration default, resolved in the declaration scope. A bare
// reference to a clocked sequence whose formals all have defaults uses them.
module child;
  logic cclk = 0;
  logic ca = 1;
  always #4 cclk = ~cclk;

  sequence cs(event ev = posedge cclk, logic x = ca);
    @(ev) x;
  endsequence
endmodule

module t;
  logic clk = 0, clk2 = 0, en = 0, a = 1;
  always #5 clk = ~clk;
  always #3 clk2 = ~clk2;

  sequence s_guard(event ev = posedge clk iff en, logic x);
    @(ev) x;
  endsequence
  sequence s_or(event ev = posedge clk or negedge clk2, logic x);
    @(ev) x;
  endsequence
  sequence s_inh(event e1 = posedge clk, e2 = posedge clk2 or negedge clk,
                 logic x);
    @(e2) x;
  endsequence
  sequence s_bare(event ev = posedge clk, logic x = a);
    @(ev) x;
  endsequence

  int g1 = 0, g2 = 0, o1 = 0, i1 = 0, b1 = 0, ov = 0;
  c1: cover property (s_guard(, a)) g1++;
  c2: cover property (s_guard(.ev(), .x(a))) g2++;
  c3: cover property (s_or(, a)) o1++;
  c4: cover property (s_inh(, , a)) i1++;
  c5: cover property (s_bare) b1++;
  c6: cover property (s_guard(negedge clk2, a)) ov++;

  child c();
  int h1 = 0;
  c7: cover property (c.cs()) h1++;

  generate
    if (1) begin : gsh
      logic clk;
      logic en;
      assign clk = 1'b0;
      assign en = 1'b0;
      int sh = 0;
      cs: cover property (s_guard(, a)) sh++;
    end
  endgenerate

  initial begin
    #2 en = 1;
    #20 en = 0;
    #15;
    $display("g1=%0d g2=%0d o1=%0d i1=%0d b1=%0d ov=%0d h1=%0d sh=%0d",
             g1, g2, o1, i1, b1, ov, h1, gsh.sh);
    if (g1 == 2 && g2 == 2 && o1 == 10 && i1 == 9 && b1 == 4 && ov == 6
        && h1 == 5 && gsh.sh == 2)
      $display("PASSED");
    else
      $display("FAILED");
    $finish(0);
  end
endmodule
