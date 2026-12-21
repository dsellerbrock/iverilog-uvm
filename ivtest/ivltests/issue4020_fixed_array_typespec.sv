/* Direct fixed unpacked-array declarations over built-in integral atoms
   (IEEE 1800-2017 37.17, 37.23; 1800-2023 37.17, 37.25). */

module issue4020_fixed_array_typespec;
  logic [7:0] arr [0:3];
  wire logic [7:0] narr [0:1];
  logic [3:0] mat [2:-1][-2:1][5:5];
  logic signed [5:2] vec [3:2];
  bit bare [1:0];
  bit [0:0] one [0:0];
  integer iv [0:1];

  assign narr[0] = 8'h33;

  initial begin
    arr[0] = 8'h12;
    arr[3] = 8'ha5;
    mat[2][-2][5] = 4'h3;
    mat[-1][1][5] = 4'hc;
    vec[2] = -4'sd3;
    bare[0] = 1'b1;
    one[0] = 1'b0;
    iv[1] = -7;
    #1 $probe4020;
    $display("%h %h %h %b %b %0d %h", arr[0], arr[3], mat[2][-2][5],
             bare[0], vec[2][2], iv[1], narr[0]);
  end
endmodule
