// IEEE 1800-2017/2023 25.9: reads of members of an unpacked struct property
// and properties of a nested class handle through a virtual interface.
class issue4573_item;
  int x;
  real r;
  string s;
endclass

interface issue4573_iface;
  typedef struct { int a; real r; string s; } rec_t;
  rec_t st;
  issue4573_item c;
endinterface

module issue4573_virtual_interface_nested_property_read;
  virtual issue4573_iface v;
  issue4573_iface u1();
  issue4573_iface u2();

  initial begin
    u1.st = '{1, 1.5, "one"};
    u1.c = new;
    u1.c.x = 11; u1.c.r = 2.5; u1.c.s = "two";
    u2.st = '{3, 3.5, "three"};
    u2.c = new;
    u2.c.x = 22; u2.c.r = 4.5; u2.c.s = "four";
    v = u1;
    $display("st1=%0d,%g,%s c1=%0d,%g,%s",
             v.st.a, v.st.r, v.st.s, v.c.x, v.c.r, v.c.s);
    v = u2;
    $display("st2=%0d,%g,%s c2=%0d,%g,%s",
             v.st.a, v.st.r, v.st.s, v.c.x, v.c.r, v.c.s);
    u2.c = null;
    $display("nullcx=%0d", v.c.x);
  end
endmodule
