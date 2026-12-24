// IEEE 1800-2017/2023 21.2: display tasks accept a virtual-interface variable
// argument, and $monitor re-displays only when the interface instance changes.
interface issue4565_iface;
  int a;
endinterface

module issue4565_virtual_interface_display_monitor;
  virtual issue4565_iface v;
  issue4565_iface u1();
  issue4565_iface u2();

  initial begin
    u1.a = 1;
    u2.a = 2;
    v = u1;
    $display("disp=%p", v);
    $monitor("mon=%p", v);
    #1 v = u1;   // same instance, no change
    #1 v = u2;
    #1 v = u1;
  end
endmodule
