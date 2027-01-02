`define SUM(A, B) \
   A + \
   B
`define SHOW(X) $display("%s", `"X`");
module issue4667_macro_string_multiline;
  initial begin
    `SHOW(`SUM(1, 2))
    $display("PASSED");
    $finish;
  end
endmodule
