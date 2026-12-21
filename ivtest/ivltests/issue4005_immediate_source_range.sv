// IEEE 1800-2017/2023 39.3.2: simple immediate assertion handles report
// their source range. vpiLineNo keeps the assertion keyword line.
module top;
  logic x = 1;

  task automatic check_task;
    task_assert:
      assert (x) else
        nested_action: assert (x);
  endtask

  initial begin
    begin : named_block
      block_assume: assume (x)
        else
          $error("assume failed");
    end
    cover (x);

    #1;
    $check_immediate_source_range;
    #1 $finish;
  end
endmodule
