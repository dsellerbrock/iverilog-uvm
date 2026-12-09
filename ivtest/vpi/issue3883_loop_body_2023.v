// IEEE 1800-2017 37.64/37.68/37.73 and 1800-2023 37.66/37.70/37.75: a
// repeat, forever, while or do-while statement has a one-to-one vpiStmt
// relationship to its source body (issue #3883).
module top;
  int n = 0;

  task work;
    repeat (2) n = n + 1;
    while (n < 5) begin
      n = n + 1;
      n = n + 1;
    end
    do begin
      n = n + 2;
      n = n + 2;
    end while (n < 7);
    forever
      n = n + 3;
  endtask

  initial begin
    $check_issue3883;
    $finish(0);
  end
endmodule
