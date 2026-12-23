// IEEE 1800-2017/2023 7.10.1 and 11.3.2/11.5.1: queue `$' selects the
// last element, and a constant receiver index has no side effects.
module issue4556_queue_last_indexed_receiver;
  class box;
    int values[$];
  endclass

  box boxes[$];
  box b0, b1;
  int errors = 0;

  task automatic check(input string name, input int got, input int exp);
    if (got !== exp) begin
      $display("FAIL %s got=%0d exp=%0d", name, got, exp);
      errors = errors + 1;
    end
  endtask

  initial begin
    b0 = new;
    b0.values = {1, 2, 3};
    b1 = new;
    b1.values = {4, 5, 6};
    boxes = {b0, b1};

    boxes[1].values[$] = 9;
    boxes[1].values[$-1] = 8;
    boxes[1].values[$]++;
    boxes[0].values[$] += 5;

    check("set-last", b1.values[2], 10);
    check("set-penultimate", b1.values[1], 8);
    check("add-last", b0.values[2], 8);
    check("untouched-b1-first", b1.values[0], 4);
    check("untouched-b0-first", b0.values[0], 1);
    check("untouched-b0-second", b0.values[1], 2);

    if (errors == 0)
      $display("PASSED");
  end
endmodule
