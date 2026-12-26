// IEEE 1800-2017/2023 25.5, 25.9, 21.2.3: an input-only modport blocks
// nested writes made by VPI system tasks, nested struct members trigger
// $monitor, and dynamic-array/queue members read their real elements.
interface issue4601_iface;
  typedef struct { int a; real r; string s; } rec_t;
  typedef struct { rec_t inner; } outer_t;
  rec_t st;
  outer_t os;
  int d[];
  int q[$];
  real rd[];
  real rq[$];
  string sd[];
  string sq[$];
  int p;
  modport ro(input st, input os, input d, input q, input rd, input rq,
             input sd, input sq, input p);
  modport rw(inout st, input os, input p);
endinterface

module issue4601_virtual_interface_nested_modport;
  virtual issue4601_iface.ro v;
  virtual issue4601_iface.rw vw;
  virtual issue4601_iface vp;
  issue4601_iface u();
  int status;

  initial begin
    u.st = '{1, 2.0, "one"};
    u.os.inner = '{3, 3.0, "inner"};
    u.d = new[2];
    u.d[0] = 5; u.d[1] = 6;
    u.q = '{7, 8};
    u.rd = new[1];
    u.rd[0] = 1.5;
    u.rq = '{2.5};
    u.sd = new[1];
    u.sd[0] = "dd";
    u.sq = '{"qq"};
    u.p = 4;
    v = u; vw = u; vp = u;

    $display("read=%0d,%g,%s inner=%0d dyn=%0d,%0d,%g,%g,%s,%s",
             v.st.a, v.st.r, v.st.s, v.os.inner.a,
             v.d[0], v.q[0], v.rd[0], v.rq[0], v.sd[0], v.sq[0]);
    $monitor("mon=%0d,%0d", v.st.a, v.os.inner.a);
    #1 u.st.a = 9;
    #1 u.os.inner.a = 10;
    #1 u.st.a = 9;   // same value, no reprint

    status += $sscanf("19", "%d", v.st.a);
    status += $sscanf("2.5", "%f", v.st.r);
    status += $sscanf("changed", "%s", v.st.s);
    status += $value$plusargs("VA=%d", v.st.a);
    status += $value$plusargs("VR=%f", v.st.r);
    status += $value$plusargs("VS=%s", v.st.s);
    status += $sscanf("12", "%d", v.os.inner.a);
    status += $value$plusargs("VI=%d", v.os.inner.a);
    status += $sscanf("14", "%d", vw.st.a);
    status += $sscanf("15", "%d", vp.st.a);
    $display("status=%0d", status);

    $display("final=%0d,%g,%s inner=%0d p=%0d",
             u.st.a, u.st.r, u.st.s, u.os.inner.a, u.p);
    #1;
  end
endmodule
