module issue4692_foreach_selector_outer_shadow;
  class Box;
    int values[string];
  endclass
  Box boxes[2];
  int key = 1;

  initial begin
    boxes[0] = new;
    boxes[1] = new;
    boxes[0].values["zero"] = 10;
    boxes[1].values["one"] = 20;
    foreach (boxes[key].values[key]) begin
      $display("%s=%0d", key, boxes[1].values[key]);
      if (key !== "one")
        $fatal(1, "wrong selector binding");
    end
    if (key !== 1)
      $fatal(1, "outer selector changed");
    $display("PASS");
  end
endmodule
