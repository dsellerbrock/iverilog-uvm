// IEEE 1800-2017/2023 14.15, 9.4.2 and 9.4.2.3: each dynamically selected
// event term freezes its own selector, and every term in an event-or list
// keeps its own occurrence. A rejected iff occurrence updates that term's
// baseline without retargeting later changes of the selector.
`timescale 1ns/1ps
module issue4240_mixed_event_select;
  bit clk = 0;
  bit [3:0] d = 0;
  bit [3:0] e = 0;
  integer didx = 0;
  integer eidx = 0;
  bit other = 0;
  bit guard = 0;
  integer woke = 0;
  integer errors = 0;

  clocking cb @(posedge clk);
    input d;
    input e;
  endclocking

  initial forever #5 clk = ~clk;

  task automatic check(input bit ok, input string what);
    if (!ok) begin
      $display("FAILED %s at %0t", what, $time);
      errors += 1;
    end
  endtask

  initial begin
    // Case 1: a mixed event-or list keeps an ordinary named-edge alternative
    // while the clocking selector is frozen.
    @(cb);
    d = 0; didx = 0; other = 0; woke = 0;
    fork
      begin @(cb.d[didx] or negedge other); woke += 1; end
      begin
        #1 didx = 3;
        @(negedge clk); d = 4'b1000;
        @(posedge clk); #1;
        check(woke == 0, "mixed selector change woke waiter");
        other = 1; #1 other = 0;
        #1;
        check(woke == 1, "mixed named-edge alternative missed");
      end
    join

    // Case 2: two independently selected clocking terms freeze separately.
    @(cb);
    d = 0; e = 0; didx = 0; eidx = 2; woke = 0;
    fork
      begin @(cb.d[didx] or posedge cb.e[eidx]); woke += 1; end
      begin
        #1 didx = 3; eidx = 0;
        @(negedge clk); d = 4'b1000; e = 4'b0001;
        @(posedge clk); #1;
        check(woke == 0, "two-term selector change woke waiter");
        @(negedge clk); d = 4'b0000; e = 4'b0101;
        @(posedge clk); #1;
        check(woke == 1, "two-term original selected term missed");
      end
    join

    // Case 3: a false-guarded edge is rejected; changing the selector must not
    // retarget the retry, and the original bit must still update its baseline.
    @(cb);
    d = 0; didx = 0; guard = 0; woke = 0;
    fork
      begin @(posedge cb.d[didx] iff guard); woke += 1; end
      begin
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1 guard = 1;
        @(negedge clk); didx = 3; d = 4'b1001;
        @(posedge clk); #1;
        check(woke == 0, "guarded waiter retargeted after rejection");
        @(negedge clk); d = 4'b1000;
        @(posedge clk); #1;
        check(woke == 0, "guarded falling edge woke waiter");
        @(negedge clk); d = 4'b1001;
        @(posedge clk); #1;
        check(woke == 1, "guarded original bit missed after selector change");
      end
    join

    // Case 4: guards stay attached to their own alternative in an event-or
    // list; a rejected clocking occurrence cannot admit another term.
    @(cb);
    d = 0; didx = 0; other = 0; guard = 0; woke = 0;
    fork
      begin @(cb.d[didx] iff guard or negedge other iff guard); woke += 1; end
      begin
        @(negedge clk); d = 4'b0001;
        @(posedge clk); #1 guard = 1; didx = 3;
        @(negedge clk); d = 4'b1001;
        @(posedge clk); #1;
        check(woke == 0, "guarded event-or selector change woke waiter");
        other = 1; #1 other = 0;
        #1;
        check(woke == 1, "guarded event-or named alternative missed");
      end
    join

    // Case 5: automatic re-entry and disable cancellation keep frozen state.
    @(cb);
    d = 0; didx = 0; woke = 0;
    fork
      begin
        fork
          begin @(cb.d[didx]); woke += 1; end
          begin @(cb.d[2]); woke += 10; end
        join_any
        disable fork;
      end
      begin
        #1 didx = 2;
        @(negedge clk); d = 4'b0100;
        @(posedge clk); #1;
        check(woke == 10, "independent frozen waiters/cancellation failed");
      end
    join

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end

  initial begin
    #500 $fatal(1, "timeout");
  end
endmodule
