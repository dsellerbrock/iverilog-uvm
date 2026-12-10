/* #4429: VPI must resolve one index per unpacked dimension of a fixed
   array, with numeric-low origins and rightmost-fastest strides. */
module child(output triand [3:2] o [2:3]);
  assign o[2] = 2'b10;
  assign o[3] = 2'b01;
endmodule

module mid(output interconnect [3:2] io [2:3]);
  child c(.o(io));
endmodule

module top;
  logic [7:0] matrix [2:3][1:2];
  logic [1:0][7:0] pm [2:3][1:2];
  logic signed [3:0] cube [2:1][0:2][1:2];
  wire [7:0] nmat [2:3][1:2];
  logic [3:0] one [0:2];
  wire [3:2] iw [2:3];
  mid m(.io(iw));

  assign nmat[2][1] = 8'hb1;
  assign nmat[2][2] = 8'hb2;
  assign nmat[3][1] = 8'hb3;
  assign nmat[3][2] = 8'hb4;
  assign one[2] = 4'h6;

  initial begin
    matrix[2][1] = 8'h11;
    matrix[2][2] = 8'h22;
    matrix[3][1] = 8'h33;
    matrix[3][2] = 8'h44;
    pm[2][1] = {8'h01, 8'h02};
    pm[2][2] = {8'h03, 8'h04};
    pm[3][1] = {8'h05, 8'h06};
    pm[3][2] = {8'h07, 8'h88};
    cube[2][0][1] = 4'sh1;
    cube[2][0][2] = 4'sh2;
    cube[2][1][1] = 4'sh3;
    cube[2][1][2] = 4'sh4;
    cube[2][2][1] = 4'sh5;
    cube[2][2][2] = 4'sh6;
    cube[1][0][1] = 4'sh7;
    cube[1][0][2] = 4'sh8;
    cube[1][1][1] = 4'sh9;
    cube[1][1][2] = 4'sha;
    cube[1][2][1] = 4'shb;
    cube[1][2][2] = 4'shc;
  end

  initial #1 $probe4429;
endmodule
