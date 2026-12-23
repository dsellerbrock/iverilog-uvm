// IEEE 1800-2017/2023 25.9 and 21.2.3: read a virtual-interface real
// property and re-display $monitor when it changes through either the
// virtual interface or the selected interface instance.
interface issue4567_iface;
  real r;
endinterface

module issue4567_virtual_interface_real_property_monitor;
  virtual issue4567_iface v;
  issue4567_iface u1();
  issue4567_iface u2();

  initial begin
    u1.r = 1.5;
    u2.r = 2.5;
    v = u1;
    $display("disp=%0.1f", v.r);
    $monitor("r=%0.1f", v.r);
    #1 v.r = 3.5;
    #1 u1.r = 4.5;
    #1 u1.r = 4.5;   // same value, no change
    #1 v = u2;
    #1 u2.r = 5.5;
    #1 v.r = 6.5;
    #1 v = u1;
  end
endmodule
