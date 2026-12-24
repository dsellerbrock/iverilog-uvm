interface I;
  typedef struct { int a; int b; } rec_t;
  rec_t arr[2];
endinterface

module issue4592_interface_instance_unpacked_struct_copy;
  I u();
  I w();
  I v();

  initial begin
    u.arr = '{'{1, 2}, '{3, 4}};
    w.arr = u.arr;
    $display("whole=%p", w.arr);
    w.arr[1] = u.arr[0];
    $display("elem=%p", w.arr);
    v.arr = w.arr;
    v.arr[0] = u.arr[1];
    $display("copy=%p", v.arr);
  end
endmodule
