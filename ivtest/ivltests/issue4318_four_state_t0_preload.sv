// Issue #4318 (part 2 of #3502): an undelayed continuous assignment from a
// whole packed four-state variable, and a net declaration assignment, get
// the same startup evaluation as the two-state form (IEEE 1800-2017/2023
// 4.9.1, 10.3.1-10.3.2). The destination net sees one time-zero delivery
// in the Active region; a live write before #0 is not overwritten by a
// staged value and later updates keep the ordinary driver path.
`timescale 1ns/1ps

module issue4318_four_state_t0_preload;

  integer failures = 0;

  task check(int ok, string what);
    begin
      if (!ok) begin
        failures += 1;
        $display("FAILED: %s", what);
      end
    end
  endtask

  // C1: four-state source initialized 1: one time-zero posedge, then one
  // negedge when the source drops.
  logic r1 = 1'b1;
  tri t1;
  int np1 = 0, nn1 = 0;
  assign t1 = r1;
  always @(posedge t1) np1 += 1;
  always @(negedge t1) nn1 += 1;

  // C2: four-state source initialized 0: one time-zero negedge.
  logic r2 = 1'b0;
  tri t2;
  int np2 = 0, nn2 = 0;
  assign t2 = r2;
  always @(posedge t2) np2 += 1;
  always @(negedge t2) nn2 += 1;

  // C3: variable destination, not a net: the settled value arrives at time
  // zero.
  logic r3 = 1'b1;
  logic v3;
  int np3 = 0;
  assign v3 = r3;
  always @(posedge v3) np3 += 1;

  // C4: net declaration assignment from a four-state variable.
  logic e4 = 1'b1;
  wire w4 = e4;
  int np4 = 0, nn4 = 0;
  always @(posedge w4) np4 += 1;
  always @(negedge w4) nn4 += 1;

  // C5: mixed 0/1/X/Z value reaches the net once, with the exact value.
  logic [3:0] m5 = 4'b10xz;
  wire [3:0] w5 = m5;
  int n5 = 0;
  always @(w5) n5 += 1;

  // C6: later partial writes take the ordinary path after the startup
  // delivery.
  logic [3:0] r6 = 4'b0000;
  tri [3:0] t6;
  int n6 = 0;
  assign t6 = r6;
  always @(t6) n6 += 1;

  // C7: a live write before #0 wins; the staged default is not replayed.
  logic r7 = 1'b0;
  tri t7;
  int np7 = 0;
  assign t7 = r7;
  always @(posedge t7) np7 += 1;
  initial r7 = 1'b1;

  initial begin
    #1;
    check(t1 === 1'b1 && np1 == 1 && nn1 == 0,
          "C1 four-state initialized 1: one time-zero posedge");
    check(t2 === 1'b0 && np2 == 0 && nn2 == 1,
          "C2 four-state initialized 0: one time-zero negedge");
    check(v3 === 1'b1 && np3 == 1, "C3 variable destination settles at 0");
    check(w4 === 1'b1 && np4 == 1 && nn4 == 0,
          "C4 net declaration assignment delivers at 0");
    check(w5 === 4'b10xz && n5 == 1,
          "C5 mixed 0/1/X/Z value delivered once");
    check(t6 === 4'b0000 && n6 == 1,
          "C6 zero preload delivered once");
    check(t7 === 1'b1 && np7 == 1,
          "C7 live write before #0 is not overwritten");

    r1 = 1'b0;
    e4 = 1'b0;
    r6[1:0] = 2'b11;
    #1;
    check(t1 === 1'b0 && np1 == 1 && nn1 == 1,
          "C1 later source drop reaches the net");
    check(w4 === 1'b0 && np4 == 1 && nn4 == 1,
          "C4 later declaration-assignment update");
    check(t6 === 4'b0011 && n6 == 2,
          "C6 later partial write takes the ordinary path");

    if (failures == 0)
      $display("PASSED");
    else
      $fatal(1, "FAILED: %0d checks", failures);
  end

endmodule
