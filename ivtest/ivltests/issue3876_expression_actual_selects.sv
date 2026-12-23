// Split instance-array port actuals that are general expressions keep the
// original expression as the VPI parent of each projected select.
// IEEE 1800-2017/2023 23.3.3.5 and 37.14 detail 3 (issue #3876).
module issue3876_child2(input logic [1:0] p);
endmodule

module issue3876_child1(input logic p);
endmodule

module issue3876_expression_actual_selects;
  logic [2:0] x;
  logic [2:0] y;
  logic [5:0] v;

  issue3876_child2 mid[2:0]({x, y});
  issue3876_child1 bits[5:0]({x, y});
  issue3876_child2 slice[1:0](v[5:2]);
  issue3876_child2 ones[2:0]('1);

  initial begin
    x = 3'b101;
    y = 3'b011;
    v = 6'b101101;
    #1;
    $issue3876_probe;
    x = 3'b0z1;
    y = 3'bx10;
    #1;
    $issue3876_probe_changed;
    $finish;
  end
endmodule
