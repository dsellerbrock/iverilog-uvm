// Standalone covergroups sample begin and end block events of a task in
// the same scope (IEEE 1800-2017/2023 19.3, Syntax 19-1).
// Issue #4082, part 1.
module issue4082_task_block_events;
  int value = 0;

  covergroup cg_begin @@(begin pre_set);
    cp: coverpoint value {
      bins before_body = {0};
    }
  endgroup

  covergroup cg_end @@(end set_one);
    cp: coverpoint value {
      bins body_value = {1};
    }
  endgroup

  covergroup cg_both @@(begin twice or end twice);
    cp: coverpoint value {
      bins at_entry = {1};
      bins at_exit = {2};
    }
  endgroup

  covergroup cg_dedup @@(end dedupe or end dedupe);
    option.at_least = 2;
    cp: coverpoint value {
      bins body_value = {1};
    }
  endgroup

  covergroup cg_disabled @@(end stopped);
    cp: coverpoint value {
      bins unreachable = {2};
    }
  endgroup

  cg_begin i_begin = new;
  cg_end i_end = new;
  cg_both i_both = new;
  cg_dedup i_dedup = new;
  cg_disabled i_disabled = new;

  // The begin event samples the entry state, before the body runs.
  task pre_set;
    value = 1;
  endtask

  task set_one;
    value = 1;
  endtask

  task twice;
    value = 2;
  endtask

  task dedupe;
    value = 1;
  endtask

  // A disable bypasses the end event.
  task stopped;
    value = 2;
    disable stopped;
    value = 3;
  endtask

  initial begin
    if (i_begin.get_inst_coverage() != 0.0)
      $fatal(1, "begin event sampled before the task was called");

    pre_set();
    if (i_begin.get_inst_coverage() != 100.0)
      $fatal(1, "begin event did not sample the state before the task body");
    if (i_end.get_inst_coverage() != 0.0)
      $fatal(1, "end event of a different task fired");

    set_one();
    if (i_end.get_inst_coverage() != 100.0)
      $fatal(1, "end event did not sample after the last task statement");

    twice();
    if (i_both.get_inst_coverage() != 100.0)
      $fatal(1, "begin and end events of one task did not both sample");

    // One call reports one end event even though the list names it twice.
    dedupe();
    if (i_dedup.get_inst_coverage() != 0.0)
      $fatal(1, "repeated end event reference sampled more than once");
    dedupe();
    if (i_dedup.get_inst_coverage() != 100.0)
      $fatal(1, "repeated end event reference did not sample each call");

    stopped();
    if (i_disabled.get_inst_coverage() != 0.0)
      $fatal(1, "end event sampled after the task was disabled");

    $display("PASSED");
    $display("issue 4082 task block events");
    $finish;
  end
endmodule
