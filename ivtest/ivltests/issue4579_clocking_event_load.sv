// Issue #4579: load clocking events on child-instance signals/events and
// array elements without VPI.
module child;
  logic clk = 0;
  event ev;
endmodule

module issue4579_clocking_event_load;
  child u();
  logic clk_a [2];
  clocking cb_sig @(u.clk); endclocking
  clocking cb_ev @(u.ev); endclocking
  clocking cb_arr @(clk_a[0]); endclocking
  initial begin
    #1;
    $display("ok");
  end
endmodule
