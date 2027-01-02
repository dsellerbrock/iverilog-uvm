`timescale 1ns/1ns
// IEEE 1800-2017/2023 39.5.2: a scoped assertion reset invalidates sampled
// history for assertions in that scope, restoring each operand's default
// sampled value until fresh qualifying samples arrive.  Kill/On keeps the
// warmed history, and a sibling outside the reset scope keeps its own.
module issue4024_reset_history_sub(input bit clk);
  integer errors = 0;
  logic [3:0] x = 4'd9;   // nonzero declaration default
  logic [3:0] u;          // uninitialized four-state: default is X
  bit gate = 0;
  logic [3:0] exp_x = 4'd9;
  logic [3:0] exp_u = 4'bxxxx;
  bit armed = 0;

  a_x: assert property (@(posedge clk)
        !armed || ($past(x, 2, gate) == exp_x))
    else begin errors++; $display("FAIL_X t=%0t", $time); end

  a_u: assert property (@(posedge clk)
        !armed || ($past(u, 2, gate) === exp_u))
    else begin errors++; $display("FAIL_U t=%0t", $time); end

  // Composite/NFA path: the leaf monitor has its own storage ID but must
  // still use the enclosing assertion's reset generation.
  n_x: assert property (@(posedge clk)
        !armed || (($past(x, 2, gate) == exp_x) && 1'b1))
    else begin errors++; $display("FAIL_NX t=%0t", $time); end
endmodule

module issue4024_reset_history_killer(input bit clk);
  integer errors = 0;
  logic [3:0] x = 4'd12;  // declaration default differs from warmed value
  logic [3:0] exp_x = 4'd6;
  bit armed = 0;

  k_x: assert property (@(posedge clk)
        !armed || ($past(x, 2) == exp_x))
    else begin errors++; $display("FAIL_KX t=%0t", $time); end
endmodule

module issue4024_reset_history;
  bit clk = 0;
  always #5 clk = ~clk;

  integer errors = 0;

  logic [3:0] sx = 4'd11; // sibling outside the reset scope
  logic [3:0] exp_sx = 4'd7;
  bit armed_sx = 0;

  s_x: assert property (@(posedge clk)
        !armed_sx || ($past(sx, 2) == exp_sx))
    else begin errors++; $display("FAIL_SX t=%0t", $time); end

  issue4024_reset_history_sub sub(clk);
  issue4024_reset_history_killer killer(clk);

  initial begin
    // Warm every assertion with values far from its declaration default.
    #1  sub.x = 4'd5; sub.u = 4'b0101; sub.gate = 1;   // t=1
        killer.x = 4'd6; sx = 4'd7;
    #12 sub.x = 4'd6;        // t=13, edge 15 samples 6
    #10 sub.x = 4'd7;        // t=23, edge 25 samples 7
    #10 sub.u = 4'b0110;     // t=33, edge 35 samples u=6
    #10 sub.x = 4'd8;        // t=43, edge 45 samples x=8

    // Restart only sub between edges 45 and 55; Kill/On the killer scope.
    #4  $rst_sub;            // t=47
    #1  $kill_killer;        // t=48
    #2  $on_killer;          // t=50
    #1  sub.gate = 0;        // t=51, before edge 55
        sub.armed = 1;
        armed_sx = 1;
        killer.armed = 1;

    // Edges 55 and 65: stale sub history reads defaults x=9, u=X.
    #8;                      // t=59, edge 55 checked
    #7;                      // t=66, edge 65 checked

    // Edge 75: first fresh qualifying sample (x=3,u=3) is captured, but
    // the two-deep history still has a stale second entry, so defaults hold.
    #4  sub.gate = 1; sub.x = 4'd3; sub.u = 4'b0011;   // t=70
        sub.exp_x = 4'd9; sub.exp_u = 4'bxxxx;
    #6;                      // t=76, edge 75 checked

    // Edge 85: second fresh qualifying sample (x=4,u=6); still defaults.
    #4  sub.x = 4'd4; sub.u = 4'b0110;                 // t=80
        sub.exp_x = 4'd9; sub.exp_u = 4'bxxxx;
    #6;                      // t=86, edge 85 checked

    // Edge 95: the first fresh sample is now two ticks old and recovered.
    #4  sub.exp_x = 4'd3; sub.exp_u = 4'b0011;         // t=90
    #6;                      // t=96, edge 95 checked

    // Edge 105: the second fresh sample is now two ticks old.
    #4  sub.exp_x = 4'd4; sub.exp_u = 4'b0110;         // t=100
    #6;                      // t=106, edge 105 checked

    if (errors + sub.errors + killer.errors == 0)
      $display("PASSED");
    else
      $display("FAILED errors=%0d", errors + sub.errors + killer.errors);
    $finish;
  end
endmodule
