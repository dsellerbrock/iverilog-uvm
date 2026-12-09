// Control for issue #3065: IEEE 1800-2017/2023 9.4.2 keeps ordinary event
// controls on value-change semantics, so @(posedge d[index]) must follow a
// changed index. The 14.15 clocking-index freeze must not be applied here.
`timescale 1ns/1ps
module issue3065_event_control_dynamic_index;

  bit clk = 0;
  bit [1:0] d = 0;
  integer index = 0;
  int woke = 0;
  int failures = 0;

  initial forever #5 clk = ~clk;

  task automatic check(bit condition, string msg);
    if (!condition) begin
      failures += 1;
      $display("FAIL: %s", msg);
    end
  endtask

  initial begin
    @(posedge clk);   // t=5

    woke = 0;
    fork
      begin @(posedge d[index]); woke = 1; end
      begin
        #1; index = 1;   // t=6: the wait now selects bit 1
        d = 2'b01;       // raises only bit 0, the previously selected bit
        #10;             // t=16
        check(!woke, "ordinary event control kept watching the old bit");
        d = 2'b11;       // raises the newly selected bit 1
        #10;
        check(woke, "ordinary event control did not follow the changed index");
      end
    join

    if (failures == 0)
      $display("PASS: ordinary event control follows a changed index");
    else
      $display("FAIL: %0d check(s) failed", failures);
    $finish;
  end

  initial begin
    #200;
    $fatal(1, "timeout");
  end

endmodule
