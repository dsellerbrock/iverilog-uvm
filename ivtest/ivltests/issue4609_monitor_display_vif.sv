// Issue #4609: $monitor of a real member through a class-held virtual
// interface, of dynamic-array/queue/associative-array elements, and of a
// queue-of-virtual-interface element; $display rejects unpacked struct and
// union arguments; %p of a whole virtual-interface array shows set elements.
interface issue4609_iface;
  int x;
  real r;
  int d[];
  int q[$];
  real rd[];
  string sq[$];
endinterface

class issue4609_holder;
  virtual issue4609_iface v;
endclass

module issue4609_monitor_display_vif;
  typedef struct { int a, b; } us_t;
  typedef union { int a; int b; } uu_t;
  issue4609_iface u();
  issue4609_iface w();
  issue4609_holder c = new;
  virtual issue4609_iface v;
  virtual issue4609_iface va[2];
  virtual issue4609_iface vd[];
  virtual issue4609_iface vq[$];
  us_t us = '{1, 2};
  uu_t uu = '{a: 3};

  initial begin
    u.x = 11; w.x = 22; u.r = 1.0; w.r = 2.0;
    u.d = '{1}; u.q = '{3}; u.rd = '{1.5}; u.sq = '{"aa"};
    v = u; c.v = u;
    va[0] = u; va[1] = w;
    $display("PA %p", va);
    vd = new[2]; vd[0] = u; vd[1] = w;
    $display("PD %p", vd);
    vq.push_back(u); vq.push_back(w);
    $display("PQ %p", vq);
    $display(us);
    $display(uu);
    $display("US %0d %0d", us.a, us.b);
    $monitor("MR %g", c.v.r);
    #1 u.r = 2.5;
    #1 $monitor("MD %0d %0d", v.d[0], v.q[0]);
    #1 u.d[0] = 4;
    #1 u.q[0] = 5;
    #1 $monitor("MX %g %s", v.rd[0], v.sq[0]);
    #1 u.rd[0] = 2.5;
    #1 u.sq[0] = "bb";
    #1 $monitor("MQ %p", vq[0]);
    #1 vq[0] = w;
    #1 vq[0] = u;
    #1 $finish;
  end
endmodule
