// IEEE 1800-2017/2023 39.5.1 / 39.5.3: a system reset of a scope must
// cancel the in-progress attempts of the composite assertions it contains
// in every clock domain.  sel_u and uns_u hold the multiclock shape
// "a ##[1:$] b ##1 @(posedge c2) d"; the leading-clock match at 15 queues
// a c2 handoff whose stale tick would be 21.  $vh_reset at 19 resets the
// sel_u scope only: no verdict may come from sel_u at 21, a fresh
// post-reset attempt must still succeed, and uns_u must survive.
// sr_u checks a reset issued from cbAssertionStart: the attempt that
// started at 5 (would pass at 15) must not complete; the attempt from 15
// passes at 25.  rh_u resets from its own success callback at 21; the
// already reported verdict's action must still run and later attempts
// must succeed.  This ordering is established by the callback itself.
// pb_u is a
// procedural batch: two instances mature each root tick, and the start
// callback of the first injection resets the scope, so the second batch
// iteration must not launch.  All checkers carry VPI-counted pass
// actions ($vh_act_mc / $vh_act_sr) where shown, so a canceled attempt
// cannot execute an action either.
module kill_handoff_chk(input bit clk, input bit c2,
			input bit a, input bit b, input bit d);
  chk: assert property (@(posedge clk) a ##[1:$] b ##1 @(posedge c2) d)
       $vh_act_mc;
endmodule

module start_reset_chk(input bit clk, input bit a, input bit b);
  chk: assert property (@(posedge clk) a ##1 b) $vh_act_sr;
endmodule

module proc_batch_chk(input bit root, input bit a, input bit d);
  always @(posedge root)
    repeat (2)
      chk: assert property (@(posedge root) a ##1 d);
endmodule

module sva_vpi_kill_handoff;
  bit clk = 0, c2 = 0;
  bit a = 1, b = 0, d = 1;
  always #5 clk = ~clk;
  always #7 c2 = ~c2;
  kill_handoff_chk sel_u(.clk(clk), .c2(c2), .a(a), .b(b), .d(d));
  kill_handoff_chk uns_u(.clk(clk), .c2(c2), .a(a), .b(b), .d(d));
  kill_handoff_chk rh_u(.clk(clk), .c2(c2), .a(a), .b(b), .d(d));
  start_reset_chk sr_u(.clk(clk), .a(a), .b(1'b1));
  proc_batch_chk pb_u(.root(clk), .a(a), .d(d));
  initial begin
    #1 $vh_setup;           // sr_u's start callback resets at t=5
    @(negedge clk); b = 1;   // t=10: source match at 15
    #9 $vh_reset;            // t=19: vpiAssertionSysReset(sel_u)
    #41 $vh_check;           // t=60
    $finish;
  end
endmodule
