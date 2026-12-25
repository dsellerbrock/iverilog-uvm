// IEEE 1800-2017/2023 6.21: a virtual-interface property of an automatic
// virtual-interface handle cannot be a $monitor argument.
interface issue4602_auto_iface;
  logic [3:0] x;
endinterface

module issue4602_automatic_vif;
  issue4602_auto_iface i();
  initial begin
    automatic virtual issue4602_auto_iface v = i;
    $monitor("auto %b", v.x);
    #1 i.x = 4'b001x;
    #1;
  end
endmodule
