// Issue #4048: multidimensional module arrays and their ranges through VPI.
module issue4048_leaf(input wire [1:0] d, output wire [1:0] q);
  assign q = d;
endmodule

module top;
  logic [11:0] packed_in;
  wire [11:0] packed_out;
  issue4048_leaf connected[3:2][-1:1](packed_in, packed_out);
  issue4048_leaf portless[3:2][-1:1]();

  initial begin
    packed_in = 12'hA5C;
    #1;
    if (packed_out !== 12'hA5C)
      $fatal(1, "packed connection to multidimensional instance array");
    $probe;
  end
endmodule
