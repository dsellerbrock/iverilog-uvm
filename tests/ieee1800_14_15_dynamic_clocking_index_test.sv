// IEEE 1800-2017/2023 14.15: in an event control such as
// @(posedge cb.d[index]) on a clocking-block input, the dynamic index is
// evaluated once when the event control executes; a later change of the
// index must not redirect the wait to a different bit. A constant index
// keeps watching just its selected bit, and a NEW event control after an
// index change evaluates the index afresh.
// Prints a line starting with PASS only when all three cases hold.
// Clock edges (posedge) occur at t=5,15,25,...
`timescale 1ns/1ps
module ieee1800_14_15_dynamic_clocking_index_test;
  bit clk = 0;
  bit [1:0] d = 0;
  integer index = 0;
  int woke = 0;
  int failures = 0;

  clocking cb @(posedge clk);
    input d;
  endclocking

  initial forever #5 clk = ~clk;

  task automatic check(bit condition, string msg);
    if (!condition) begin
      failures += 1;
      $display("FAIL: %s", msg);
    end
  endtask

  initial begin
    @(cb);   // t=5: sampled d = 2'b00
    // Case 1: freeze the index at 0; the index and bit1 change, then bit0.
    woke = 0;
    fork
      begin @(posedge cb.d[index]); woke = 1; end
      begin
        #1; index = 1; d = 2'b10;  // t=15 edge raises only bit1
        #10;                       // t=16, past that edge
        check(!woke, "index change redirected the wait");
        d = 2'b11;                 // t=25 edge raises frozen bit0
        #10;
        check(woke, "frozen indexed bit failed to trigger");
      end
    join

    // Case 2: constant index control; only the selected bit matters.
    d = 2'b00;
    @(cb);   // t=35: sampled d = 2'b00
    woke = 0;
    fork
      begin @(posedge cb.d[1]); woke = 1; end
      begin
        #1; d = 2'b01;             // t=45 edge raises only bit0
        #10;
        check(!woke, "constant-index wait woke on unselected bit");
        d = 2'b11;                 // t=55 edge raises selected bit1
        #10;
        check(woke, "constant-index wait missed selected bit");
      end
    join

    // Case 3: a fresh event control evaluates the current index (now 0).
    d = 2'b00;
    @(cb);   // t=65: sampled d = 2'b00
    index = 0;
    woke = 0;
    fork
      begin @(posedge cb.d[index]); woke = 1; end
      begin
        #1; d = 2'b01;             // t=75 edge raises only bit0
        #10;
        check(woke, "fresh control did not evaluate current index");
      end
    join

    if (failures == 0) $display("PASS: dynamic clocking index freeze");
    $finish;
  end

  initial begin
    #200;
    $display("FAIL: timeout");
    $finish;
  end
endmodule
