class C;
  int x;
  int a[16];
  int m[2][3];
  int q[2][$];
  C arr[2];
  static int sa[16];
endclass
typedef struct packed { logic [3:0] b; } S_t;
module top;
  C c;
  S_t s;
  initial begin
    c = new;
    c.a[8] = 8;
    c.a[10] = 10;
    c.a[4] = -5;
    c.arr[0] = new;
    c.arr[0].x = 5;
    c.arr[1] = new;
    c.arr[1].x = 6;
    c.m[0][0] = 10;
    c.m[0][1] = 11;
    c.m[1][2] = 42;
    c.q[0].push_back(7);
    c.q[0].push_back(8);
    c.q[1].push_back(9);
    s.b = 4'b1010;
    $vpi_class_fixed_array_cases;
    #1 c.a[4] = 14; c.sa[5] = 15; c.m[1][2] = 43;
    #1 c.a[4] = 14; c.sa[5] = 15; c.m[1][2] = 43;
    #1 c.a[4] = 15; c.sa[5] = 16; c.m[1][2] = 44;
    #1 $vpi_class_fixed_array_check;
    $finish;
  end
endmodule
