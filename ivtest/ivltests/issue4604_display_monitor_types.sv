// IEEE 1800-2017/2023 21.2.1 and 21.2.3: $display formats enum, packed
// struct/union and packed array values, and $monitor watches enum, time,
// packed struct net and packed array variables and virtual-interface
// fixed-array elements.
interface issue4604_iface;
  int a;
endinterface

class issue4604_holder;
  virtual issue4604_iface v;
endclass

module issue4604_display_monitor_types;
  typedef enum logic [1:0] {IDLE, RUN, DONE} st_t;
  typedef struct packed { logic [7:0] x, y; } ps_t;
  typedef union packed { logic [15:0] w; ps_t s; } pu_t;

  st_t st = IDLE;
  time t = 0;
  ps_t [1:0] arr = 16'h0304;
  pu_t u = 16'h0a0b;
  logic [15:0] src = 16'h0102;
  wire ps_t w = src;
  issue4604_iface i1();
  issue4604_iface i2();
  virtual issue4604_iface va[1];
  issue4604_holder h = new;

  initial begin
    $display(st);
    $display(w);
    $displayh(w);
    $display(arr);
    $displayh(arr);
    $display(u);
    $displayh(u);
    va[0] = i1;
    $display("p=%p", va[0]);
    h.v = i1;
    $display("h=%p", h);
    $monitor("m st=%0d t=%0d w=%0d arr=%0d", st, t, w, arr);
    #1 st = RUN;
    #1 t = 5;
    #1 src = 16'h0103;
    #1 arr = 16'h0506;
    #1 st = DONE;
    #1 $monitor("m vif=%p", va[0]);
    #1 va[0] = i1;
    #1 va[0] = i2;
    #1 $finish;
  end
endmodule
