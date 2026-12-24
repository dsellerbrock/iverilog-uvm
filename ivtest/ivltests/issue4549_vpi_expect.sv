`timescale 1ns/1ns
module top;
  bit clk;

  always #5 clk = ~clk;

  initial lbl1: expect (@(posedge clk) 1'b1) $display("ok1");
  initial begin lbl2: expect (@(posedge clk) 1'b1) $display("ok2"); end
  initial expect (@(posedge clk) 1'b1) $display("ok3");
  initial begin expect (@(posedge clk) 1'b1) $display("ok4"); end
  always lbl5: expect (@(posedge clk) 1'b1) $display("ok5");
  always expect (@(posedge clk) 1'b1) ;
  initial begin
    expect (@(posedge clk) 1'b1) if (0) $display("dead");
  end
  initial lbl6: expect (@(posedge clk) 1'b0) if (0) $display("dead_if");
  initial lbl7: expect (@(posedge clk) 1'b1) ; else if (0) $display("dead_else");
  initial lbl8: expect (@(posedge clk) 1'b1) repeat (0) $display("dead_repeat");

  initial #30 $finish(0);
endmodule
