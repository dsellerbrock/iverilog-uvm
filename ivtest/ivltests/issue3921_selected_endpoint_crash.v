`timescale 1ns/1ps
module drv(output [1:0] Y, input [1:0] D);
  assign Y = D;
endmodule
module rcv(input [1:0] A, output [1:0] Q);
  assign Q = A;
endmodule
module top;
  reg [1:0] din = 2'b00;
  wire [1:0] n, q;
  drv d(.Y(n), .D(din));
  rcv r(.A(n), .Q(q));
  initial begin
    $sdf_annotate("ivltests/issue3921_selected_endpoint_crash.sdf", top);
    #1 din = 2'b11;
    #0.005 $display("t=5ps q=%b", q);
    #0.006 $display("t=11ps q=%b", q);
    #0.010 $display("t=21ps q=%b", q);
    #0.020 $display("t=41ps q=%b", q);
    $finish;
  end
endmodule
