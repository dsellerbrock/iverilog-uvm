// Issue #4638: waiting on dynamic-array/queue virtual-interface elements,
// %p defaults/signedness/enums for interface containers, exact-bit monitor
// comparisons, and unpacked-struct dynamic-array monitor stability.
typedef enum { A = 1, B = 2 } e_t;
typedef struct packed { logic [3:0] a; logic [3:0] b; } ps_t;
typedef struct { string s; int i; } us_t;

interface issue4638_iface;
  int d[];
  int q[$];
  logic [7:0] ld[];
  logic [7:0] lq[$];
  e_t ed[];
  e_t eq[$];
  ps_t pd[];
  ps_t pq[$];
  logic [3:0] wd[];
  logic [3:0] wq[$];
endinterface

class issue4638_class;
  logic [3:0] d[];
endclass

module issue4638_vif_wait_element_monitor;
  issue4638_iface u();
  virtual issue4638_iface v;
  virtual issue4638_iface va[2];
  virtual issue4638_iface vd[];
  virtual issue4638_iface vq[$];
  issue4638_class c = new;
  us_t sd[];

  initial begin
    v = u;
    va[0] = u;
    vd = new[2]; vd[0] = u;
    vq.push_back(u); vq.push_back(null);
    $display("VA %p", va);
    $display("VD %p", vd);
    $display("VQ %p", vq);
    $display("DEF %p %p %p %p", v.d[0], v.q[0], v.ld[0], v.ed[0]);
    $display("XIDX %p %p", v.d[4'bxxxx], v.ld[4'bxxxx]);

    u.d = '{-5}; u.q = '{-5};
    u.ld = '{8'h0f}; u.lq = '{8'h0f};
    u.ed = '{A}; u.eq = '{A};
    u.pd = '{8'h12}; u.pq = '{8'h12};
    $display("DSET %p %p %p %p", v.d[0], v.ld[0], v.ed[0], v.pd[0]);
    $display("QSET %p %p %p %p", v.q[0], v.lq[0], v.eq[0], v.pq[0]);
    $display("OOB %p %p", v.d[2], v.ld[2]);

    // Dynamic-array and queue element waits: anyedge, posedge, negedge.
    u.wd = new[1]; u.wd[0] = 4'b0000;
    u.wq = '{4'b0000};
    fork begin @(v.wd[0]); $display("ANY_D %0t", $time); end join_none
    #1 u.wd[0] = 4'b0000;
    #1 u.wd[0] = 4'b0001;
    fork begin @(posedge v.wd[0]); $display("POS_D %0t", $time); end join_none
    #1 u.wd[0] = 4'b0001;
    #1 u.wd[0] = 4'b0010;
    #1 u.wd[0] = 4'b0000;
    fork begin @(negedge v.wd[0]); $display("NEG_D %0t", $time); end join_none
    #1 u.wd[0] = 4'b0000;
    #1 u.wd[0] = 4'b0001;
    #1 u.wd[0] = 4'b0000;
    fork begin @(v.wq[0]); $display("ANY_Q %0t", $time); end join_none
    #1 u.wq[0] = 4'b0000;
    #1 u.wq[0] = 4'b0010;
    fork begin @(posedge v.wq[0]); $display("POS_Q %0t", $time); end join_none
    #1 u.wq[0] = 4'b0010;
    #1 u.wq[0] = 4'b0011;
    #1 u.wq[0] = 4'b0000;
    fork begin @(negedge v.wq[0]); $display("NEG_Q %0t", $time); end join_none
    #1 u.wq[0] = 4'b0000;
    #1 u.wq[0] = 4'b0001;
    #1 u.wq[0] = 4'b0000;

    #1
    // Exact four-state bits for indexed virtual-interface and class elements.
    u.wd = new[2]; u.wd[0] = 4'b000x; u.wd[1] = 4'b0000;
    c.d = new[2]; c.d[0] = 4'b000x; c.d[1] = 4'b0000;
    $display("MBASE");
    $monitor("MON %0t %b %b %b", $time, v.wd[0], v.wd[1], c.d[0]);
    #1 u.wd[0] = 4'b001x;
    #1 u.wd[1] = 4'b0000;
    #1 u.wd[0] = 4'b001x;
    #1 c.d[0] = 4'b001x;
    #1 c.d[0] = 4'b001x;
    #1 u.wd[0] = 4'b000z;
    #1 u.wd[0] = 4'b000z;

    // Suspected monitor reprint: replacing an unpacked-struct element value
    // by an equal default value must not reprint.
    sd = new[2];
    $monitor("MS %0t %p", $time, sd[0]);
    #1 sd[0] = '{s:"", i:0};
    #1 sd[0] = '{s:"x", i:1};
    #1 sd[0] = '{s:"x", i:1};
    #1 sd[1] = '{s:"y", i:2};
    #1 sd[0] = '{s:"", i:0};
    #1 sd[0] = '{s:"", i:0};
    #1 $display("PASSED");
  end
endmodule
