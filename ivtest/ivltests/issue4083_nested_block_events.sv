// IEEE 1800-2017/2023 19.3: standalone covergroups sample begin and end block
// events of nested named sequential blocks.  The block-event path selects the
// exact hierarchical block, and normal loop jumps still fire the end event.
// Issue #4083.
module issue4083_nested_block_events;
  int value = 0;
  int i;

  covergroup cg_a @@(begin a.inner or end a.inner);
    cp: coverpoint value {
      bins target = {1};
    }
  endgroup

  covergroup cg_b @@(begin b.inner or end b.inner);
    cp: coverpoint value {
      bins target = {1};
    }
  endgroup

  covergroup cg_nested @@(begin outer.inner or end outer.inner);
    cp: coverpoint value {
      bins pre = {1};
      bins post = {2};
    }
  endgroup

  covergroup cg_repeat @@(end repeat_block.inner);
    option.at_least = 2;
    cp: coverpoint value {
      bins target = {1};
    }
  endgroup

  covergroup cg_self_disabled @@(end self_disable.inner);
    cp: coverpoint value {
      bins bad = {2};
    }
  endgroup

  covergroup cg_other_disabled @@(end other_disable.victim);
    cp: coverpoint value {
      bins bad = {5};
    }
  endgroup

  covergroup cg_jump @@(end jump_block);
    cp: coverpoint value {
      bins target = {7};
    }
  endgroup

  covergroup cg_continue @@(end continue_block);
    cp: coverpoint value {
      bins first = {7};
      bins second = {8};
    }
  endgroup

  covergroup cg_mixed @@(begin sample_task or end mixed.leaf);
    cp: coverpoint value {
      bins task_entry = {9};
      bins leaf_exit = {10};
    }
  endgroup

  cg_a a_cg = new;
  cg_b b_cg = new;
  cg_nested nested_cg = new;
  cg_repeat repeat_cg = new;
  cg_self_disabled self_disabled_cg = new;
  cg_other_disabled other_disabled_cg = new;
  cg_jump jump_cg = new;
  cg_continue continue_cg = new;
  cg_mixed mixed_cg = new;

  task sample_task;
    value = 9;
  endtask

  initial begin : other_disable
    begin : victim
      value = 5;
      #10;
    end
  end

  initial begin
    #5 disable other_disable.victim;
  end

  initial begin
    if (a_cg.get_inst_coverage() != 0.0
        || b_cg.get_inst_coverage() != 0.0
        || nested_cg.get_inst_coverage() != 0.0
        || repeat_cg.get_inst_coverage() != 0.0
        || self_disabled_cg.get_inst_coverage() != 0.0
        || other_disabled_cg.get_inst_coverage() != 0.0
        || jump_cg.get_inst_coverage() != 0.0
        || continue_cg.get_inst_coverage() != 0.0
        || mixed_cg.get_inst_coverage() != 0.0)
      $fatal(1, "block event sampled before any target ran");

    // The hierarchical path selects b.inner and does not sample a.inner.
    begin : b
      value = 1;
      begin : inner
        value = 1;
      end
    end
    if (b_cg.get_inst_coverage() != 100.0
        || a_cg.get_inst_coverage() != 0.0)
      $fatal(1, "hierarchical selection sampled the wrong nested block");

    begin : a
      value = 1;
      begin : inner
        value = 1;
      end
    end
    if (a_cg.get_inst_coverage() != 100.0)
      $fatal(1, "a.inner did not sample");

    // The begin event sees the entry value and the end event sees the final
    // value of the nested block.
    begin : outer
      value = 1;
      begin : inner
        value = 2;
      end
      value = 0;
    end
    if (nested_cg.get_inst_coverage() != 100.0)
      $fatal(1, "nested begin/end values were not both sampled");

    // A repeated entry samples the end event once per entry.
    value = 1;
    for (i = 0; i < 2; i = i + 1) begin : repeat_block
      begin : inner
        value = 1;
      end
      if (i == 0 && repeat_cg.get_inst_coverage() != 0.0)
        $fatal(1, "first nested end event did not sample once");
    end
    if (repeat_cg.get_inst_coverage() != 100.0)
      $fatal(1, "second nested end event did not sample");

    // A disable of the nested block suppresses its end event.
    value = 2;
    begin : self_disable
      begin : inner
        value = 2;
        disable inner;
        value = 0;
      end
    end
    if (self_disabled_cg.get_inst_coverage() != 0.0)
      $fatal(1, "self-disable sampled the nested end event");

    // A normal break or continue out of a monitored block fires its end event.
    for (i = 0; i < 3; i = i + 1) begin : jump_block
      value = 7;
      break;
    end
    if (jump_cg.get_inst_coverage() != 100.0)
      $fatal(1, "break skipped the monitored end event");

    for (i = 0; i < 2; i = i + 1) begin : continue_block
      value = (i == 0) ? 7 : 8;
      if (i == 0) continue;
    end
    if (continue_cg.get_inst_coverage() != 100.0)
      $fatal(1, "continue skipped the monitored end event");

    // A mixed list combines a task begin event with a nested block end event.
    value = 9;
    sample_task();
    begin : mixed
      value = 10;
      begin : leaf
        value = 10;
      end
    end
    if (mixed_cg.get_inst_coverage() != 100.0)
      $fatal(1, "mixed task and nested block events did not sample");

    #20;
    if (other_disabled_cg.get_inst_coverage() != 0.0)
      $fatal(1, "disable from a second process sampled the end event");

    $display("PASSED");
    $display("issue 4083 nested block events");
    $finish(0);
  end
endmodule
