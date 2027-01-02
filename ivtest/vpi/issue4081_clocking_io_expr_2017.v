// Issue #4081: clocking I/O declarations expose their referenced
// expressions through vpiExpr (IEEE 1800-2017/2023 14.3-14.5, 37.46/37.48),
// including implicit bindings and explicit expression mappings.
module sub(input logic clk);
  logic [1:0] sig;
endmodule

interface bus_if(input logic clk);
  wire wn;
  logic lv;
  assign wn = lv;
  logic [1:0] bidir;
  logic [3:0] vec;
  logic [3:0] b;
  logic [1:0] a;
  logic [1:0] bidx;
  sub u_sub(clk);
  clocking cb @(posedge clk);
    input wn;
    input lv;
    inout bidir;
    input hs = u_sub.sig;
    input ps = vec[3:2];
    input cc = {a, b[bidx +: 2]};
  endclocking
endinterface

module issue4081_clocking_io_expr;
  logic clk = 0;
  bus_if i0(clk);
  bus_if i1(clk);

  initial begin
    i0.lv = 1'b0; i0.bidir = 2'b10; i0.vec = 4'b1101;
    i0.a = 2'b01; i0.b = 4'b1011; i0.bidx = 2'd1;
    i0.u_sub.sig = 2'b11;
    i1.lv = 1'b1; i1.bidir = 2'b01; i1.vec = 4'b0110;
    i1.a = 2'b10; i1.b = 4'b0100; i1.bidx = 2'd0;
    i1.u_sub.sig = 2'b10;
    #1;
    $check4081(0);
    i0.lv = 1'b1; i0.bidir = 2'b01; i0.vec = 4'b0011;
    i0.a = 2'b11; i0.b = 4'b1110; i0.bidx = 2'd2;
    i0.u_sub.sig = 2'b00;
    i1.lv = 1'b0; i1.bidir = 2'b10; i1.vec = 4'b1001;
    i1.a = 2'b00; i1.b = 4'b0111; i1.bidx = 2'd1;
    i1.u_sub.sig = 2'b01;
    #1;
    $check4081(1);
    $finish;
  end
endmodule
