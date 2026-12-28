// IEEE 1800-2017/2023 19.3, 9.3.2 and Table 9-1: standalone covergroups
// sample begin and end block events of named fork blocks.  The begin sample
// runs in the spawning activation before branching, and the end sample runs
// once at the exit defined by the join keyword.  An external disable of the
// fork suppresses the end sample.  Issue #4084.
module issue4084_fork_block_events;
  int value;
  int hit_count [1:5];
  int hit_value [1:5][1:4];
  time hit_tick [1:5][1:4];

  function automatic int record_hit(int id, int v);
    hit_count[id] += 1;
    if (hit_count[id] <= 4) begin
      hit_value[id][hit_count[id]] = v;
      hit_tick[id][hit_count[id]] = $time;
    end
    return 0;
  endfunction

  covergroup cg_join @@(begin b_join or end b_join);
    cp: coverpoint record_hit(1, value) { bins hit = {0}; }
  endgroup

  covergroup cg_any @@(begin b_any or end b_any);
    cp: coverpoint record_hit(2, value) { bins hit = {0}; }
  endgroup

  covergroup cg_none @@(begin b_none or end b_none);
    cp: coverpoint record_hit(3, value) { bins hit = {0}; }
  endgroup

  covergroup cg_disable @@(begin b_disable or end b_disable);
    cp: coverpoint record_hit(4, value) { bins hit = {0}; }
  endgroup

  covergroup cg_self_disable @@(begin b_self_disable or end b_self_disable);
    cp: coverpoint record_hit(5, value) { bins hit = {0}; }
  endgroup

  cg_join join_cg = new;
  cg_any any_cg = new;
  cg_none none_cg = new;
  cg_disable disable_cg = new;
  cg_self_disable self_disable_cg = new;

  event disable_ready;
  time t0;
  time parent_tick;
  int parent_value;
  time resume_tick;

  initial begin
    @disable_ready;
    #3;
    disable b_disable;
  end

  initial begin
    // Normal fork...join: one begin before both branches and one end after
    // the last branch completes.
    t0 = $time;
    value = 1;
    fork : b_join
      #3 value = 2;
      #5 value = 4;
    join
    value = 9;
    if (hit_count[1] != 2)
      $fatal(1, "fork join sampled %0d block events, expected 2", hit_count[1]);
    if (hit_value[1][1] != 1 || hit_tick[1][1] != t0)
      $fatal(1, "fork join begin sample was wrong: value=%0d tick=%0t",
             hit_value[1][1], hit_tick[1][1]);
    if (hit_value[1][2] != 4 || hit_tick[1][2] != t0 + 5)
      $fatal(1, "fork join end sample was wrong: value=%0d tick=%0t",
             hit_value[1][2], hit_tick[1][2]);

    // fork...join_any: the end sample runs when the parent leaves at the
    // first branch, and the detached branch does not sample it again.
    t0 = $time;
    value = 10;
    fork : b_any
      #2 value = 20;
      #6 value = 60;
    join_any
    parent_tick = $time;
    parent_value = value;
    if (hit_count[2] != 2)
      $fatal(1, "fork join_any sampled %0d block events, expected 2",
             hit_count[2]);
    if (hit_value[2][1] != 10 || hit_tick[2][1] != t0)
      $fatal(1, "fork join_any begin sample was wrong: value=%0d tick=%0t",
             hit_value[2][1], hit_tick[2][1]);
    if (hit_value[2][2] != 20 || hit_tick[2][2] != t0 + 2)
      $fatal(1, "fork join_any end sample was wrong: value=%0d tick=%0t",
             hit_value[2][2], hit_tick[2][2]);
    if (parent_tick != t0 + 2 || parent_value != 20)
      $fatal(1, "fork join_any parent exit was wrong: value=%0d tick=%0t",
             parent_value, parent_tick);
    #8;
    if (value != 60 || hit_count[2] != 2)
      $fatal(1, "fork join_any detached branch resampled the end event");
    if (hit_value[2][2] != 20 || hit_tick[2][2] != t0 + 2)
      $fatal(1, "fork join_any detached completion changed the end sample");

    // fork...join_none: the parent exits immediately after spawning, so both
    // samples see the pre-spawn value at that tick.  Detached children run
    // and complete later without another end sample.
    t0 = $time;
    value = 100;
    fork : b_none
      #3 value = 300;
      #7 value = 700;
    join_none
    parent_tick = $time;
    parent_value = value;
    if (hit_count[3] != 2)
      $fatal(1, "fork join_none sampled %0d block events, expected 2",
             hit_count[3]);
    if (hit_value[3][1] != 100 || hit_tick[3][1] != t0)
      $fatal(1, "fork join_none begin sample was wrong: value=%0d tick=%0t",
             hit_value[3][1], hit_tick[3][1]);
    if (hit_value[3][2] != 100 || hit_tick[3][2] != t0)
      $fatal(1, "fork join_none end sample was wrong: value=%0d tick=%0t",
             hit_value[3][2], hit_tick[3][2]);
    if (parent_tick != t0 || parent_value != 100)
      $fatal(1, "fork join_none parent exit was wrong: value=%0d tick=%0t",
             parent_value, parent_tick);
    #8;
    if (value != 700 || hit_count[3] != 2)
      $fatal(1, "fork join_none detached branch resampled the end event");

    // External disable of the named fork kills the branches, wakes the
    // joining parent, and suppresses the end sample.
    t0 = $time;
    value = 50;
    -> disable_ready;
    fork : b_disable
      #4 value = 54;
      #8 value = 58;
    join
    resume_tick = $time;
    if (hit_count[4] != 1)
      $fatal(1, "disabled fork sampled %0d block events, expected 1",
             hit_count[4]);
    if (hit_value[4][1] != 50 || hit_tick[4][1] != t0)
      $fatal(1, "disabled fork begin sample was wrong: value=%0d tick=%0t",
             hit_value[4][1], hit_tick[4][1]);
    if (resume_tick != t0 + 3)
      $fatal(1, "disabled fork parent resumed at %0t, expected %0t",
             resume_tick, t0 + 3);
    value = 59;
    #1;
    if (hit_count[4] != 1 || value != 59)
      $fatal(1, "disabled fork sampled an end event after resume");

    // A branch that disables its own named fork suppresses the end sample too.
    t0 = $time;
    value = 70;
    fork : b_self_disable
      #2 disable b_self_disable;
      #5 value = 75;
    join
    resume_tick = $time;
    if (hit_count[5] != 1)
      $fatal(1, "self-disabled fork sampled %0d block events, expected 1",
             hit_count[5]);
    if (hit_value[5][1] != 70 || hit_tick[5][1] != t0)
      $fatal(1, "self-disabled fork begin sample was wrong: value=%0d tick=%0t",
             hit_value[5][1], hit_tick[5][1]);
    if (resume_tick != t0 + 2)
      $fatal(1, "self-disabled fork parent resumed at %0t, expected %0t",
             resume_tick, t0 + 2);

    $display("PASSED");
    $display("issue 4084 fork block events");
    $finish(0);
  end
endmodule
