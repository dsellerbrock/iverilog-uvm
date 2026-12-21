// IEEE 1800-2017/2023 9.4.2, 10.4.2 and 13.3.2: an event control placed in
// persistent event storage may not reference an automatic event selector.
module issue4314_auto_event_selector;
  logic [1:0] v = 0;
  int a = 0;

  task automatic arm;
    int idx;
    idx = 1;
    a <= @(posedge v[idx]) 1;
  endtask
endmodule
