// IEEE 1800-2017/2023 19.3: standalone covergroups sample the begin and end
// block events of same-scope functions and named blocks, as well as tasks.
// Issue #3620.
module issue3620_block_events;
  int mode = 0;
  int r;

  covergroup cg_fn_begin @@(begin read_state);
    cp: coverpoint mode {
      bins entry = {0};
      bins after_body = {1};
    }
  endgroup

  covergroup cg_fn_end @@(end read_state);
    cp: coverpoint mode {
      bins after_body = {1};
    }
  endgroup

  covergroup cg_fn_return @@(begin read_early or end read_early);
    cp: coverpoint mode {
      bins entry = {0};
      bins after_body = {1};
    }
  endgroup

  covergroup cg_block @@(begin named_block or end named_block);
    cp: coverpoint mode {
      bins entry = {0};
      bins inside_value = {3};
    }
  endgroup

  covergroup cg_block_disabled @@(end disabled_block);
    cp: coverpoint mode {
      bins inside_value = {4};
    }
  endgroup

  cg_fn_begin fn_begin = new;
  cg_fn_end fn_end = new;
  cg_fn_return fn_ret = new;
  cg_block blk = new;
  cg_block_disabled blk_dis = new;

  function automatic int read_state(input int x);
    mode = 1;
    read_state = x;
  endfunction

  function automatic int read_early(input int x);
    mode = 1;
    return x;
  endfunction

  initial begin
    if (fn_begin.get_inst_coverage() != 0.0
        || fn_end.get_inst_coverage() != 0.0
        || fn_ret.get_inst_coverage() != 0.0
        || blk.get_inst_coverage() != 0.0
        || blk_dis.get_inst_coverage() != 0.0)
      $fatal(1, "block event sampled before any target ran");

    // A normal function return samples begin at entry and end at exit.
    mode = 0;
    r = read_state(5);
    if (r != 5)
      $fatal(1, "read_state returned %0d", r);
    if (fn_begin.get_inst_coverage() != 50.0)
      $fatal(1, "begin function event did not sample the entry state");
    if (fn_end.get_inst_coverage() != 100.0)
      $fatal(1, "end function event did not sample the exit state");

    // An explicit return is a normal function end and samples its end event
    // (IEEE 1800-2023 19.3 only skips it when the function is disabled).
    mode = 0;
    r = read_early(7);
    if (r != 7)
      $fatal(1, "read_early returned %0d", r);
    if (fn_ret.get_inst_coverage() != 100.0)
      $fatal(1, "explicit return did not sample the end function event");

    // A named block samples at entry and normal completion.
    mode = 0;
    begin : named_block
      mode = 3;
    end
    if (blk.get_inst_coverage() != 100.0)
      $fatal(1, "named block begin/end events did not both sample");

    // A disable aborts the block and skips its end event.
    mode = 0;
    begin : disabled_block
      mode = 4;
      disable disabled_block;
      mode = 0;
    end
    if (blk_dis.get_inst_coverage() != 0.0)
      $fatal(1, "end named-block event sampled after disable");

    $display("PASSED");
    $finish;
  end
endmodule
