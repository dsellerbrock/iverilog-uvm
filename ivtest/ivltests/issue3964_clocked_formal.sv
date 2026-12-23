// IEEE 1800-2017/2023 14.14 and 16.9.4: a global-clock past call in a
// named property must keep its formal operand until actual substitution and
// bind its ordinary sampled function to the effective inherited global clock
// at each instantiated use. An automatic operand still returns its current
// value when the effective global clock is present.
module issue3964_clocked_formal;
  logic tclk = 0;
  always #2 tclk = ~tclk;
  global clocking gtop @(posedge tclk); endclocking
  int errors = 0;

  function automatic logic current_arg(logic x);
    return $past_gclk(x);
  endfunction

  subsystem1 s1();
  subsystem2 s2();

  initial begin
    if (current_arg(1'b1) !== 1'b1) errors++;
    if (current_arg(1'b0) !== 1'b0) errors++;
    #1 s1.c.sig = 1'b1;
    #3 s2.c.sig = 1'b1;
    #36;
    if (s1.c.pass_count != 6 || s1.c.fail_count != 1) errors++;
    if (s2.c.pass_count != 5 || s2.c.fail_count != 2) errors++;
    if (errors == 0) $display("PASSED");
    else $display("FAILED errors=%0d", errors);
    $finish(0);
  end
endmodule

module subsystem1;
  logic gclk = 0;
  always #2 gclk = ~gclk;
  global clocking g @(posedge gclk); endclocking
  common c();
endmodule

module subsystem2;
  logic gclk = 0;
  always #5 gclk = ~gclk;
  global clocking g @(posedge gclk); endclocking
  common c();
endmodule

module common;
  logic pclk = 0, sig = 0;
  int pass_count = 0, fail_count = 0;
  always #3 pclk = ~pclk;
  property p(logic f);
    @(posedge pclk) $past_gclk(f);
  endproperty
  a: assert property (p(sig)) pass_count++; else fail_count++;
endmodule
