// IEEE 1800-2017/2023 14.15 and 9.4.2: a standalone procedural wait on a
// dynamic bit or indexed part-select of a clocking input evaluates the
// selector once when the wait executes. Unqualified waits match the selected
// value, and edge waits use the LSB of the selected value (Table 9-2).
`timescale 1ns/1ps
module issue4239_clocking_dynamic_select;
  bit clk = 0;
  bit [3:0] d = 0;
  integer index = 0;
  integer calls = 0;
  integer woke = 0;
  integer errors = 0;

  function automatic integer pick(input integer v);
    calls += 1;
    return v;
  endfunction

  clocking cb @(posedge clk);
    input d;
  endclocking

  initial forever #5 clk = ~clk;

  task automatic check(input integer got, input integer want, input string what);
    if (got !== want) begin
      $display("FAILED: t=%0t %s: got=%0d want=%0d", $time, what, got, want);
      errors += 1;
    end
  endtask

  task wait_static(input integer i, input integer tag);
    @(cb.d[i]);
    woke += tag;
  endtask

  task automatic wait_auto(input integer i, input integer tag);
    @(cb.d[i]);
    woke += tag;
  endtask

  initial begin
    // Case 1: unqualified dynamic bit; freeze index and detect value change.
    d = 4'b0000;
    @(cb);
    index = 0; woke = 0;
    fork
      begin @(cb.d[index]); woke += 1; end
      begin
        #1 index = 3;
        d = 4'b1000;
        #1 check(woke, 0, "live change woke before the next sample");
        #9 check(woke, 0, "unqualified dynamic bit woke on unselected bit");
        d = 4'b1001;
        #10 check(woke, 1, "unqualified dynamic bit missed selected bit");
      end
    join

    // Case 2: unqualified indexed part-select; freeze base and width.
    d = 4'b0000;
    @(cb);
    index = 0; woke = 0;
    fork
      begin @(cb.d[index +: 2]); woke += 1; end
      begin
        #1 index = 2;
        d = 4'b0100;
        #10 check(woke, 0, "indexed part-select woke on other slice");
        d = 4'b0101;
        #10 check(woke, 1, "indexed part-select missed selected slice");
      end
    join

    // Case 3: posedge part-select uses the selected slice LSB (Table 9-2).
    d = 4'b0000;
    @(cb);
    index = 0; woke = 0;
    fork
      begin @(posedge cb.d[index +: 2]); woke += 1; end
      begin
        #1 index = 2;
        d = 4'b0010;
        #10 check(woke, 0, "posedge part-select woke on non-LSB bit");
        d = 4'b0011;
        #10 check(woke, 1, "posedge part-select missed LSB rise");
      end
    join

    // Case 4: negedge part-select uses the selected slice LSB.
    d = 4'b0011;
    @(cb);
    index = 0; woke = 0;
    fork
      begin @(negedge cb.d[index +: 2]); woke += 1; end
      begin
        #1 index = 2;
        d = 4'b0001;
        #10 check(woke, 0, "negedge part-select woke on non-LSB fall");
        d = 4'b0000;
        #10 check(woke, 1, "negedge part-select missed LSB fall");
      end
    join

    // Case 5: selector function is called once per arm, not per sample.
    d = 4'b0000;
    @(cb);
    index = 2; calls = 0; woke = 0;
    fork
      begin @(cb.d[pick(index)]); woke += 1; end
      begin
        #1 index = 0;
        d = 4'b0001;
        #10 check(woke, 0, "function selector woke on unselected bit");
        check(calls, 1, "selector function call after first sample");
        d = 4'b0000;
        #10 check(calls, 1, "selector function call after second sample");
        d = 4'b0100;
        #10 check(woke, 1, "function selector missed selected bit");
        check(calls, 1, "selector function call total");
      end
    join

    // Case 6: staggered calls to one static task keep separate frozen selectors.
    d = 4'b0000;
    @(cb);
    woke = 0;
    fork
      begin
        wait_static(0, 1);
        wait_static(2, 10);
      end
      begin
        #1 d = 4'b0001;
        #10 check(woke, 1, "static task first selector missed");
        d = 4'b0101;
        #10 check(woke, 11, "static task second selector missed");
      end
    join

    // Case 7: automatic re-entry keeps separate frozen selectors.
    d = 4'b0000;
    @(cb);
    woke = 0;
    fork
      begin
        fork
          wait_auto(1, 100);
          wait_auto(3, 1000);
        join_none
        #1 d = 4'b1000;
        #10 check(woke, 1000, "automatic selector isolation");
        d = 4'b1000;
        #10 check(woke, 1000, "automatic selector stable");
        d = 4'b1010;
        #10 check(woke, 1100, "automatic selector missing wake");
      end
    join

    // Case 8: an unknown frozen selector stays X and does not retarget later.
    d = 4'b0000;
    @(cb);
    index = 4'bxxxx; woke = 0;
    fork : unk_blk
      begin @(cb.d[index]); woke += 1; end
      begin
        #1 d = 4'b0001;
        #10 check(woke, 0, "unknown selector woke");
        index = 0;
        d = 4'b0010;
        #10 check(woke, 0, "unknown selector retarget woke");
        d = 4'b0000;
        #10 check(woke, 0, "unknown selector zero woke");
      end
    join_any
    disable unk_blk;

    // Case 9: partially out-of-range slice keeps the valid LSB responsive.
    d = 4'b0000;
    @(cb);
    index = 3; woke = 0;
    fork : oor_blk
      begin @(cb.d[index +: 2]); woke += 1; end
      begin
        #1 d = 4'b0001;
        #10 check(woke, 0, "out-of-range slice woke on lower change");
        d = 4'b1000;
        #10 check(woke, 1, "out-of-range slice missed valid bit change");
      end
    join_any
    disable oor_blk;

    if (errors == 0)
      $display("PASSED");
    $finish;
  end

  initial begin
    #500 $fatal(1, "timeout");
  end
endmodule
