// IEEE 1800-2017/2023 9.4.2, 9.4.2.1, 9.4.5, 10.4.2 and 13.3.2:
// an event-controlled nonblocking assignment from an automatic activation
// keeps its captured RHS and destination and updates in the NBA region after
// the task has returned (issue #4314).
module top;
  logic clk = 0;
  logic en = 0;
  event tick;

  int scalar_a = 0;
  int scalar_b = 0;
  int vec [0:3];
  int compound = 0;
  int repeat_val = 0;
  int shadow_val = 0;
  int global_rhs = 0;
  int global_idx = 0;
  bit control_ok = 0;

  always #5 clk = ~clk;

  task automatic arm_scalar_a(input int val);
    scalar_a <= @(posedge clk) val;
  endtask

  task automatic arm_scalar_b(input int val);
    scalar_b <= @(posedge clk) val;
  endtask

  task automatic arm_indexed(input int val, input int idx);
    vec[idx] <= @(posedge clk) val;
  endtask

  task automatic arm_globals;
    vec[global_idx] <= @(posedge clk) global_rhs;
  endtask

  task automatic arm_compound(input int val);
    compound <= @(posedge (clk & en)) val;
  endtask

  task automatic arm_repeat(input int val);
    repeat_val <= repeat(2) @(posedge clk or tick) val;
  endtask

  task automatic arm_shadow;
    static logic local_clk;
    local_clk = 0;
    shadow_val <= @(posedge local_clk) 91;
  endtask

  task automatic automatic_local_wait(output bit done);
    int activation_local;
    activation_local = 0;
    fork
      begin
        #1;
        activation_local = 1;
      end
      begin
        @(activation_local);
        if (activation_local === 1)
          done = 1;
      end
    join
  endtask

  task automatic check_old(input string where);
    if (scalar_a !== 0 || scalar_b !== 0 ||
        vec[0] !== 0 || vec[1] !== 0 || vec[2] !== 0 || vec[3] !== 0 ||
        compound !== 0 || repeat_val !== 0 || shadow_val !== 0)
      $fatal(1, "event-controlled update visible %s", where);
  endtask

  initial begin
    automatic_local_wait(control_ok);
    if (control_ok !== 1)
      $fatal(1, "ordinary automatic wait on activation-local state failed");

    // t=1: arm every automatic task, then let each one return.
    arm_scalar_a(41);
    arm_scalar_b(61);
    arm_indexed(51, 2);
    global_rhs = 52;
    global_idx = 3;
    arm_globals();
    arm_compound(71);
    arm_repeat(81);
    arm_shadow();

    #1; // t=2: all tasks have returned, before the first clock edge
    check_old("before the first event");
    global_rhs = 999;
    global_idx = 0;

    @(posedge clk); // t=5: the first clock edge releases the edge-controlled NBAs
    check_old("in the Active region of the first edge");
    #0;
    check_old("in the Inactive region of the first edge");
    #1; // t=6: first NBA round settled
    if (scalar_a !== 41 || scalar_b !== 61 ||
        vec[0] !== 0 || vec[1] !== 0 || vec[2] !== 51 || vec[3] !== 52)
      $fatal(1, "wrong captured scalar or indexed writes");
    if (compound !== 0 || repeat_val !== 0 || shadow_val !== 0)
      $fatal(1, "masked, partial-repeat, or shadow clock updated early");

    // clk is high at t=6, so raising en creates a posedge of clk & en.
    en = 1;
    #1; // t=7
    if (compound !== 71)
      $fatal(1, "compound edge update did not complete after task return");

    // The first repeat occurrence was the t=5 clock edge. The named event is
    // the second occurrence and must enqueue the update in the NBA region.
    -> tick;
    if (repeat_val !== 0)
      $fatal(1, "repeat update visible before NBA");
    #0;
    if (repeat_val !== 0)
      $fatal(1, "repeat update visible in Inactive");
    #1; // t=8
    if (repeat_val !== 81)
      $fatal(1, "repeat(2) update missing after second occurrence");

    // The task-local static clock shadows the module clock.
    top.arm_shadow.local_clk = 1;
    if (shadow_val !== 0)
      $fatal(1, "shadow update visible before NBA");
    #0;
    if (shadow_val !== 0)
      $fatal(1, "shadow update visible in Inactive");
    #1; // t=9
    if (shadow_val !== 91)
      $fatal(1, "task-local static clock update missing");

    // A released event control must not store again on later occurrences.
    shadow_val = 0;
    top.arm_shadow.local_clk = 0;
    #1; // t=10
    top.arm_shadow.local_clk = 1;
    #1; // t=11
    if (shadow_val !== 0)
      $fatal(1, "shadow event stored a second time");

    scalar_a = 123;
    scalar_b = 124;
    vec[2] = 125;
    vec[3] = 126;
    compound = 127;
    repeat_val = 128;
    -> tick;
    @(posedge clk); // t=15
    #0;
    @(negedge clk); // t=20
    @(posedge clk); // t=25
    #1; // t=26
    if (scalar_a !== 123 || scalar_b !== 124 ||
        vec[2] !== 125 || vec[3] !== 126 ||
        compound !== 127 || repeat_val !== 128 || shadow_val !== 0)
      $fatal(1, "an event-controlled update stored a second time");

    $display("PASSED");
    $finish(0);
  end

  initial begin
    #200;
    $fatal(1, "automatic event-controlled NBA test timed out");
  end
endmodule
