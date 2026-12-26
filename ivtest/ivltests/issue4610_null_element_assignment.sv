// Issue #4610: assigning null to one element of a queue or associative array
// of handles changes only that element; the container keeps its entries.
interface issue4610_iface;
  int x;
endinterface

class issue4610_item;
  int y;
endclass

module issue4610_null_element_assignment;
  issue4610_iface u();
  issue4610_iface w();
  virtual issue4610_iface vq[$];
  issue4610_item c1, c2;
  issue4610_item aa[string];
  issue4610_item cq[$];
  issue4610_item whole[$];

  initial begin
    u.x = 11;
    w.x = 22;
    vq.push_back(u);
    vq.push_back(w);
    vq[0] = null;
    $display("VQ %0d %0d %0d", vq.size(), vq[0] == null, vq[1].x);

    c1 = new;
    c1.y = 31;
    c2 = new;
    c2.y = 32;
    aa["a"] = c1;
    aa["b"] = c2;
    aa["a"] = null;
    $display("AA %0d %0d %0d", aa.num(), aa["a"] == null, aa["b"].y);

    cq.push_back(c1);
    cq.push_back(c2);
    cq[0] = null;
    $display("CQ %0d %0d %0d", cq.size(), cq[0] == null, cq[1].y);

    whole.push_back(c1);
    whole = null;
    $display("WH %0d", whole.size());
    $display("PASSED");
  end
endmodule
