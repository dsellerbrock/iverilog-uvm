// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a packed struct or packed union member changes the value.
module issue4559_packed_monitor;
  typedef struct packed { int x; int y; } ps_t;
  typedef union packed { logic [7:0] b; logic [7:0] n; } pu_t;
  ps_t ps = '{1, 2};
  pu_t pu = 8'h01;

  initial begin
    $monitor("m ps=%p pu=%p", ps, pu);
    #1 ps.x = 3;
    #1 ps.x = 3;      // no value change
    #1 ps.y = 7;
    #2 pu.n = 8'h02;
    #1 pu.b = 8'hff;
  end
endmodule
