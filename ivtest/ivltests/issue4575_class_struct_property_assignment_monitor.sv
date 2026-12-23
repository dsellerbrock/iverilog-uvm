// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when a whole unpacked-struct class property is assigned a new value.
module issue4575_class_struct_property_assignment_monitor;
  class C;
    typedef struct { int a; int b; } rec_t;
    rec_t st;
    int q[$];
  endclass
  C c;

  initial begin
    c = new;
    c.st = '{1, 2};
    c.q = '{1, 2};
    $display("disp st=%p q=%p", c.st, c.q);
    $monitor("st=%p q=%p", c.st, c.q);
    #1 c.st = '{3, 4};
    #1 c.st = '{3, 4};   // same value, no change
    #1 c.q = '{3, 4};
    #1 c.st.a = 5;
    #1 c.q[0] = 5;
    #1;
  end
endmodule
