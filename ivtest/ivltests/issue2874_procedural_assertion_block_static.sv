// IEEE 1800-2017/2023 16.14.6 and 16.14.6.1: a procedural concurrent
// assertion may read a static variable declared in its procedure block.
// The synthesized checker must reach the block-scoped variable in both
// named and unnamed blocks.
module issue2874_procedural_assertion_block_static;
  logic clk = 0;
  int n = 0;

  initial begin
    repeat (2) begin
      #5 clk = 1;
      #5 clk = 0;
    end
  end

  always @(posedge clk) begin : b
    static int x = 1;
    x = 1;
    assert property (x) n++;
  end

  always @(posedge clk) begin
    static int y = 1;
    y = 1;
    assert property (y) n++;
  end

  initial #22 begin
    $display("passes=%0d", n);

  end
endmodule
