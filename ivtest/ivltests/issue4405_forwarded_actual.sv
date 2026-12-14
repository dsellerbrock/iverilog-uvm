// IEEE 1800-2017/2023 16.8, 16.8.1 and F.4.1.1: a delayed sequence actual is
// spliced at its use. When a callee builds that actual and forwards it to
// another sequence, the caller's operands keep their lexical binding, and the
// forwarded chain matches exactly when its direct expansion does.
module top;

  logic clk = 0;
  always #5 clk = ~clk;

  logic a = 0, b = 0, c = 0;
  logic d = 0;            // never asserted: a missing suffix operand

  int n_relay = 0, n_relay_direct = 0;
  int n_build = 0, n_build_direct = 0;
  int n_missing = 0, n_missing_direct = 0;
  int n_untyped = 0, n_untyped_named = 0, n_untyped_build = 0;

  generate
    if (1) begin : source
      // The body adds a suffix after the bound actual.
      sequence relay(sequence s);
        s ##1 c;
      endsequence
      // The callee builds the delayed actual, forwards it, and the inner body
      // adds a range delay before the suffix.
      sequence wide(sequence s);
        s ##[1:2] c;
      endsequence
      sequence build(sequence x);
        wide(x ##1 b);
      endsequence
      // An untyped formal is a sequence formal, so it takes the same actuals.
      sequence untyped_relay(q);
        q ##1 c;
      endsequence
      sequence untyped_build(x);
        wide(x ##1 b);
      endsequence

      // A delayed actual passed from a generate scope, and its direct
      // expansion.
      cp1: cover property (@(posedge clk) relay(a ##[1:2] b)) n_relay++;
      cp2: cover property (@(posedge clk) a ##[1:2] b ##1 c) n_relay_direct++;
      // A delayed actual built inside the callee and forwarded, and its
      // direct expansion. The forwarder's formal is itself an operand of the
      // inner actual.
      cp3: cover property (@(posedge clk) build(a)) n_build++;
      cp4: cover property (@(posedge clk) a ##1 b ##[1:2] c) n_build_direct++;
      // The same calls with the suffix operand never asserted: no match.
      cp5: cover property (@(posedge clk) relay(a ##[1:2] d)) n_missing++;
      cp6: cover property (@(posedge clk) a ##[1:2] d ##1 c) n_missing_direct++;
      // The same bindings to untyped formals, positional and named, plus a
      // forwarded actual through an untyped formal.
      cp7: cover property (@(posedge clk) untyped_relay(a ##[1:2] b)) n_untyped++;
      cp8: cover property (@(posedge clk) untyped_relay(.q(a ##[1:2] b))) n_untyped_named++;
      cp9: cover property (@(posedge clk) untyped_build(a)) n_untyped_build++;
    end
  endgenerate

  initial begin
    @(posedge clk) a <= 1;
    repeat (2) @(posedge clk) b <= 1;
    @(posedge clk) c <= 1;
    @(posedge clk) a <= 0;
    repeat (5) @(posedge clk);
    $display("relay=%0d/%0d build=%0d/%0d missing=%0d/%0d untyped=%0d/%0d/%0d",
             n_relay, n_relay_direct, n_build, n_build_direct,
             n_missing, n_missing_direct, n_untyped, n_untyped_named,
             n_untyped_build);
    if (n_relay_direct == 4 && n_build_direct == 4
        && n_relay == n_relay_direct && n_build == n_build_direct
        && n_missing == 0 && n_missing_direct == 0
        && n_untyped == 4 && n_untyped_named == 4 && n_untyped_build == 4)
      $display("PASSED");
    else
      $display("FAILED");
    $finish(0);
  end

endmodule
