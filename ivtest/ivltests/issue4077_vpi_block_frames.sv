// IEEE 1800-2017/2023 9.3.1, 9.3.5 and 37.43-37.44: live VPI frames for
// scoped sequential blocks, including implicit declaring-loop scopes.
`timescale 1ns/1ns
module issue4077_vpi_block_frames;
  int sink;
  int arr[1];

  task static static_task;
    begin : task_blk
      int tval;
      tval = 21;
      $vpi4077probe("task", "0");
      #1;
      $vpi4077probe("task_delay", "0");
    end
  endtask

  function static integer static_func(input integer v);
    begin : func_blk
      int fval;
      fval = v;
      $vpi4077probe("func", "0");
      static_func = fval;
    end
  endfunction

  task automatic entry(input int id);
    begin : entry_blk
      int eval;
      eval = 100 + id;
      $vpi4077probe("entry", id ? "1" : "0");
      #5;
      $vpi4077probe("entry_after", id ? "1" : "0");
      $display("ENTRY %0d %0d", id, eval);
    end
  endtask

  initial begin : inline_blk
    sink = 41;
  end

  initial begin
    $vpi4077probe("bare", "0");
    begin : block_blk
      automatic int auto_val;
      static int static_val;
      auto_val = 5;
      static_val = 6;
      $vpi4077probe("block", "0");
      #3;
      $vpi4077probe("block_delay", "0");
      $display("BLOCK %0d", auto_val);
    end
    begin
      automatic int decl_val;
      decl_val = 8;
      $vpi4077probe("decl", "0");
      $display("DECL %0d", decl_val);
    end
    begin : outer_blk
      automatic int outer_val;
      outer_val = 11;
      $vpi4077probe("outer", "0");
      begin : inner_blk
        automatic int inner_val;
        inner_val = 12;
        $vpi4077probe("inner", "0");
      end
      $vpi4077probe("after_inner", "0");
    end
    begin : disabled_blk
      automatic int dval;
      dval = 13;
      $vpi4077probe("disabled", "0");
      disable disabled_blk;
      $display("BAD disabled block continued");
    end
    $vpi4077probe("after_disable", "0");
    for (int i = 0; i < 1; i = i + 1) begin
      $vpi4077probe("for", "0");
    end
    $vpi4077probe("after_for", "0");
    arr[0] = 3;
    foreach (arr[k]) begin
      $vpi4077probe("foreach", "0");
    end
    $vpi4077probe("after_foreach", "0");
    static_task();
    $vpi4077probe("after_task", "0");
    $display("STATIC_FUNC %0d", static_func(3));
    $vpi4077probe("after_func", "0");
    fork
      entry(0);
      entry(1);
    join_none
    #1;
    $vpi4077probe("both_active", "0");
    #20;
    $vpi4077probe("after_entries", "0");
    $display("SV PASS");
    $vpi4077report;
    $finish;
  end
endmodule
