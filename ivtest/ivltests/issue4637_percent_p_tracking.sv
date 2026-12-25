// Issue #4637: %p object-cycle tracking is shared between the display
// formatter and runtime containers, and associative-array keys that are
// objects (class handles or structs) print as <object>, not strings.
typedef class B;
class A;
  int v;
  B b;
endclass
class B;
  int v;
  A q[$];
endclass
class Leaf;
  int v;
endclass
typedef struct { Leaf item; } Wrap;
class Root;
  Leaf first;
  Wrap second;
endclass
typedef struct { int id; } SKey;
class KKey;
  int id;
  function new(int value); id = value; endfunction
endclass
class SharedNode;
  int v;
  SharedNode next;
endclass
class Cycle;
  int x;
  Cycle q[$];
endclass
module issue4637_percent_p_tracking;
  Root r;
  Leaf x;
  A a;
  SharedNode s1, s2, shared;
  SharedNode sq[$];
  SharedNode smap[int];
  Cycle c;
  SKey sk;
  KKey kk;
  int by_struct[SKey];
  int by_class[KKey];
  initial begin
    x = new; x.v = 7;
    r = new; r.first = x; r.second.item = x;
    $display("shared_struct=%p", r);

    c = new; c.x = 1; c.q.push_back(c);
    $display("queue_cycle=%p", c);

    a = new; a.v = 1; a.b = new; a.b.v = 2; a.b.q.push_back(a);
    $display("indirect_cycle=%p", a);

    shared = new; shared.v = 9;
    s1 = new; s1.v = 1; s2 = new; s2.v = 2;
    s1.next = shared; s2.next = shared;
    sq.push_back(shared); sq.push_back(shared);
    smap[1] = shared; smap[2] = shared;
    $display("shared_pair=%p", s1);
    $display("shared_queue=%p", sq);
    $display("shared_map=%p", smap);

    sk.id = 1; kk = new(3);
    by_struct[sk] = 2; by_class[kk] = 3;
    $display("struct_key=%p", by_struct);
    $display("class_key=%p", by_class);
    $display("PASSED");
  end
endmodule
