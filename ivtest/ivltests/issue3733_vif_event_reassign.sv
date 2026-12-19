`timescale 1ns/1ps
interface bus_if(input wire clk);
  logic [7:0] d;
endinterface
class holder;
  virtual bus_if vif;
endclass

// IEEE 1800-2023 9.4.2: changing a virtual-interface variable or class
// property used in an event expression must re-evaluate the expression.
// Issue #3733.
module issue3733_vif_event_reassign;
  reg c1 = 0, c2 = 0;
  bus_if u1(c1), u2(c2);
  virtual bus_if v;
  holder h, h2;
  time t_vp, t_hp, t_vn, t_root, t_nested;

  initial begin
    v = u1; h = new; h.vif = u1;
    h2 = new; h2.vif = u2;
    fork
      begin @(posedge v.clk); t_vp = $time; end
      begin @(posedge h.vif.clk); t_hp = $time; end
      begin @(negedge h.vif.clk); t_vn = $time; end
    join_none
    #1 v = u2; h.vif = u2;
    #1 c2 = 1;
    #1 c2 = 0;
    #1 c1 = 1;
    #1;

    // Reassign the holder variable so h.vif now resolves through h2.
    c1 = 0; c2 = 0;
    h.vif = u1; h2.vif = u2;
    #1;
    fork
      begin @(posedge h.vif.clk); t_root = $time; end
      begin @(posedge h2.vif.clk); t_nested = $time; end
    join_none
    #1 h = h2;
    #1 c2 = 1;
    #1 c1 = 1;
    #1;

    if (t_vp == 2 && t_hp == 2 && t_vn == 3
        && t_root == 8 && t_nested == 8)
      $display("PASSED");
    else
      $display("FAILED vif event reassignment vp=%0t hp=%0t vn=%0t root=%0t nested=%0t",
               t_vp, t_hp, t_vn, t_root, t_nested);
    $finish;
  end
endmodule
