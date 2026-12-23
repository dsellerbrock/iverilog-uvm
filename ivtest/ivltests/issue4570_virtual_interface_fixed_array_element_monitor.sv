// IEEE 1800-2017/2023 25.9 and 21.2.3: $monitor of a fixed-array element
// through a virtual interface re-displays on writes through the virtual
// interface and through the selected interface instance.
interface issue4570_iface;
  int a[2];
endinterface

module issue4570_virtual_interface_fixed_array_element_monitor;
  virtual issue4570_iface v;
  issue4570_iface u1();
  issue4570_iface u2();

  initial begin
    u1.a[0] = 1;
    u1.a[1] = 2;
    u2.a[0] = 3;
    v = u1;
    $monitor("a0=%0d", v.a[0]);
    #1 v.a[0] = 4;
    #1 u1.a[0] = 4;   // same value, no change
    #1 u1.a[1] = 5;   // other element, no change
    #1 v = u2;
    #1 u2.a[0] = 6;
    #1 v.a[0] = 7;
    #1 v = u1;
  end
endmodule
