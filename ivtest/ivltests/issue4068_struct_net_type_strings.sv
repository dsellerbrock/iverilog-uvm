module top;
  typedef struct packed { logic [1:0] a; bit b; } ps_t;
  typedef union packed { logic [1:0] a; bit [1:0] b; } pu_t;

  ps_t p;
  pu_t u;
  wire ps_t pn = '0;
  wire struct packed { logic a; logic b; } pn2 = '0;
  wire pu_t pun = '0;

  initial begin
    p = '0;
    u = '0;
    #1 $probe4068;
  end
endmodule
