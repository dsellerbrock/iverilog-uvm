/* Typedef names on scalar and single-range variable typespecs
   (IEEE 1800-2017 37.23, IEEE 1800-2023 37.25 detail 1). */

typedef int myint;
typedef myint myint2;
typedef logic [7:0] byte_t;
typedef bit [0:0] onedef;
typedef logic [3:0] nybble_t;
typedef bit [3:0] bit4_t;
typedef logic [7:0] byte2_t;
typedef logic [1:0][3:0] multi_t;

module top;
  myint a;
  myint2 b;
  byte_t bt;
  onedef nd;
  nybble_t ny;
  bit4_t b4;
  byte2_t b2;

  /* Anonymous controls: no typedef, so no name. */
  bit plain_bit;
  logic [0:0] plain_one;
  logic [7:0] plain_vec;

  /* Multi-range declarations keep their existing behavior. */
  multi_t multi;

  initial begin
    a = 1;
    b = 2;
    bt = 8'h5a;
    nd = 1'b1;
    ny = 4'h3;
    b4 = 4'h4;
    b2 = 8'h5b;
    multi = 8'h7c;
    plain_bit = 1'b0;
    plain_one = 1'b0;
    plain_vec = 8'h00;
    $display("RUN %0d %0d %0d", a, b, bt);
  end
endmodule
