// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a virtual-interface property argument changes through either the
// virtual interface or the selected interface instance.
interface issue4566_iface;
  int a;
endinterface

module issue4566_virtual_interface_property_monitor;
  virtual issue4566_iface v;
  issue4566_iface u1();
  issue4566_iface u2();

  initial begin
    u1.a = 1;
    u2.a = 2;
    v = u1;
    $monitor("va=%0d", v.a);
    #1 v.a = 5;
    #1 u1.a = 6;
    #1 u1.a = 6;   // same value, no change
    #1 v = u2;
    #1 u2.a = 7;
    #1 v.a = 8;
    #1 v = u1;
  end
endmodule
