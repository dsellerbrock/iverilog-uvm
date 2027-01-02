module issue4692_foreach_selector_loop_var;
  class Box;
    int values[string];
  endclass
  Box boxes[2];

  initial begin
    boxes[0] = new;
    boxes[1] = new;
    foreach (boxes[key].values[key])
      $display("key=%0d", key);
  end
endmodule
