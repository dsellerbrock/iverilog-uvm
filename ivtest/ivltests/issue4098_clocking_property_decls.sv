// Issue #4098: property declarations inside named clocking blocks belong to
// that block's VPI namespace and expose their formal metadata in each
// elaborated declaration context (IEEE 1800-2017 14.3/16.8/37.46/37.49,
// 1800-2023 14.3/16.8/37.48/37.51).
module inst #(parameter int W = 8)(input logic clk,
                                   input logic [W-1:0] x);
  event tick;
  sequence inner;
    1'b1;
  endsequence

  clocking cb1 @(posedge clk);
    input x;
    property same;
      x != 0;
    endproperty
    property pbase(bit [W-1:0] v = x);
      v != 0;
    endproperty
    property onlycb(
      a,
      bit [3:0] b = 4'b1010,
      logic signed [W-1:0] v = x,
      int n = W + 1,
      property qp = pbase,
      sequence qs = inner,
      bit dis = $inferred_disable,
      bit restart = $inferred_restart,
      bit ic = $inferred_clock,
      event ev = tick);
      x != 0;
    endproperty
  endclocking

  clocking cb2 @(posedge clk);
    input x;
    property same;
      x != 0;
    endproperty
  endclocking

  property same(bit c = 1'b1);
    c;
  endproperty
  property modonly(int n = W);
    n > 0;
  endproperty
endmodule

module issue4098_clocking_property_decls;
  logic clk = 0;
  logic [7:0] x8 = 8'h05;
  logic [15:0] x16 = 16'h0006;
  inst #(.W(8)) u8(clk, x8);
  inst #(.W(16)) u16(clk, x16);
  initial begin
    #1 $check_clocking_property_decls();
    #1 $finish;
  end
endmodule
