module issue3047_vpi_assignment_repeat_control;
  logic clk = 0;
  int x1, x2, x3, x4, x5, x6, x7;
  int n = 5;

  task automatic inspect_me;
    x1 <= repeat(2) @(posedge clk) 1;
    x2 = repeat(3) @(negedge clk) 2;
    x3 = @(posedge clk) 3;
    x4 <= #7 4;
    x5 <= repeat(1) @(posedge clk) 5;
    x6 = repeat(0) @(negedge clk) 6;
    x7 = repeat(n) @(posedge clk) 7;
  endtask

  initial begin
    $prop3047_check;
    #1;
    $finish;
  end
endmodule
