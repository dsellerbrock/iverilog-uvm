// IEEE 1800-2017/2023 6.7.1 and 28.16.2: a trireg starts as x at its
// charge strength. Its rise/fall delays apply to driven value transitions,
// but a driver turning off leaves the retained charge at once and starts
// the charge decay time without the rise/fall delay.
`timescale 1ns/1ns
module issue3490_trireg_delays;
  logic d = 1, en = 0;
  trireg #(3, 5, 20) t;
  bufif1 (t, d, en);

  initial begin
    #0 $display("t0 %v", t);
    #10 en = 1;
    #0 $display("t10 %v", t);
    #3 $display("t13 %v", t);
    #7 en = 0;
    #0 $display("t20 %v", t);
    #20 #0 $display("t40 %v", t);
  end
endmodule
