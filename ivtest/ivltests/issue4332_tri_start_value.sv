// IEEE 1800-2017/2023 6.6.5: a tri0 net is a wire with a continuous 0 of pull
// strength, and tri1 is the same with 1. The pull is part of the net type, so
// a static variable initializer reads it before time 0, and a stronger driver
// takes over only when the drivers run at time 0.
module issue4332_tri_start_value;
  tri0 n0;
  tri1 n1;
  assign n0 = 1'bz;
  assign n1 = 1'bz;

  tri0 [3:0] v0;
  tri1 [1:0] v1;
  assign v0 = 4'bzzzz;
  assign v1 = 2'bzz;

  // Strong drives override the pull, but only when time 0 starts.
  tri0 conflict0;
  tri1 conflict1;
  assign conflict0 = 1'b1;
  assign conflict1 = 1'b0;

  // No driver at all: the pull alone decides the value.
  tri0 idle0;
  tri1 idle1;

  tri plain;
  wire pulled;
  pullup (pulled);

  function automatic int peek();
    if (n0 !== 1'b0) $fatal(1, "before t0: tri0 is %b", n0);
    if (n1 !== 1'b1) $fatal(1, "before t0: tri1 is %b", n1);
    if (v0 !== 4'b0000) $fatal(1, "before t0: tri0 vector is %b", v0);
    if (v1 !== 2'b11) $fatal(1, "before t0: tri1 vector is %b", v1);
    if (conflict0 !== 1'b0) $fatal(1, "before t0: driven tri0 is %b", conflict0);
    if (conflict1 !== 1'b1) $fatal(1, "before t0: driven tri1 is %b", conflict1);
    if (idle0 !== 1'b0) $fatal(1, "before t0: idle tri0 is %b", idle0);
    if (idle1 !== 1'b1) $fatal(1, "before t0: idle tri1 is %b", idle1);
    if (plain !== 1'bz) $fatal(1, "before t0: plain tri is %b", plain);
    if (pulled !== 1'bz) $fatal(1, "before t0: pullup is %b", pulled);
    return 1;
  endfunction

  int started = peek();

  initial begin
    if (n0 !== 1'b0) $fatal(1, "at t0: tri0 is %b", n0);
    if (n1 !== 1'b1) $fatal(1, "at t0: tri1 is %b", n1);
    if (v0 !== 4'b0000) $fatal(1, "at t0: tri0 vector is %b", v0);
    if (v1 !== 2'b11) $fatal(1, "at t0: tri1 vector is %b", v1);
    if (conflict0 !== 1'b1) $fatal(1, "at t0: driven tri0 is %b", conflict0);
    if (conflict1 !== 1'b0) $fatal(1, "at t0: driven tri1 is %b", conflict1);
    if (idle0 !== 1'b0) $fatal(1, "at t0: idle tri0 is %b", idle0);
    if (idle1 !== 1'b1) $fatal(1, "at t0: idle tri1 is %b", idle1);
    if (plain !== 1'bz) $fatal(1, "at t0: plain tri is %b", plain);
    if (pulled !== 1'b1) $fatal(1, "at t0: pullup is %b", pulled);
    $display("PASSED");
    $finish(0);
  end
endmodule
