// IEEE 1800-2017/2023 7.10.1 / 7.4.6 / 7.4.5: reading the last element of an
// empty queue returns the element type's nonexistent-element value -- X for a
// 4-state element, 0 for a 2-state element such as int or bit. (issue #3692)
module issue3692_queue_last_empty;
  class box; int a[$]; logic [31:0] b[$]; bit [31:0] c[$]; endclass
  box o; int x; logic [31:0] y, z;
  initial begin
    o = new;
    x = o.a[$];
    y = o.b[$];
    z = o.c[$];
    $display("int=%h logic=%h bit=%h", x, y, z);
  end
endmodule