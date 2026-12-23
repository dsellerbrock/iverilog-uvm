// IEEE 1800-2017/2023 16.8, 37.49/37.51: ordinary property formals expose
// their declared default expressions in their declaring instances.
module inst #(parameter int W = 8);
  logic [W-1:0] seed;
  property p(x, y = 1'b1, b = W + seed,
             logic signed [67:0] w = 68'shxA5C3_0F5A_1234_5678);
    x && y && (b != 0);
  endproperty
  logic clk = 0;
  always #5 clk = ~clk;
  // The calls override the defaults; VPI still sees the declared defaults.
  assert property (@(posedge clk) p(1'b1, 1'b1, 1'b1, 1'b1));
  assert property (@(posedge clk) p(1'b1));
endmodule

module top;
  inst #(.W(8)) u8();
  inst #(.W(16)) u16();
  initial begin
    u8.seed = 8'd1;
    u16.seed = 16'd2;
    #1 $check_property_formal_defaults();
    u8.seed = 8'd5;
    u16.seed = 16'd7;
    #1 $check_property_formal_defaults();
    #25 $finish;
  end
endmodule
