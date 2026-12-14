// IEEE 1800-2017/2023 16.8, 16.8.1 and F.4.1.1: a sequence actual is a
// linear sequence expression. A named sequence binds it to a sequence formal
// and splices it into its body at each use, keeping the caller's operands and
// the body's boundary delays.
module top;

  logic clk = 0;
  always #5 clk = ~clk;
  logic a = 0, b = 0, c = 0;
  logic [3:0] va = 0, vb = 0;

  int n_relay = 0, n_direct = 0;
  int n_named = 0, n_named_direct = 0;
  int n_hold = 0, n_hold_direct = 0;
  int n_prefix = 0, n_prefix_direct = 0;
  int n_bare = 0, n_bare_direct = 0;

  sequence relay(sequence s);
    s;
  endsequence

  sequence hold(sequence s, logic x);
    s ##1 x;
  endsequence

  sequence prelude(logic x, sequence s);
    x ##1 s;
  endsequence

  cp1: cover property (@(posedge clk) relay(a ##1 b)) n_relay++;
  cp2: cover property (@(posedge clk) a ##1 b) n_direct++;
  cp3: cover property (@(posedge clk) relay(.s(a ##[1:2] b))) n_named++;
  cp4: cover property (@(posedge clk) a ##[1:2] b) n_named_direct++;
  cp5: cover property (@(posedge clk) hold(va[2:0] ##[1:2] vb[3], va[0])) n_hold++;
  cp6: cover property (@(posedge clk) va[2:0] ##[1:2] vb[3] ##1 va[0]) n_hold_direct++;
  cp7: cover property (@(posedge clk) prelude(c, a ##1 b)) n_prefix++;
  cp8: cover property (@(posedge clk) c ##1 a ##1 b) n_prefix_direct++;
  cp9: cover property (@(posedge clk) relay(a && b)) n_bare++;
  cp10: cover property (@(posedge clk) a && b) n_bare_direct++;

  initial begin
    @(posedge clk) a <= 1;
    @(posedge clk) b <= 1;
    @(posedge clk) begin c <= 1; va <= 4'b0101; vb <= 4'b1000; end
    repeat (4) @(posedge clk);
    $display("relay=%0d/%0d named=%0d/%0d hold=%0d/%0d prefix=%0d/%0d bare=%0d/%0d",
             n_relay, n_direct, n_named, n_named_direct, n_hold, n_hold_direct,
             n_prefix, n_prefix_direct, n_bare, n_bare_direct);
    if (n_direct > 0 && n_named_direct > 0 && n_hold_direct > 0
        && n_prefix_direct > 0 && n_bare_direct > 0
        && n_relay == n_direct && n_named == n_named_direct
        && n_hold == n_hold_direct && n_prefix == n_prefix_direct
        && n_bare == n_bare_direct)
      $display("PASSED");
    else
      $display("FAILED");
    $finish(0);
  end
endmodule
