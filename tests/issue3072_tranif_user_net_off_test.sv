// IEEE 1800-2017/2023 4.9.5: a bidirectional switch that connects
// user-defined nettypes is treated as OFF when its control is X or Z;
// each net resolves separately. (Built-in nets keep the X-injecting
// MOS rule, so the built-in case below must still produce x.)
module issue3072_tranif_user_net_off_test;

  function automatic logic resolve(input logic drivers[]);
    if (drivers.size() == 0) return 1'bz;
    return drivers[0];
  endfunction

  nettype logic user_net with resolve;

  user_net ua, ub;
  wire wa, wb;

  logic enx = 1'bx;
  logic enz = 1'bz;

  assign ua = 1'b1;
  assign ub = 1'b0;
  assign wa = 1'b1;
  assign wb = 1'b0;

  // User-defined nets: X and Z control must leave each net alone.
  tranif1 utx(ua, ub, enx);
  tranif1 utz(ua, ub, enz);

  // Built-in nets: an X control still injects X (pre-existing rule).
  tranif1 btx(wa, wb, enx);
  tranif1 btz(wa, wb, enz);

  initial begin
    #1;
    if (ua !== 1 || ub !== 0)
      $fatal(1, "X/Z control not off on user nets: ua=%b ub=%b", ua, ub);
    if (wa !== 1'bx || wb !== 1'bx)
      $fatal(1, "built-in net X-control rule changed: wa=%b wb=%b", wa, wb);
    $display("PASS");
  end

endmodule
