// Multidimensional packed actuals split across one-dimensional module
// instance arrays keep declared coordinates in vpiHighConn (issue #3877,
// IEEE 1800-2017/2023 23.3.3.5, 7.4.6/7.4.5 and 37.14 detail 3).
module issue3877_child(input logic [1:0] p);
endmodule

module issue3877_packed_instance_array_highconn;
  logic [2:3][5:4] m;
  logic [5:4][0:2] n;

  issue3877_child rows[1:0](m);
  issue3877_child slices[2:0](n);
  issue3877_child rev[0:1](m);

  initial begin
    m = 4'b0110;
    n = 6'b110101;
    #1;
    $issue3877_probe;
    m = 4'b10xz;
    n = 6'b1x0z10;
    #1;
    $issue3877_probe_changed;
    $finish;
  end
endmodule
