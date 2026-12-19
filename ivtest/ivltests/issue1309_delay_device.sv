`timescale 1ns/1ns

module top;
  logic a;
  wire y;
  assign #5 y = a;

  initial begin
    $dprobe();
    a = 0;
    #1 a = 1;
    #2 $dprobe();
    #4 $dprobe();
    #1 $finish(0);
  end
endmodule
