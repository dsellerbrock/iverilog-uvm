// Issue #4579: complete clocking-event condition graphs and decompile text.
interface issue4579_child;
  logic clk = 0;
  event ev;
endinterface

class issue4579_event_holder;
  event ev;
endclass

module issue4579_clocking_event;
  logic clk = 0, en = 1, d = 0, g = 0;
  logic clk_a [2];
  issue4579_child u();
  issue4579_event_holder p = new;

  clocking cb_or @(negedge clk or edge g or d iff en);
    input d;
  endclocking
  clocking cb_child_sig @(u.clk);
    input d;
  endclocking
  clocking cb_child_ev @(u.ev);
    input d;
  endclocking
  clocking cb_arr @(clk_a[0]);
    input d;
  endclocking
  clocking cb_mixed_skip @(posedge clk or p.ev);
    input d;
  endclocking
  clocking cb_ref @(cb_or);
    input d;
  endclocking
  clocking cb_handle @(p);
    input d;
  endclocking

  initial begin
    #0;
    $prop4579_check;
    $finish;
  end
endmodule
