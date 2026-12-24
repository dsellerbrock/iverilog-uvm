// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a whole class queue, dynamic-array, or unpacked-struct property changes.
module issue4574_class_aggregate_property_monitor;
  class C;
    typedef struct { int a; int b; } rec_t;
    int q[$];
    int d[];
    rec_t st;
  endclass
  C c;

  initial begin
    c = new;
    c.q = {1, 2};
    c.d = new[2];
    c.d[0] = 5; c.d[1] = 6;
    c.st = '{7, 8};
    $display("disp q=%p d=%p st=%p", c.q, c.d, c.st);
    $monitor("q=%p d=%p st=%p", c.q, c.d, c.st);
    #1 c.q[0] = 9;
    #1 c.q[0] = 9;   // same value, no change
    #1 c.q.push_back(3);
    #1 c.d[1] = 10;
    #1 c.d = new[3];
    c.d[0] = 5; c.d[1] = 10; c.d[2] = 12;
    #1 c.st.a = 11;
    #1 c.st.b = 8;   // same value, no change
    #1;
  end
endmodule
