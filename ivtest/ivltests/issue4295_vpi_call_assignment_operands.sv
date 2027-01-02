// Assignment-operand VPI calls share the canonical call handle and evaluate
// only through a value request or normal HDL execution (IEEE 1800-2017/2023
// 36.8.2, 37.3.5, 38.15).
module top;
  int arr [0:63];
  int x;
  int ok = 1;

  function automatic int auto_fn(input int v);
    int tmp;
    tmp = v + 1;
    return tmp;
  endfunction

  task automatic run;
    arr[35] = 8'h43;
    x = $issue4295_fn(1) + $issue4295_fn(2);
    x = arr[$issue4295_fn(3)];
    x = auto_fn($issue4295_fn(4));
  endtask

  initial begin
    $issue4295_probe;
    #1;
    run;
    #1;
    if (x !== 37) begin
      $display("FAIL issue4295 final x=%0d expected 37", x);
      ok = 0;
    end
    if (arr[35] !== 8'h43) begin
      $display("FAIL issue4295 arr[35]=%0h expected 43", arr[35]);
      ok = 0;
    end
    if (!$issue4295_finish) ok = 0;
    if (ok) $display("PASS issue4295 assignment operand VPI calls");
    else $display("FAIL issue4295 assignment operand VPI calls");
    $finish;
  end
endmodule
