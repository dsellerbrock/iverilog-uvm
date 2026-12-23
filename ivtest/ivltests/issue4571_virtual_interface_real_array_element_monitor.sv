// IEEE 1800-2017/2023 25.9 and 21.2.3: read and $monitor a fixed-array real
// property element through a virtual interface, on writes through the
// virtual interface and through the selected interface instance.
interface issue4571_iface;
  real r[2];
endinterface

module issue4571_virtual_interface_real_array_element_monitor;
  virtual issue4571_iface v;
  issue4571_iface u1();
  issue4571_iface u2();

  initial begin
    u1.r[0] = 1.5;
    u1.r[1] = 2.5;
    u2.r[0] = 3.5;
    v = u1;
    $display("disp=%0.1f", v.r[0]);
    $monitor("r0=%0.1f", v.r[0]);
    #1 v.r[0] = 4.5;
    #1 u1.r[0] = 4.5;   // same value, no change
    #1 u1.r[1] = 5.5;   // other element, no change
    #1 v = u2;
    #1 u2.r[0] = 6.5;
    #1 v.r[0] = 7.5;
    #1 v = u1;
  end
endmodule
