// IEEE 1800-2017/2023 25.9 and 21.2.3: read a virtual-interface string
// property and re-display $monitor when it changes through either the
// virtual interface or the selected interface instance.
interface issue4568_iface;
  string s;
endinterface

module issue4568_virtual_interface_string_property_monitor;
  virtual issue4568_iface v;
  issue4568_iface u1();
  issue4568_iface u2();

  initial begin
    u1.s = "aa";
    u2.s = "bb";
    v = u1;
    $display("disp=%s", v.s);
    $monitor("s=%s", v.s);
    #1 v.s = "cc";
    #1 u1.s = "dd";
    #1 u1.s = "dd";   // same value, no change
    #1 v = u2;
    #1 u2.s = "ee";
    #1 v.s = "ff";
    #1 v = u1;
  end
endmodule
