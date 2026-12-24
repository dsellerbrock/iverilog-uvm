// IEEE 1800-2017/2023 25.9 and 21.2.3: $monitor of a fixed-array string
// element through a virtual interface re-displays on writes through the
// virtual interface and through the selected interface instance.
interface issue4572_iface;
  string s[2];
endinterface

module issue4572_virtual_interface_string_array_element_monitor;
  virtual issue4572_iface v;
  issue4572_iface u1();
  issue4572_iface u2();

  initial begin
    u1.s[0] = "aa";
    u1.s[1] = "bb";
    u2.s[0] = "cc";
    v = u1;
    $display("disp=%s", v.s[0]);
    $monitor("s0=%s", v.s[0]);
    #1 v.s[0] = "dd";
    #1 u1.s[0] = "dd";   // same value, no change
    #1 u1.s[1] = "ee";   // other element, no change
    #1 v = u2;
    #1 u2.s[0] = "ff";
    #1 v.s[0] = "gg";
    #1 v = u1;
  end
endmodule
