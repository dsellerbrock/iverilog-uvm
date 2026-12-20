// Issue #3576: nested and anonymous unpacked struct members keep their
// aggregate VPI type and expose their own members (IEEE 1800-2023 37.26).
module issue3576_nested_struct_members;
  typedef struct packed { logic [1:0] a; bit b; } ps_t;
  typedef struct { ps_t in; logic [3:0] c; } unest_t;
  typedef struct { struct { int x; int y; } inner; int z; } anon_t;
  unest_t un;
  anon_t an;
  initial begin
    un.in = 3'b101;
    un.c = 4'h9;
    an.inner.x = 7;
    an.inner.y = -3;
    an.z = 4;
    $probe3576;
    $finish;
  end
endmodule
