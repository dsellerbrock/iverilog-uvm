// IEEE 1800-2017/2023 21.2.1.6: %p on a fixed unpacked array of unpacked
// structs held in a class property keeps every element and member on the
// initial values and after element/member updates.
class issue4589_class;
  typedef struct { int a; int b; } rec_t;
  rec_t arr[2];
endclass

module issue4589_class_fixed_struct_array_value;
  issue4589_class c;

  initial begin
    c = new;
    c.arr[0] = '{1, 2};
    c.arr[1] = '{3, 4};
    $display("d0=%p", c.arr);
    #1 c.arr[1].a = 9;
    $display("d1=%p", c.arr);
    #1 c.arr[0] = '{5, 6};
    $display("d2=%p", c.arr);
  end
endmodule
