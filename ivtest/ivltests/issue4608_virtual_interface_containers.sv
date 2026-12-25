// Issue #4608: dynamic arrays, queues and associative arrays reached through a
// virtual interface must operate on the live container for procedural
// operations, element reads/writes, whole-container copies and system tasks.
typedef struct packed { logic [3:0] a; logic [3:0] b; } p_t;
class item;
  int val;
  function new(int v = 0); val = v; endfunction
endclass
interface issue4608_iface;
  int d[];
  int q[$];
  int aa[string];
  real rd[];
  real rq[$];
  real raa[string];
  string sd[];
  string sq[$];
  string saa[string];
  item od[];
  item oq[$];
  item oaa[string];
  p_t pd[];
  p_t pq[$];
  p_t paa[string];
endinterface
class holder;
  virtual issue4608_iface v;
  function new(virtual issue4608_iface vv); v = vv; endfunction
endclass
module issue4608_virtual_interface_containers;
  issue4608_iface u();
  issue4608_iface w();
  virtual issue4608_iface v;
  holder c;
  int i, sum, popped;
  int qc[$];
  int dc[];
  int ac[string];
  real rsum;
  item tmp;
  initial begin
    u.d = '{5, 6};
    v = u;
    $display("A %0d %0d", v.d[1], v.d.size());
    v.d = new[3];
    $display("B %0d", u.d.size());
    v.q.push_back(9); v.q.push_back(8);
    $display("C %0d %p", u.q.size(), v.q);
    v.aa["k"] = 1;
    $display("D %0d %0d", u.aa.num(), v.aa["k"]);
    v.aa["z"] = 3; v.aa.delete("k");
    $display("E %0d %0d %0d", u.aa.num(), v.aa.exists("z"), v.aa["z"]);
    v.q.push_front(7); v.q.insert(1, 6);
    popped = v.q.pop_front();
    $display("F0 %0d", popped);
    popped = v.q.pop_back();
    $display("F1 %0d %0d %p", popped, u.q.size(), v.q);
    sum = 0;
    foreach (v.q[i]) sum += v.q[i];
    $display("G %0d", sum);
    v.q.delete();
    $display("H %0d", u.q.size());

    v.rd = new[2]; v.rd[0] = 1.5; v.rd[1] = 2.25;
    $display("R1 %0d %g %g", u.rd.size(), v.rd[0], v.rd[1]);
    v.rq.push_back(3.5); v.rq.push_back(4.75);
    $display("R2 %0d %g %g", u.rq.size(), v.rq[0], v.rq[1]);
    v.raa["a"] = 5.5;
    $display("R3 %0d %g", u.raa.num(), v.raa["a"]);
    rsum = 0.0;
    foreach (v.rq[i]) rsum += v.rq[i];
    $display("R4 %g", rsum);

    v.sd = new[2]; v.sd[0] = "aa"; v.sd[1] = "bb";
    $display("S1 %0d %s %s", u.sd.size(), v.sd[0], v.sd[1]);
    v.sq.push_back("cc"); v.sq.push_back("dd");
    $display("S2 %0d %s %s", u.sq.size(), v.sq[0], v.sq[1]);
    v.saa["k"] = "ee";
    $display("S3 %0d %s", u.saa.num(), v.saa["k"]);

    v.od = new[2]; v.od[0] = new(10); v.od[1] = new(20);
    $display("O1 %0d %0d %0d", u.od.size(), v.od[0].val, v.od[1].val);
    tmp = new(30); v.oq.push_back(tmp);
    tmp = new(40); v.oq.push_back(tmp);
    $display("O2 %0d %0d %0d", u.oq.size(), v.oq[0].val, v.oq[1].val);
    v.oaa["k"] = new(50);
    $display("O3 %0d %0d", u.oaa.num(), v.oaa["k"].val);

    v.pd = new[2];
    v.pd[0] = '{a:4'h1,b:4'h2}; v.pd[1] = '{a:4'h3,b:4'h4};
    $display("P1 %0d %h %h", u.pd.size(), v.pd[0].a, v.pd[1].b);
    v.pq.push_back('{a:4'h5,b:4'h6});
    v.pq.push_back('{a:4'h7,b:4'h8});
    $display("P2 %0d %h %h", u.pq.size(), v.pq[0].a, v.pq[1].b);
    v.paa["k"] = '{a:4'h9,b:4'ha};
    $display("P3 %0d %h %h", u.paa.num(), v.paa["k"].a, v.paa["k"].b);

    // Whole-container copies through the virtual interface, in both
    // directions and with the source mutated after the copy.
    dc = new[2]; dc[0] = 11; dc[1] = 12;
    v.d = dc;
    $display("CD1 %0d %0d", u.d.size(), u.d[1]);
    dc = v.d; dc[1] = 99;
    $display("CD2 %0d %0d", v.d[1], u.d[1]);
    qc = '{21, 22};
    v.q = qc; qc[0] = 88;
    $display("CQ1 %0d %0d %0d", u.q.size(), u.q[0], v.q[1]);
    qc = v.q;
    $display("CQ2 %0d %0d", qc[0], qc[1]);
    ac["m"] = 31;
    v.aa = ac; ac["m"] = 77;
    $display("CA1 %0d %0d %0d", u.aa.num(), u.aa["m"], v.aa["m"]);
    ac = v.aa;
    $display("CA2 %0d %0d", ac.num(), ac["m"]);
    v.aa.delete(); v.aa["dk"] = 6;
    w.aa.delete(); w.aa = v.aa;
    $display("CX1 %0d %0d", w.aa.num(), w.aa["dk"]);
    w.aa.delete(); w.aa["ik"] = 7;
    v.aa = w.aa;
    $display("CX2 %0d %0d", u.aa.num(), u.aa["ik"]);

    u.q.delete();
    c = new(u);
    c.v.q.push_back(1); c.v.q.push_back(2);
    c.v.q.insert(1, 3);
    popped = c.v.q.pop_back();
    c.v.d[0] = 42;
    c.v.aa.delete(); c.v.aa["ck"] = 5;
    $display("C1 %0d %0d %0d %0d %0d",
             u.q.size(), c.v.q[0], u.d[0], u.aa["ck"], popped);
    $display("PASSED");
  end
endmodule
