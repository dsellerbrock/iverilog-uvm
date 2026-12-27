// Legal property range forms remain accepted alongside the 16.12.13 checks.
module issue3005_property_range;
  bit clk = 0, a = 1;
  localparam logic [63:0] FAR = 64'h8000_0000_0000_0000;
  always #5 clk = ~clk;
  a1: assert property (@(posedge clk) always [2:$] (1'b1)) else $display("a1 fail %0t", $time);
  a2: assert property (@(posedge clk) always [2:3] (1'b1)) else $display("a2 fail %0t", $time);
  a3: assert property (@(posedge clk) s_eventually [0:$] (a));
  a4: assert property (@(posedge clk) eventually [1:2] (1'b1)) else $display("a4 fail %0t", $time);
  a5: assert property (@(posedge clk) always [1:FAR] (1'b1));
  initial begin
    #22 $display("done");
    $finish;
  end
endmodule
