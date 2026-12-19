// IEEE 1800-2017/2023 11.4.11 and Table 7-1: a continuous conditional
// over unpacked arrays combines elements in declared left-to-right order.
// Matching words pass through; mismatched words under X or Z take the
// element type's default instead of a bitwise merge.
module issue3834_contassign_array_conditional;
  logic sel;
  logic [3:0] l_true1 = 4'd5;
  logic [3:0] l_false1 = 4'd7;
  logic [3:0] b_true1 = 4'd5;
  logic [3:0] b_false1 = 4'd7;

  wire logic [3:0] ltrue [0:1];
  wire logic [3:0] lfalse [0:1];
  wire logic [3:0] ldest [0:1];
  wire bit [3:0] btrue [0:1];
  wire bit [3:0] bfalse [0:1];
  wire bit [3:0] bdest [0:1];

  assign ltrue[0] = 4'd1;
  assign ltrue[1] = l_true1;
  assign lfalse[0] = 4'd1;
  assign lfalse[1] = l_false1;
  assign ldest = sel ? ltrue : lfalse;
  assign btrue[0] = 4'd1;
  assign btrue[1] = b_true1;
  assign bfalse[0] = 4'd1;
  assign bfalse[1] = b_false1;
  assign bdest = sel ? btrue : bfalse;

  // Shifted, reversed destination bounds relative to the arms.
  wire logic [3:0] strue [0:1];
  wire logic [3:0] sfalse [0:1];
  wire logic [3:0] sdest [3:2];
  assign strue[0] = 4'd1;
  assign strue[1] = 4'd5;
  assign sfalse[0] = 4'd1;
  assign sfalse[1] = 4'd7;
  assign sdest = sel ? strue : sfalse;

  // Shifted, reversed arm bounds relative to the destination.
  wire logic [3:0] rtrue [7:6];
  wire logic [3:0] rfalse [7:6];
  wire logic [3:0] rdest [4:5];
  assign rtrue[7] = 4'd1;
  assign rtrue[6] = 4'd5;
  assign rfalse[7] = 4'd1;
  assign rfalse[6] = 4'd7;
  assign rdest = sel ? rtrue : rfalse;

  initial begin
    sel = 1'bx;
    #1;
    if (ldest[0] !== 4'b0001 || ldest[1] !== 4'bxxxx
        || bdest[0] !== 4'b0001 || bdest[1] !== 4'b0000
        || sdest[3] !== 4'b0001 || sdest[2] !== 4'bxxxx
        || rdest[4] !== 4'b0001 || rdest[5] !== 4'bxxxx)
      $fatal(1, "X selection merged instead of using Table 7-1 defaults");

    sel = 1'bz;
    #1;
    if (ldest[0] !== 4'b0001 || ldest[1] !== 4'bxxxx
        || bdest[0] !== 4'b0001 || bdest[1] !== 4'b0000
        || sdest[3] !== 4'b0001 || sdest[2] !== 4'bxxxx
        || rdest[4] !== 4'b0001 || rdest[5] !== 4'bxxxx)
      $fatal(1, "Z selection merged instead of using Table 7-1 defaults");

    sel = 1'b0;
    #1;
    if (ldest[0] !== 4'd1 || ldest[1] !== 4'd7
        || bdest[0] !== 4'd1 || bdest[1] !== 4'd7
        || sdest[3] !== 4'd1 || sdest[2] !== 4'd7
        || rdest[4] !== 4'd1 || rdest[5] !== 4'd7)
      $fatal(1, "false selection did not map declared array positions");

    sel = 1'b1;
    #1;
    if (ldest[0] !== 4'd1 || ldest[1] !== 4'd5
        || bdest[0] !== 4'd1 || bdest[1] !== 4'd5
        || sdest[3] !== 4'd1 || sdest[2] !== 4'd5
        || rdest[4] !== 4'd1 || rdest[5] !== 4'd5)
      $fatal(1, "true selection did not map declared array positions");

    sel = 1'bx;
    l_true1 = 4'd9;
    l_false1 = 4'd11;
    b_true1 = 4'd9;
    b_false1 = 4'd11;
    #1;
    if (ldest[0] !== 4'b0001 || ldest[1] !== 4'bxxxx
        || bdest[0] !== 4'b0001 || bdest[1] !== 4'b0000)
      $fatal(1, "updated arms did not keep X selection defaults");

    sel = 1'b1;
    #1;
    if (ldest[1] !== 4'd9 || bdest[1] !== 4'd9)
      $fatal(1, "updated true arm was not selected");

    sel = 1'b0;
    #1;
    if (ldest[1] !== 4'd11 || bdest[1] !== 4'd11)
      $fatal(1, "updated false arm was not selected");

    $display("PASSED");
    $finish(0);
  end
endmodule
