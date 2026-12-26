// IEEE 1800-2017/2023 21.2.1: %p on a class handle must terminate when
// class properties form a cycle; repeated active objects print "...".
class Node;
  int v;
  Node next;
endclass
class Pair;
  int v;
  Node left;
  Node right;
endclass
class CycleArr;
  int v;
  CycleArr arr[2];
endclass
module issue4606_cyclic_class_percent_p;
  Node a, b, shared;
  Pair p;
  CycleArr c;
  string s;
  initial begin
    a = new; a.v = 1; a.next = a;
    $display("self=%p", a);
    b = new; b.v = 2; b.next = a;
    $display("chain=%p", b);
    a.next = b;
    $display("two=%p", a);
    shared = new; shared.v = 6;
    p = new; p.v = 5; p.left = shared; p.right = shared;
    $display("sibling=%p", p);
    s = $sformatf("%p", a);
    $display("fmt=%s", s);
    c = new; c.v = 4; c.arr[0] = c; c.arr[1] = null;
    $display("array=%p", c);
    s = $sformatf("%p", c);
    $display("array_cycle_bounded=%0d", s.len() > 0 && s.len() < 10000);
    c.arr[1] = c;
    $display("array_two=%p", c);
    s = $sformatf("%p", c);
    $display("array_two_bounded=%0d", s.len() > 0 && s.len() < 10000);
    $display("PASSED");
  end
endmodule
