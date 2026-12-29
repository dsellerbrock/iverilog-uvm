// IEEE 1800-2017/2023 source operands for explicit casts, keyed and nested
// assignment patterns, whole-array copies and streaming rewrites.
typedef logic signed [11:0] s12_t;
typedef logic [11:0] u12_t;
typedef struct { logic [3:0] a; logic [3:0] b; } us_t;
typedef struct { logic [3:0] a; logic [3:0] arr[2]; } un_t;

module top;
  logic [11:0] src;
  logic [15:0] dst_s, dst_u, dst_p;
  us_t us;
  un_t un;
  int arr[4], arr2[4], rev[4];

  task run_cast;
    begin
      dst_s = s12_t'(src);
      dst_u = u12_t'(src);
      dst_p = signed'(src);
    end
  endtask

  task run_pattern;
    begin
      us = '{a:4'h3, b:4'h4};
      us = '{b:4'hC, a:4'h2};
      un = '{arr:'{4'h5, 4'h6}, a:4'h7};
    end
  endtask

  task run_copy;
    begin
      arr = arr2;
      rev = arr2;
    end
  endtask

  task run_stream;
    begin
      {>>{arr}} = arr2;
      {<<{rev}} = arr2;
    end
  endtask

  initial begin
    src = 12'h801;
    arr2[0] = 11;
    arr2[1] = 22;
    arr2[2] = 33;
    arr2[3] = 44;
    run_cast;
    run_pattern;
    run_copy;
    run_stream;
    $display("values s=%h u=%h p=%h us=%h%h un=%h,%h,%h arr=%0d,%0d,%0d,%0d rev=%h,%h,%h,%h",
             dst_s, dst_u, dst_p, us.a, us.b, un.a, un.arr[0], un.arr[1],
             arr[0], arr[1], arr[2], arr[3],
             rev[0], rev[1], rev[2], rev[3]);
    $issue4294_check;
    $issue4294_finish;
    $finish(0);
  end
endmodule
