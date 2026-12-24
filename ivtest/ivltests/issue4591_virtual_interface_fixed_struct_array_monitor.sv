// IEEE 1800-2017/2023 21.2.3: $monitor re-displays a virtual-interface fixed
// unpacked array of unpacked structs after an in-place member write, an
// element write, and a whole-array write, and ignores a repeated same value.
module issue4591_virtual_interface_fixed_struct_array_monitor;
  interface I;
    typedef struct { int a; int b; } rec_t;
    rec_t arr[2];
  endinterface
  virtual I v;
  I u();

  initial begin
    u.arr = '{'{1, 2}, '{3, 4}};
    v = u;
    $display("disp=%p", v.arr);
    $monitor("mon=%p", v.arr);
    #1 u.arr[1].a = 9;
    #1 v.arr[1].a = 9;   // same value, no change
    #1 u.arr[0].b = 7;
    #1 u.arr[0] = '{5, 6};
    #1 u.arr = '{'{7, 8}, '{9, 10}};
    #1;
  end
endmodule
