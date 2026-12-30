// IEEE 1800-2017/2023 14.15: dynamic selectors of sampled fixed-array words
// and virtual-interface clocking inputs freeze when the wait executes.
`timescale 1ns/1ps
interface issue4241_sel_if;
  logic clk;
  logic [3:0] d;
  clocking cb @(posedge clk);
    input d;
  endclocking
  modport mp(clocking cb, inout clk, inout d);
endinterface

module issue4241_fixed_vif_clocking_select;
  bit clk = 0;
  bit [3:0] fd[2];
  integer i = 0;
  integer j = 0;
  integer woke = 0;
  integer errors = 0;

  clocking cb @(posedge clk);
    input fd;
  endclocking

  issue4241_sel_if bus();
  virtual issue4241_sel_if.mp vif;

  initial forever #5 clk = ~clk;
  always @(clk) bus.clk = clk;

  task automatic check(input bit ok, input string what);
    if (!ok) begin
      $display("FAILED %s at %0t", what, $time);
      errors += 1;
    end
  endtask

  initial begin
    vif = bus;

    // Case 1: a sampled fixed-array word selector freezes on the original word.
    @(cb);
    fd[0] = 0; fd[1] = 0; i = 0; woke = 0;
    fork
      begin @(posedge cb.fd[i]); woke += 1; end
      begin
        #1 i = 1;
        @(negedge clk); fd[1] = 4'b0001;
        @(posedge clk); #1;
        check(woke == 0, "fixed-array word selector retargeted");
        @(negedge clk); fd[0] = 4'b0001;
        @(posedge clk); #1;
        check(woke == 1, "fixed-array word selector missed original word");
      end
    join

    // Case 2: word selector and packed bit selector both freeze.
    @(cb);
    fd[0] = 0; fd[1] = 0; i = 0; j = 0; woke = 0;
    fork
      begin @(posedge cb.fd[i][j]); woke += 1; end
      begin
        #1 i = 1; j = 1;
        @(negedge clk); fd[1] = 4'b0010;
        @(posedge clk); #1;
        check(woke == 0, "word-plus-packed selectors retargeted");
        @(negedge clk); fd[0] = 4'b0001;
        @(posedge clk); #1;
        check(woke == 1, "word-plus-packed selectors missed original bit");
      end
    join

    // Case 3: a virtual-interface clocking input through a modport freezes
    // its selector and ignores changes at the newly selected index.
    @(posedge clk);
    vif.d = 0; i = 0; woke = 0;
    fork
      begin @(posedge vif.cb.d[i]); woke += 1; end
      begin
        #1 i = 3;
        @(negedge clk); vif.d = 4'b1000;
        @(posedge clk); #1;
        check(woke == 0, "modport VIF selector retargeted");
        @(negedge clk); vif.d = 4'b1001;
        @(posedge clk); #1;
        check(woke == 1, "modport VIF selector missed original bit");
      end
    join

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED count=%0d", errors);
    $finish;
  end

  initial begin
    #200 $fatal(1, "timeout");
  end
endmodule
