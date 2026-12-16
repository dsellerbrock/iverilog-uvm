// Issue #4094: iterate property formal declarations in source order through VPI.
module prop_holder;
  logic clk = 0;
  logic a;

  property p_order(zeta, int alpha, local input int middle, local int beta);
    @(posedge clk) zeta;
  endproperty

  property p_empty;
    @(posedge clk) a;
  endproperty
endmodule

module issue4094_property_formal;
  prop_holder s1();
  prop_holder s2();
  initial begin
    $prop4094_check;
    $finish;
  end
endmodule
