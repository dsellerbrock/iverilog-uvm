covergroup cg(int initial_goal) with function sample(bit value);
  option.goal = initial_goal + 1;
  cp: coverpoint value;
endgroup

module issue4681_compound_covergroup_goal;
  cg first, second;
  initial begin
    first = new(50);
    second = new(75);
    first.sample(1'b1);
    second.sample(1'b0);
    if (first.option.goal != 51)
      $fatal(1, "first goal=%0d", first.option.goal);
    if (second.option.goal != 76)
      $fatal(1, "second goal=%0d", second.option.goal);
    $display("PASSED");
  end
endmodule
