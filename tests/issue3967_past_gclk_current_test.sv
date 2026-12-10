// Regression for IEEE 1800-2017/2023 16.5.1 + 16.9.4: the global-clock
// sampled-value functions must take const'()-cast operands and automatic
// variable reads at their CURRENT value while the remaining leaves keep
// their prior global-clock sample.
//   - $past_gclk(const'(s)) on a property clock different from the global
//     clock, with s written between global ticks: the property must see the
//     current s (before the fix the const-cast was hoisted into the clocked
//     history and the property failed).
//   - $past_gclk({s,x}) inside an automatic function called twice with
//     different x after the last global tick: both calls keep the old s and
//     their own current x (before the fix the mixed operand lost both).
module issue3967_past_gclk_current;
  logic gclk = 0, pclk = 0, s = 0;
  int errors = 0;
  logic [1:0] r0, r1;
  always #2 gclk = ~gclk;     // posedges 2, 6, 10, ...
  always #5 pclk = ~pclk;     // posedges 5, 15, ...
  global clocking g @(posedge gclk); endclocking

  function automatic logic [1:0] f(logic x);
    return $past_gclk({s, x});
  endfunction

  initial begin
    #3 s = 1;     // between global edge 2 and property edge 5
    #11;
  end

  initial begin
    #11;          // after global edge 10: change s after the last tick
    s = 1'b0;
    r0 = f(1'b0); // prior global sample of s is 1; x is current
    r1 = f(1'b1);
    #2 s = 1'b1;  // back to 1 so the t=15 property edge passes
  end

  cp: assert property (@(posedge pclk) $past_gclk(const'(s)))
    else begin
      errors++;
      $display("FAIL const-cast current value was not observed");
    end

  initial begin
    #16;
    if (r0 !== 2'b10) begin
      errors++;
      $display("FAIL mixed1 got=%b want=2'b10", r0);
    end
    if (r1 !== 2'b11) begin
      errors++;
      $display("FAIL mixed2 got=%b want=2'b11", r1);
    end
    if (errors == 0) $display("PASS");
    else             $display("FAIL errors=%0d", errors);
    if (errors != 0) $fatal(1, "issue3967 current-value regression failed");
    $finish;
  end
endmodule
