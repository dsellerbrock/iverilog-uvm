// IEEE 1800-2017/2023 21.2.1.7: %p prints a net array in declared range order,
// including multidimensional net arrays.
module issue4603_net_array_percent_p;
  logic [7:0] a = 1, b = 2, c = 3, d = 4;
  wire [7:0] nw1[1:0];
  logic [7:0] vw1[1:0];
  wire [7:0] nw2[1:0][0:1];
  logic [7:0] vw2[1:0][0:1];
  assign nw1[1] = a;
  assign nw1[0] = b;
  assign nw2[1][0] = a;
  assign nw2[0][0] = b;
  assign nw2[0][1] = c;
  assign nw2[1][1] = d;

  initial begin
    vw1[1] = 1; vw1[0] = 2;
    vw2[1][0] = 1; vw2[0][0] = 2; vw2[0][1] = 3; vw2[1][1] = 4;
    #1 $display("net1=%p var1=%p", nw1, vw1);
    $display("net2=%p var2=%p", nw2, vw2);
  end
endmodule
