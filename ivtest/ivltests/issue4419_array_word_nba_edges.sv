// #4419: a fixed bit of a static fixed-size unpacked-array word must keep
// every NBA edge pulse for an event control, including from an automatic
// task and when two NBAs return the bit to its old value in one time step
// (IEEE 1800-2017/2023 7.4.2, 11.5.1, 9.4.2).
//
// NetESignal::synthesize now places the constant word alias in the array's
// static storage scope, so the fixed projection is a static part node that
// publishes the stored baseline and every NBA update. The event probe stays
// in the (possibly automatic) waiter scope.

module t;

  logic [7:0] words [0:1];

  int static_wakes = 0;
  int auto_wakes = 0;
  int neighbor_wakes = 0;
  int errors = 0;

  task automatic waiter();
    @(posedge words[1][3]) auto_wakes = auto_wakes + 1;
  endtask

  task automatic neighbor_waiters();
    fork
      begin @(posedge words[0][3]) neighbor_wakes = neighbor_wakes + 1; end
      begin @(posedge words[1][4]) neighbor_wakes = neighbor_wakes + 1; end
    join_none
  endtask

  task automatic check_int(input string what, input int got, input int want);
    if (got !== want) begin
      errors = errors + 1;
      $display("FAILED %s: got %0d want %0d", what, got, want);
    end
  endtask

  initial begin
    #1;
    @(posedge words[1][3]) static_wakes = static_wakes + 1;
  end

  initial begin
    words[0] = 8'h00;
    words[1] = 8'h00;
    #1;

    // Phase A: a same-time-step 0->1->0 pulse, two overlapping automatic
    // invocations, and armed neighbors on another word and another bit.
    fork
      waiter();
      waiter();
    join_none
    neighbor_waiters();
    #1;
    words[1][3] <= 1'b1;
    words[1][3] <= 1'b0;
    #1;
    check_int("phase A static", static_wakes, 1);
    check_int("phase A auto", auto_wakes, 2);
    check_int("phase A neighbor", neighbor_wakes, 0);

    // Phase B: whole-word NBA writes that change and clear the same bit.
    fork
      waiter();
      waiter();
    join_none
    #1;
    words[1] <= 8'h08;
    words[1] <= 8'h00;
    #1;
    check_int("phase B auto", auto_wakes, 4);
    check_int("phase B neighbor", neighbor_wakes, 0);

    // Phase C: a later 0->X->0 pulse observed by a fresh activation.
    fork
      waiter();
    join_none
    #1;
    words[1][3] <= 1'bx;
    words[1][3] <= 1'b0;
    #1;
    check_int("phase C auto", auto_wakes, 5);
    check_int("phase C neighbor", neighbor_wakes, 0);

    if (errors != 0)
      $fatal(1, "FAILED: %0d mismatches", errors);
    $display("PASSED");
  end

endmodule
