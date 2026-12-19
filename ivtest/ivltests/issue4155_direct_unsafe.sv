class issue4155_direct;
  rand int value;
  rand int other;
  constraint invalid_direct { ++value < 1; }
  constraint legal { other inside {[2:4]}; }
endclass

module issue4155_direct_unsafe;
  initial begin
    issue4155_direct item;
    item = new;
    item.value = 7;
    item.other = 9;
    if (item.randomize() != 0)
      $display("FAILED direct return");
    if (item.value != 7 || item.other != 9)
      $display("FAILED direct state value=%0d other=%0d", item.value, item.other);
    item.invalid_direct.constraint_mode(0);
    if (item.randomize() != 1)
      $display("FAILED legal return");
    if (!(item.other inside {[2:4]}))
      $display("FAILED legal other=%0d", item.other);
    $display("PASSED");
  end
endmodule
