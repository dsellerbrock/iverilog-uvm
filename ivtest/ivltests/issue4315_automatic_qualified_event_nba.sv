// IEEE 1800-2017/2023 9.4.2.1, 9.4.2.3, 9.4.5, 10.4.2 and 13.3.2:
// an automatic task can return after arming a qualified event-controlled
// nonblocking assignment; each raw occurrence is qualified synchronously by
// its guard and every qualifying occurrence counts, including several in one
// time slot (issue #4315).
module top;
  logic clk = 0;
  logic alt = 0;
  logic en = 0;
  logic alt_en = 0;
  event ev1, ev2;
  int simple = 0;
  int or_val = 0;
  int vec [0:3];
  int gvec [0:3];
  int repeat_val = 0;
  int same_slot = 0;
  int alias_val = 0;
  int grhs = 0;
  int gidx = 0;

  task automatic arm_simple(input int val);
    simple <= @(posedge clk iff en) val;
  endtask
  task automatic arm_or(input int val);
    or_val <= @(posedge clk iff (en & 1'b0) or posedge alt iff alt_en) val;
  endtask
  task automatic arm_vec(input int val, input int idx);
    vec[idx] <= @(posedge alt iff en) val;
  endtask
  task automatic arm_globals;
    gvec[gidx] <= @(posedge alt iff en) grhs;
  endtask
  task automatic arm_repeat(input int val);
    repeat_val <= repeat(2) @(ev1 iff en or ev2 iff en) val;
  endtask
  task automatic arm_same_slot(input int val);
    same_slot <= repeat(2) @(posedge alt iff en) val;
  endtask
  task automatic arm_alias(input int val);
    alias_val <= @(ev1 iff en) val;
  endtask

  initial begin
    en = 0; alt_en = 0;
    arm_simple(7);
    arm_or(9);
    arm_vec(51, 2);
    grhs = 52; gidx = 1;
    arm_globals();
    arm_repeat(81);
    arm_same_slot(91);
    #1;
    if (simple !== 0 || or_val !== 0 || vec[2] !== 0 || gvec[1] !== 0 ||
        repeat_val !== 0 || same_slot !== 0)
      $fatal(1, "early update");

    // False, X and Z guards and guard-only transitions do not qualify.
    clk = 1; #1;
    if (simple !== 0) $fatal(1, "false guard qualified");
    clk = 0; #1;
    en = 1; #1;
    if (simple !== 0) $fatal(1, "guard transition qualified");
    en = 1'bx; clk = 1; #1;
    if (simple !== 0) $fatal(1, "X guard qualified");
    clk = 0; en = 1'bz; clk = 1; #1;
    if (simple !== 0) $fatal(1, "Z guard qualified");
    clk = 0; en = 1; #1;
    grhs = 999; gidx = 0;

    // First qualifying clk edge updates in NBA, not Active/Inactive.
    clk = 1;
    if (simple !== 0) $fatal(1, "simple visible Active");
    #0;
    if (simple !== 0) $fatal(1, "simple visible Inactive");
    #1;
    if (simple !== 7) $fatal(1, "simple missing got %0d", simple);

    // Alternate leaf qualifies; captured indexed RHS and globals apply.
    alt_en = 1;
    alt = 1;
    if (or_val !== 0 || vec[2] !== 0 || gvec[1] !== 0)
      $fatal(1, "alt visible Active");
    #0;
    if (or_val !== 0 || vec[2] !== 0 || gvec[1] !== 0)
      $fatal(1, "alt visible Inactive");
    #1;
    if (or_val !== 9) $fatal(1, "alternate leaf got %0d", or_val);
    if (vec[2] !== 51) $fatal(1, "captured index got %0d", vec[2]);
    if (gvec[1] !== 52) $fatal(1, "captured globals got %0d", gvec[1]);

    // Distinct named-event occurrences in one slot satisfy repeat(2).
    -> ev1;
    -> ev2;
    if (repeat_val !== 0) $fatal(1, "repeat visible Active");
    #0;
    if (repeat_val !== 0) $fatal(1, "repeat visible Inactive");
    #1;
    if (repeat_val !== 81) $fatal(1, "repeat got %0d", repeat_val);

    // Distinct signal-edge occurrences in one slot satisfy repeat(2).
    alt = 0; #1;
    alt = 1; alt = 0; alt = 1;
    if (same_slot !== 0) $fatal(1, "same-slot visible Active");
    #0;
    if (same_slot !== 0) $fatal(1, "same-slot visible Inactive");
    #1;
    if (same_slot !== 91) $fatal(1, "same-slot got %0d", same_slot);
    same_slot = 0; alt = 0; alt = 1; #1;
    if (same_slot !== 0) $fatal(1, "repeat stored after exhaustion");

    // Named event variables share the queue named by assignment (15.5.5).
    ev1 = ev2;
    en = 1;
    arm_alias(33);
    #1;
    -> ev2;
    #1;
    if (alias_val !== 33) $fatal(1, "alias queue trigger got %0d", alias_val);

    $display("PASSED");
    $finish(0);
  end

  initial begin
    #100;
    $fatal(1, "qualified automatic NBA test timed out");
  end
endmodule
