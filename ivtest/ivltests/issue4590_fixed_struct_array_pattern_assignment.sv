// IEEE 1800-2017/2023 7.6 and 7.2: a whole-array assignment pattern to a
// fixed unpacked array of unpacked structs must copy each struct element
// into its fixed slot, for class properties and virtual interfaces.
class issue4590_class;
  typedef struct { int a; int b; } rec_t;
  rec_t arr[2];
endclass

interface issue4590_if;
  typedef struct { int a; int b; } rec_t;
  rec_t arr[2];
endinterface

module issue4590_fixed_struct_array_pattern_assignment;
  issue4590_class c;
  virtual issue4590_if v;
  issue4590_if u();

  initial begin
    c = new;
    c.arr = '{'{1, 2}, '{3, 4}};
    $display("c0=%p", c.arr);
    $display("cm=%0d,%0d %0d,%0d",
             c.arr[0].a, c.arr[0].b, c.arr[1].a, c.arr[1].b);
    #1 c.arr[1].a = 9;
    $display("c1=%p", c.arr);
    u.arr = '{'{5, 6}, '{7, 8}};
    v = u;
    $display("v0=%p", v.arr);
    #1 v.arr = '{'{10, 11}, '{12, 13}};
    $display("v1=%p", v.arr);
    #1 c.arr[0] = '{14, 15};
    $display("cm2=%0d,%0d %0d,%0d",
             c.arr[0].a, c.arr[0].b, c.arr[1].a, c.arr[1].b);
  end
endmodule
