class issue4155_nested;
  rand int value;
  rand int other;
  constraint invalid_nested { $signed((value += 1)) > 0; }
  constraint legal { other inside {[2:4]}; }
endclass

module issue4155_nested_unsafe;
  initial begin
    issue4155_nested item;
    item = new;
    item.value = 7;
    item.other = 9;
    if (item.randomize() != 0)
      $display("FAILED nested return");
    if (item.value != 7 || item.other != 9)
      $display("FAILED nested state value=%0d other=%0d", item.value, item.other);
    item.invalid_nested.constraint_mode(0);
    if (item.randomize() != 1)
      $display("FAILED legal return");
    if (!(item.other inside {[2:4]}))
      $display("FAILED legal other=%0d", item.other);
    $display("PASSED");
  end
endmodule
