// IEEE 1800-2017/2023 6.6.7, 6.7.3, 37.16, 37.26: an unpacked struct
// user-defined nettype is an object-backed VPI net, while a same-type
// plain variable remains a VPI variable with a readable value.
module top;
  typedef struct { real field1; bit field2; } T;

  function automatic T Tsum (input T driver[]);
    Tsum.field1 = 0.0;
    Tsum.field2 = 1'b0;
    foreach (driver[i]) Tsum.field1 += driver[i].field1;
  endfunction

  nettype T wTsum with Tsum;
  typedef struct { int a = 5; logic [1:0] b; } st_t;
  nettype st_t ns;

  T d1, d2;
  wTsum w;
  ns u;
  ns n;
  st_t v;

  assign w = d1;
  assign w = d2;
  assign n = v;

  initial begin
    d1.field1 = 1.5;
    d2.field1 = 2.0;
    v = '{3, 2'b01};
    #1;
    $probe4070;
    d2.field1 = 4.0;
    v = '{7, 2'b10};
    #1;
    $probe4070;
    $finish(0);
  end
endmodule
