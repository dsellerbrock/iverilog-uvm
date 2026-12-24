// IEEE 1800-2017/2023 21.2.1.6: %p on a fixed unpacked array of unpacked
// structs through a virtual interface keeps every element and member on the
// initial value and after element and whole-array updates.
interface issue4588_if;
  typedef struct { int a; int b; } rec_t;
  rec_t arr[2];
endinterface

module issue4588_virtual_interface_fixed_struct_array_value;
  virtual issue4588_if v;
  issue4588_if u();

  initial begin
    u.arr = '{'{1, 2}, '{3, 4}};
    v = u;
    $display("d0=%p", v.arr);
    #1 u.arr[1].a = 9;
    $display("d1=%p", v.arr);
    #1 u.arr = '{'{5, 6}, '{7, 8}};
    $display("d2=%p", v.arr);
  end
endmodule
