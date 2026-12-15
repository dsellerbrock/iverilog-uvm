module top;
  logic [1:0] va [3:2];
  initial begin
    va[3] = 2'b10;
    #1 $finish;
  end
endmodule
