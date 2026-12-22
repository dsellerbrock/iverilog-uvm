// IEEE 1800-2017/2023 16.8, 37.51/37.53: ordinary sequence formals expose
// their declared default expressions in their declaring instances.
module inst #(parameter int W = 8);
  logic [W-1:0] seed;
  sequence sq(z, a = 1'b1, b = W + seed);
    z && a && b;
  endsequence
  logic clk = 0;
  // The call supplies an explicit b override; VPI still sees the default.
  assert property (@(posedge clk) sq(1'b1, 1'b1, 1'b1));
endmodule

module top;
  inst #(.W(8)) u8();
  inst #(.W(16)) u16();
  initial begin
    u8.seed = 8'd1;
    u16.seed = 16'd2;
    #1 $check_formal_defaults();
    u8.seed = 8'd5;
    u16.seed = 16'd7;
    #1 $check_formal_defaults();
    #1 $finish;
  end
endmodule
