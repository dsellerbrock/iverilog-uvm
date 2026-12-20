// IEEE 1800-2017/2023 9.4.2, 10.4.2 and 13.3.2: an event control placed in
// persistent event storage may not reference an automatic guard variable.
module issue4315_automatic_guard;
  logic clk = 0;
  int a = 0;

  task automatic arm;
    logic guard;
    guard = 1;
    a <= @(posedge clk iff guard) 1;
  endtask
endmodule
