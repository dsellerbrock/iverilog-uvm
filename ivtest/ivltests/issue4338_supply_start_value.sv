// IEEE 1800-2017/2023 28.15 and 28.15.3: the declared supply0/supply1 net
// type is the source of its 0/1 value, so the value already exists when a
// static variable initializer runs, before time 0 begins.
module issue4338_supply_start_value;
  supply0 s0;
  supply1 s1;
  supply0 [3:0] v0;
  supply1 [1:0] v1;

  // A supply-strength pull dominates every other driver, so the resolved
  // value is 0 both before and after time 0.
  supply0 conflicted;
  assign conflicted = 1'b1;

  generate
    for (genvar i = 0; i < 2; i++) begin : g
      supply0 gs0;
      supply1 gs1;
    end
  endgenerate

  function automatic int peek();
    if (s0 !== 1'b0) $fatal(1, "before t0: supply0 is %b", s0);
    if (s1 !== 1'b1) $fatal(1, "before t0: supply1 is %b", s1);
    if (v0 !== 4'b0000) $fatal(1, "before t0: supply0 vector is %b", v0);
    if (v1 !== 2'b11) $fatal(1, "before t0: supply1 vector is %b", v1);
    if (conflicted !== 1'b0)
      $fatal(1, "before t0: driven supply0 is %b", conflicted);
    if (g[0].gs0 !== 1'b0)
      $fatal(1, "before t0: generate supply0 is %b", g[0].gs0);
    if (g[1].gs1 !== 1'b1)
      $fatal(1, "before t0: generate supply1 is %b", g[1].gs1);
    return 1;
  endfunction

  int started = peek();

  initial begin
    if (s0 !== 1'b0) $fatal(1, "at t0: supply0 is %b", s0);
    if (s1 !== 1'b1) $fatal(1, "at t0: supply1 is %b", s1);
    if (v0 !== 4'b0000) $fatal(1, "at t0: supply0 vector is %b", v0);
    if (v1 !== 2'b11) $fatal(1, "at t0: supply1 vector is %b", v1);
    if (conflicted !== 1'b0)
      $fatal(1, "at t0: driven supply0 is %b", conflicted);
    if (g[0].gs0 !== 1'b0) $fatal(1, "at t0: generate supply0 is %b", g[0].gs0);
    if (g[1].gs1 !== 1'b1) $fatal(1, "at t0: generate supply1 is %b", g[1].gs1);
    $display("PASSED");
    $finish(0);
  end
endmodule
