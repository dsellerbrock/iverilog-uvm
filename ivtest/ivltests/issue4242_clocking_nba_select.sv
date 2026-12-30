// IEEE 1800-2017/2023 14.15, 9.4.5 and 4.9.4: an event-controlled
// nonblocking assignment captures its operands, destination and event
// selectors when the statement executes.
`timescale 1ns/1ps
module issue4242_clocking_nba_select;
  bit clk = 0;
  bit [3:0] d = 0;
  integer i = 0;
  integer j = 3;
  bit guard = 0;
  bit [3:0] q = 0;
  bit [3:0] q2 = 0;
  bit [3:0] qa[2];
  integer errors = 0;

  clocking cb @(posedge clk);
    input d;
  endclocking

  initial forever #5 clk = ~clk;

  task automatic check(input bit ok, input string what);
    if (!ok) begin
      $display("FAILED %s at %0t", what, $time);
      errors += 1;
    end
  endtask

  initial begin
    qa[0] = 0; qa[1] = 0;

    // Case 1: the RHS and LHS index are captured at issue, and the pending
    // assignment outlives the producer process.
    fork
      begin
        automatic integer li = 0;
        automatic bit [3:0] rv = 4'h3;
        qa[li] <= @(posedge cb.d[i]) rv;
        li = 1;
        rv = 4'h5;
      end
      begin
        #1 i = 0;
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1;
        check(qa[0] == 4'h3 && qa[1] == 0,
              "captured RHS/LHS or producer exit");
      end
    join

    @(negedge clk); d = 0;
    @(posedge clk); #1;

    // Case 2: overlapping pending assignments keep separate frozen selectors.
    q = 0; q2 = 0; i = 0; j = 3;
    fork
      q <= @(posedge cb.d[i]) 4'hA;
      q2 <= @(posedge cb.d[j]) 4'hB;
      begin
        #1 i = 3; j = 0;
        @(negedge clk); d = 4'b1000;
        @(posedge clk); #1;
        check(q == 0 && q2 == 4'hB, "overlapping first selected");
        @(negedge clk); d = 4'b0000;
        @(posedge clk); #1;
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1;
        check(q == 4'hA, "overlapping second selected");
      end
    join

    // Case 3: a repeat count uses the same frozen selector and counts only
    // qualifying occurrences.
    @(negedge clk); d = 0;
    @(posedge clk); #1;
    q = 0; i = 0;
    fork
      q <= repeat (2) @(posedge cb.d[i]) 4'hC;
      begin
        #1 i = 3;
        @(negedge clk); d = 4'b0010;
        @(posedge clk); #1;
        check(q == 0, "repeat after wrong bit");
        @(negedge clk); d = 4'b0000;
        @(posedge clk); #1;
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1;
        check(q == 0, "repeat after one occurrence");
        @(negedge clk); d = 4'b0000;
        @(posedge clk); #1;
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1;
        check(q == 4'hC, "repeat second occurrence");
      end
    join

    // Case 4: a rejected guarded occurrence neither delivers nor consumes the
    // pending assignment, and the selector stays frozen across the retry.
    @(negedge clk); d = 0;
    @(posedge clk); #1;
    q = 0; i = 0; guard = 0;
    fork
      q <= @(posedge cb.d[i] iff guard) 4'hA;
      begin
        #1 i = 3;
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1 guard = 1;
        check(q == 0, "guarded rejected delivered");
        @(negedge clk); d = 4'b0000;
        @(posedge clk); #1;
        check(q == 0, "guarded falling edge woke");
        @(negedge clk); d = 4'b1000;
        @(posedge clk); #1;
        check(q == 0, "guarded retargeted");
        @(negedge clk); d = 4'b1001;
        @(posedge clk); #1;
        check(q == 4'hA, "guarded original missed");
      end
    join

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end

  initial begin
    #400 $fatal(1, "timeout");
  end
endmodule
