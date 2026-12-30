interface J;
  logic [3:0] a, b;
  modport OUT (output .R({a, b}));
endinterface

module issue4659_modport_concat_select_nba;
  J j ();
  virtual J.OUT v;

  task automatic expect_bus(input string label, input logic [3:0] a,
                             input logic [3:0] b);
    if (j.a !== a || j.b !== b)
      $fatal(1, "%s: expected %h %h, got %h %h", label, a, b, j.a, j.b);
  endtask

  initial begin
    v = j;
    v.R = 8'h12;
    expect_bus("whole", 4'h1, 4'h2);
    v.R[7:4] = 4'h9;
    expect_bus("part high", 4'h9, 4'h2);
    v.R[3:0] = 4'h6;
    expect_bus("part low", 4'h9, 4'h6);
    v.R[1] = 1'b0;
    expect_bus("bit", 4'h9, 4'h4);
    v.R <= #5 8'h34;
    #4;
    expect_bus("delayed early", 4'h9, 4'h4);
    #2;
    expect_bus("delayed", 4'h3, 4'h4);
    v.R <= 8'h56;
    #1;
    expect_bus("zero delay nba", 4'h5, 4'h6);
    $display("PASS");
    $finish;
  end
endmodule
