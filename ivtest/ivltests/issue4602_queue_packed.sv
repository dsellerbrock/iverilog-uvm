// IEEE 1800-2017/2023 21.2.1.6: $monitor on a queue element of packed
// structs renders the element and re-displays it on change. Applies to a
// nested class property queue and to a local queue.
module issue4602_queue_packed;
  typedef struct packed { int x; int y; } ps_t;
  class C; ps_t q[$]; endclass
  class O; C in; endclass
  O o = new;
  initial begin
    ps_t q[$];
    q = '{'{1, 2}};
    o.in = new;
    o.in.q = '{'{1, 2}};
    $monitor("qp %p %p", o.in.q[0], q[0]);
    #1 o.in.q[0] = '{3, 4};
    #1 q[0] = '{5, 6};
    #1;
  end
endmodule
