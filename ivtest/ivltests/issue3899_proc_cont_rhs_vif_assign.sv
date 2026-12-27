// IEEE 1800-2017/2023 4.9.2 and 10.6: an active procedural assign observes
// virtual-interface members, receiver rebinding, and isolation from the old
// receiver until deassign.
interface issue3899_vif_assign_bus;
  logic [7:0] p;
endinterface

module issue3899_proc_cont_rhs_vif_assign;
  issue3899_vif_assign_bus i1();
  issue3899_vif_assign_bus i2();
  virtual issue3899_vif_assign_bus vif;
  logic [3:0] x, y;

  initial begin
    i1.p = 8'h10;
    i2.p = 8'h23;
    vif = i1;
    assign {x, y} = vif.p;
    #1 $display("vif init x=%0h y=%0h", x, y);

    i1.p = 8'h01;
    #1 $display("vif write x=%0h y=%0h", x, y);

    vif = i2;
    #1 $display("vif rebind x=%0h y=%0h", x, y);

    i2.p = 8'h45;
    #1 $display("vif newwrite x=%0h y=%0h", x, y);

    i1.p = 8'h67;
    #1 $display("vif oldwrite x=%0h y=%0h", x, y);

    deassign {x, y};
    i2.p = 8'h78;
    #1 $display("vif deassigned x=%0h y=%0h", x, y);

    $display("PASSED");
  end
endmodule
