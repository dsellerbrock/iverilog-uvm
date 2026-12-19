// IEEE 1800-2017/2023 14.4: input and output #0 clocking skews are legal.
module test;
  bit clk, d, q;
  clocking cb @(posedge clk);
    input #0 d;
    output #0 q;
  endclocking

  initial begin
    clk = 0;
    #1 clk = 1;
    #1 $display("PASSED");
  end
endmodule
