// #3905: compound expect sequences keep their source operators and nested
// operands in the VPI property expression graph, and still execute.
module u_i;
  logic clk = 0, a = 1, b = 1;
  always #5 clk = ~clk;
  initial expect (@(posedge clk) (a ##1 b) intersect (b ##1 a));
endmodule

module u_o;
  logic clk = 0, a = 1, b = 1, c = 1;
  always #5 clk = ~clk;
  initial expect (@(posedge clk) (a ##2 b) or (c ##1 a));
endmodule

module u_fm;
  logic clk = 0, a = 1, b = 1, c = 1;
  always #5 clk = ~clk;
  initial expect (@(posedge clk) first_match((a ##1 b) or (c ##1 a)));
endmodule

module issue3905_expect_graph;
  u_i ui();
  u_o uo();
  u_fm ufm();
  initial begin
    #6;
    $probe3905;
    #40;
    $display("ISSUE3905 PASSED");
    $finish(0);
  end
endmodule
