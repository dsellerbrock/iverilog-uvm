// IEEE 1800-2017/2023 21.2.3: $monitor re-displays its whole argument list
// when an unpacked net-array argument element changes.
module issue4561_net_array_monitor;
  logic [7:0] a, b;
  wire [7:0] w[0:1];
  assign w[0] = a;
  assign w[1] = b;

  initial begin
    a = 1;
    b = 2;
    $monitor("%p", w);
    #1 a = 3;
    #1 a = 3;   // same value, no change
    #1 b = 4;
  end
endmodule
