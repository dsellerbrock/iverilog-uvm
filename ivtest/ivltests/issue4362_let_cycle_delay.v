// IEEE 1800-2017/2023 11.11, 11.12, 16.7: a let is a constant function, so a
// reference or call to a visible let is a legal cycle-delay bound. The bare
// reference, a call that uses a typed formal's default and a call with a
// different constant actual all resolve at the use and keep the same timing
// as the literal `##1' / `##2'.

module issue4362_let_cycle_delay;

  bit clk = 0;
  bit req = 1, ack1 = 0, ack2 = 0;
  int pass_a, pass_b, pass_c, fail_a, fail_b, fail_c;
  time ta, tb, tc;

  let delay_cycles = 1;
  let typed_delay(int n = 1) = n;

  default clocking cb @(posedge clk); endclocking
  property p_bare; req |-> ##delay_cycles ack1; endproperty
  property p_one;  req |-> ##(typed_delay(1)) ack1; endproperty
  property p_two;  req |-> ##(typed_delay(2)) ack2; endproperty

  a: assert property (p_bare) begin pass_a++; ta = $time; end else fail_a++;
  b: assert property (p_one)  begin pass_b++; tb = $time; end else fail_b++;
  c: assert property (p_two)  begin pass_c++; tc = $time; end else fail_c++;

  always #5 clk = ~clk;

  initial $assertvacuousoff(0, issue4362_let_cycle_delay.a,
                               issue4362_let_cycle_delay.b,
                               issue4362_let_cycle_delay.c);

  // A request sampled at tick 5 only.
  initial begin req = 1; #10 req = 0; end
  // ack1 is true at tick 15 only; ack2 at tick 25 only.
  initial begin #6 ack1 = 1; #10 ack1 = 0; end
  initial begin #16 ack2 = 1; #10 ack2 = 0; end

  initial begin
    #70 $finish;
  end

  final begin
    if (pass_a !== 1 || fail_a !== 0 || ta !== 15)
      $fatal(1, "bare let: pass=%0d fail=%0d tick=%0t", pass_a, fail_a, ta);
    if (pass_b !== 1 || fail_b !== 0 || tb !== 15)
      $fatal(1, "defaulted call: pass=%0d fail=%0d tick=%0t", pass_b, fail_b, tb);
    if (pass_c !== 1 || fail_c !== 0 || tc !== 25)
      $fatal(1, "specialized call: pass=%0d fail=%0d tick=%0t", pass_c, fail_c, tc);
    $display("PASS");
  end

endmodule
