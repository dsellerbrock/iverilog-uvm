// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when any fixed-array element, queue/dynamic-array element or size, or
// unpacked-struct member changes value.
module issue4558_aggregate_monitor;
  typedef struct { int x; } s_t;
  int a[2] = '{1, 2};
  int q[$] = '{1};
  int d[] = '{1, 2};
  s_t s = '{1};

  initial begin
    $monitor("m a=%p q=%p d=%p s=%p", a, q, d, s);
    #1 a[0] = 1;       // no value change
    #1 a[0] = 3;       // fixed-array element change
    #2 q.push_back(2); // queue growth
    #1 q[0] = 5;       // queue element change
    #2 d[0] = 4;       // dynamic-array element change
    #1 d = new[3](d);  // dynamic-array resize
    #2 s.x = 5;        // unpacked-struct member change
    #1 s.x = 5;        // no value change
  end
endmodule
