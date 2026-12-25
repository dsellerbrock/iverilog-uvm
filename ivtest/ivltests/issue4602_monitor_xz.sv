// IEEE 1800-2017/2023 21.2.3: compare exact four-state bits for $monitor on
// class and virtual-interface properties and their elements, including X/Z.
interface issue4602_iface;
  logic [3:0] y;
  logic [3:0] b[2];
endinterface

module issue4602_monitor_xz;
  class C;
    logic [3:0] x;
    logic [3:0] a[2];
  endclass
  class O; C in; endclass
  class H; virtual issue4602_iface v; endclass
  issue4602_iface i();
  virtual issue4602_iface v;
  C c = new;
  O o = new;
  H h = new;
  initial begin
    v = i;
    o.in = new;
    h.v = i;
    c.x = 4'b000x;
    c.a[0] = 4'b0000;
    o.in.x = 4'b000z;
    v.y = 4'b0z00;
    v.b[0] = 4'b000x;
    $monitor("xz %b %b %b %b %b %b",
             c.x, c.a[0], o.in.x, v.y, h.v.y, v.b[0]);
    #1 c.x = 4'b001x;
    #1 c.x = 4'b001z;
    #1 c.a[0] = 4'b00xz;
    #1 o.in.x = 4'b01xz;
    #1 v.y = 4'b00z1;
    #1 v.y = 4'b1x0z;
    #1 v.b[0] = 4'b001z;
    #1;
  end
endmodule
