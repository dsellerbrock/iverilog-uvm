// IEEE 1800-2017/2023 37.16, 37.26: built-in unpacked struct wires expose
// their declared aggregate root and ordered live member net handles.
module top;
  typedef struct packed {
    logic [1:0] hi;
    logic [1:0] lo;
  } pair_t;
  typedef struct {
    logic [3:0] a;
    logic [3:0] b;
    logic [3:0] z;
    pair_t p;
    logic [1:0] arr [0:1];
    struct {
      logic [3:0] x;
      logic [3:0] y;
    } inner;
  } st_t;

  wire st_t driven;
  wire st_t unused;
  logic [3:0] a_drv, b_drv, p_drv, x_drv, y_drv;
  logic [1:0] arr0_drv, arr1_drv;

  assign driven.a = a_drv;
  assign driven.b = b_drv;
  assign driven.p = p_drv;
  assign driven.arr[0] = arr0_drv;
  assign driven.arr[1] = arr1_drv;
  assign driven.inner.x = x_drv;
  assign driven.inner.y = y_drv;

  initial begin
    a_drv = 4'h1; b_drv = 4'h2; p_drv = 4'hb;
    arr0_drv = 2'b10; arr1_drv = 2'b01;
    x_drv = 4'h3; y_drv = 4'h4;
    #1;
    $probe_issue4069;
    a_drv = 4'ha; b_drv = 4'h5; p_drv = 4'h6;
    arr1_drv = 2'b11; y_drv = 4'h9;
    #1;
    $probe_issue4069;
    $finish(0);
  end
endmodule
