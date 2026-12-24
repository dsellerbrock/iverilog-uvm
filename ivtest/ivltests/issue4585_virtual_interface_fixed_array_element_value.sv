// %p on a fixed-array element read through a virtual interface must format
// the selected element, including descending and multidimensional arrays.
interface I;
  int a[2];
  int d[1:0];
  int m[0:1][0:1];
endinterface

module issue4585_virtual_interface_fixed_array_element_value;
  virtual I v;
  I u();

  initial begin
    u.a[0] = 5; u.a[1] = 6;
    u.d[1] = 11; u.d[0] = 22;
    u.m[0][0] = 1; u.m[0][1] = 2;
    u.m[1][0] = 3; u.m[1][1] = 4;
    v = u;
    $display("disp a0=%p a1=%p", v.a[0], v.a[1]);
    $display("disp d1=%p d0=%p m10=%p m01=%p",
             v.d[1], v.d[0], v.m[1][0], v.m[0][1]);
    $monitor("mon a0=%p a1=%p d1=%p m10=%p",
             v.a[0], v.a[1], v.d[1], v.m[1][0]);
    #1 u.a[0] = 8;
    #1 u.a[1] = 9;
    #1 u.d[1] = 33;
    #1 u.m[1][0] = 7;
    #1;
  end
endmodule
